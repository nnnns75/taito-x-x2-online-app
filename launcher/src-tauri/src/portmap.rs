//! Opening the netplay port on the home router, so a direct (IP to IP) match needs no manual port
//! forward: UPnP IGD first (SSDP discovery, then the WANIPConnection / WANPPPConnection SOAP
//! service), NAT-PMP next. The mapping is UDP, external port = internal port, and is taken back
//! when the match ends. Neither works behind carrier-grade NAT: the match then falls back on what
//! the players did before (a forwarded port, or the tailnet).

use std::net::{Ipv4Addr, SocketAddr, SocketAddrV4, UdpSocket};
use std::time::{Duration, Instant};

const DESCRIPTION: &str = "Type X Recomp netplay";

/// A port opened on the router, to close again.
#[derive(Debug, Clone)]
pub struct Mapping {
    pub port: u16,
    pub method: &'static str,
    pub external_ip: Option<Ipv4Addr>,
    how: How,
}

#[derive(Debug, Clone)]
enum How {
    Upnp { control: String, service: String },
    NatPmp { gateway: Ipv4Addr },
}

/// The local address the system would use to reach `to` (no packet is sent).
fn local_ip_towards(to: Ipv4Addr) -> Option<Ipv4Addr> {
    let s = UdpSocket::bind("0.0.0.0:0").ok()?;
    s.connect(SocketAddrV4::new(to, 9)).ok()?;
    match s.local_addr().ok()? {
        SocketAddr::V4(a) if !a.ip().is_unspecified() => Some(*a.ip()),
        _ => None,
    }
}

fn http() -> Option<reqwest::blocking::Client> {
    reqwest::blocking::Client::builder().timeout(Duration::from_secs(3)).build().ok()
}

/// SSDP: the first Internet gateway device's description URL.
fn discover() -> Option<String> {
    let s = UdpSocket::bind("0.0.0.0:0").ok()?;
    s.set_read_timeout(Some(Duration::from_millis(400))).ok()?;
    let targets = ["urn:schemas-upnp-org:device:InternetGatewayDevice:1", "urn:schemas-upnp-org:device:InternetGatewayDevice:2", "urn:schemas-upnp-org:service:WANIPConnection:1"];
    let end = Instant::now() + Duration::from_millis(2500);
    let mut buf = [0u8; 2048];
    let mut sent = 0;
    while Instant::now() < end {
        if sent < 2 {
            for st in targets {
                let msg = format!("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: {st}\r\n\r\n");
                let _ = s.send_to(msg.as_bytes(), "239.255.255.250:1900");
            }
            sent += 1;
        }
        if let Ok((n, _)) = s.recv_from(&mut buf) {
            let text = String::from_utf8_lossy(&buf[..n]);
            if let Some(loc) = text.lines().find_map(|l| {
                let (k, v) = l.split_once(':')?;
                k.trim().eq_ignore_ascii_case("location").then(|| v.trim().to_string())
            }) {
                return Some(loc);
            }
        }
    }
    None
}

/// The text of the first `<tag>` after `from` in `xml`.
fn tag<'a>(xml: &'a str, name: &str) -> Option<&'a str> {
    let open = format!("<{name}>");
    let i = xml.find(&open)? + open.len();
    let j = xml[i..].find(&format!("</{name}>"))? + i;
    Some(xml[i..j].trim())
}

/// The WAN connection service of a device description: (control URL, service type).
fn wan_service(location: &str, xml: &str) -> Option<(String, String)> {
    for kind in ["urn:schemas-upnp-org:service:WANIPConnection:2", "urn:schemas-upnp-org:service:WANIPConnection:1", "urn:schemas-upnp-org:service:WANPPPConnection:1"] {
        let Some(at) = xml.find(&format!("<serviceType>{kind}</serviceType>")) else { continue };
        let block = &xml[at..];
        let end = block.find("</service>").unwrap_or(block.len());
        let control = tag(&block[..end], "controlURL")?;
        let url = if control.starts_with("http") {
            control.to_string()
        } else {
            let base = tag(xml, "URLBase").map(str::to_string).unwrap_or_else(|| {
                let scheme_end = location.find("://").map(|i| i + 3).unwrap_or(0);
                let host_end = location[scheme_end..].find('/').map(|i| i + scheme_end).unwrap_or(location.len());
                location[..host_end].to_string()
            });
            format!("{}/{}", base.trim_end_matches('/'), control.trim_start_matches('/'))
        };
        return Some((url, kind.to_string()));
    }
    None
}

fn soap(control: &str, service: &str, action: &str, args: &[(&str, String)]) -> Result<String, String> {
    let body: String = args.iter().map(|(k, v)| format!("<{k}>{v}</{k}>")).collect();
    let envelope = format!(
        "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">\
         <s:Body><u:{action} xmlns:u=\"{service}\">{body}</u:{action}></s:Body></s:Envelope>"
    );
    let r = http()
        .ok_or("no HTTP client")?
        .post(control)
        .header("Content-Type", "text/xml; charset=\"utf-8\"")
        .header("SOAPAction", format!("\"{service}#{action}\""))
        .body(envelope)
        .send()
        .map_err(|e| e.to_string())?;
    let ok = r.status().is_success();
    let text = r.text().unwrap_or_default();
    if ok {
        Ok(text)
    } else {
        Err(tag(&text, "errorDescription").or_else(|| tag(&text, "errorCode")).unwrap_or("refused").to_string())
    }
}

fn upnp_service() -> Option<(String, String)> {
    let location = discover()?;
    let xml = http()?.get(&location).send().ok()?.text().ok()?;
    wan_service(&location, &xml)
}

fn upnp_external_ip(control: &str, service: &str) -> Option<Ipv4Addr> {
    soap(control, service, "GetExternalIPAddress", &[]).ok().and_then(|t| tag(&t, "NewExternalIPAddress")?.parse().ok())
}

fn upnp_open(port: u16) -> Result<Mapping, String> {
    let (control, service) = upnp_service().ok_or("no UPnP router answered")?;
    let host = reqwest::Url::parse(&control).ok().and_then(|u| u.host_str().and_then(|h| h.parse::<Ipv4Addr>().ok())).ok_or("bad router address")?;
    let me = local_ip_towards(host).ok_or("no local address towards the router")?;
    let args = |lease: u32| {
        vec![
            ("NewRemoteHost", String::new()),
            ("NewExternalPort", port.to_string()),
            ("NewProtocol", "UDP".to_string()),
            ("NewInternalPort", port.to_string()),
            ("NewInternalClient", me.to_string()),
            ("NewEnabled", "1".to_string()),
            ("NewPortMappingDescription", DESCRIPTION.to_string()),
            ("NewLeaseDuration", lease.to_string()),
        ]
    };
    // a lease of a few hours; some routers take only permanent ones (0)
    soap(&control, &service, "AddPortMapping", &args(4 * 3600)).or_else(|_| soap(&control, &service, "AddPortMapping", &args(0)))?;
    let external_ip = upnp_external_ip(&control, &service);
    Ok(Mapping { port, method: "UPnP", external_ip, how: How::Upnp { control, service } })
}

/// The default gateway (Linux: /proc/net/route; elsewhere the local network's .1).
fn gateway() -> Option<Ipv4Addr> {
    #[cfg(target_os = "linux")]
    if let Ok(t) = std::fs::read_to_string("/proc/net/route") {
        for l in t.lines().skip(1) {
            let f: Vec<&str> = l.split_whitespace().collect();
            if f.len() > 2 && f[1] == "00000000" {
                if let Ok(g) = u32::from_str_radix(f[2], 16) {
                    return Some(Ipv4Addr::from(g.swap_bytes()));
                }
            }
        }
    }
    let me = local_ip_towards(Ipv4Addr::new(1, 1, 1, 1))?;
    let o = me.octets();
    Some(Ipv4Addr::new(o[0], o[1], o[2], 1))
}

fn natpmp(gw: Ipv4Addr, req: &[u8], want: u8) -> Option<Vec<u8>> {
    let s = UdpSocket::bind("0.0.0.0:0").ok()?;
    let mut wait = 250;
    for _ in 0..4 {
        s.set_read_timeout(Some(Duration::from_millis(wait))).ok()?;
        s.send_to(req, SocketAddrV4::new(gw, 5351)).ok()?;
        let mut b = [0u8; 16];
        if let Ok((n, from)) = s.recv_from(&mut b) {
            if from.ip() == std::net::IpAddr::V4(gw) && n >= 8 && b[1] == want && b[2] == 0 && b[3] == 0 {
                return Some(b[..n].to_vec());
            }
        }
        wait *= 2;
    }
    None
}

fn natpmp_map(gw: Ipv4Addr, port: u16, lifetime: u32) -> Option<()> {
    let mut req = vec![0u8, 1, 0, 0];
    req.extend_from_slice(&port.to_be_bytes());
    req.extend_from_slice(&port.to_be_bytes());
    req.extend_from_slice(&lifetime.to_be_bytes());
    natpmp(gw, &req, 129).map(|_| ())
}

fn natpmp_open(port: u16) -> Result<Mapping, String> {
    let gw = gateway().ok_or("no gateway")?;
    natpmp_map(gw, port, 4 * 3600).ok_or("no NAT-PMP router answered")?;
    let external_ip = natpmp(gw, &[0, 0], 128).filter(|r| r.len() >= 12).map(|r| Ipv4Addr::new(r[8], r[9], r[10], r[11]));
    Ok(Mapping { port, method: "NAT-PMP", external_ip, how: How::NatPmp { gateway: gw } })
}

/// Opens UDP `port` on the router (UPnP, else NAT-PMP).
pub fn open(port: u16) -> Result<Mapping, String> {
    upnp_open(port).or_else(|e| natpmp_open(port).map_err(|e2| format!("UPnP: {e}; NAT-PMP: {e2}")))
}

/// Takes the port back.
pub fn close(m: &Mapping) {
    match &m.how {
        How::Upnp { control, service } => {
            let _ = soap(control, service, "DeletePortMapping", &[("NewRemoteHost", String::new()), ("NewExternalPort", m.port.to_string()), ("NewProtocol", "UDP".to_string())]);
        }
        How::NatPmp { gateway } => {
            let _ = natpmp_map(*gateway, m.port, 0);
        }
    }
}

/// The public address as the router sees it, without opening anything.
pub fn external_ip() -> Option<Ipv4Addr> {
    if let Some((control, service)) = upnp_service() {
        if let Some(ip) = upnp_external_ip(&control, &service) {
            return Some(ip);
        }
    }
    let gw = gateway()?;
    natpmp(gw, &[0, 0], 128).filter(|r| r.len() >= 12).map(|r| Ipv4Addr::new(r[8], r[9], r[10], r[11]))
}

/// An address in a range carrier-grade NAT or a private network uses: the router's "public"
/// address is then not reachable from the Internet.
pub fn is_shared(ip: Ipv4Addr) -> bool {
    let o = ip.octets();
    ip.is_private() || (o[0] == 100 && (64..128).contains(&o[1]))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn finds_the_wan_service() {
        let xml = "<root><URLBase>http://192.168.1.1:5000/</URLBase><device><serviceList><service>\
                   <serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>\
                   <controlURL>/ctl/IPConn</controlURL></service></serviceList></device></root>";
        let (url, kind) = wan_service("http://192.168.1.1:5000/rootDesc.xml", xml).unwrap();
        assert_eq!(url, "http://192.168.1.1:5000/ctl/IPConn");
        assert!(kind.ends_with("WANIPConnection:1"));
        let xml2 = xml.replace("<URLBase>http://192.168.1.1:5000/</URLBase>", "");
        assert_eq!(wan_service("http://10.0.0.1:49000/igd.xml", &xml2).unwrap().0, "http://10.0.0.1:49000/ctl/IPConn");
    }

    #[test]
    fn shared_addresses() {
        assert!(is_shared("100.72.1.2".parse().unwrap()));
        assert!(is_shared("192.168.0.2".parse().unwrap()));
        assert!(!is_shared("82.64.10.20".parse().unwrap()));
    }

    #[test]
    #[ignore] // talks to the real router
    fn real_router() {
        println!("external ip: {:?}", external_ip());
        let m = open(7299);
        println!("{m:?}");
        if let Ok(m) = m {
            close(&m);
        }
    }
}
