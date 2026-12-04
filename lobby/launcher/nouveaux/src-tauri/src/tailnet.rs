//! x2-tailnet, le nœud Tailscale intégré (lobby en ligne) : démarré avec le launcher, interrogé sur
//! http://127.0.0.1:8764 ; plus les petites aides du lancement d'un match (environnement, avatars).

use serde_json::{json, Value};
use std::collections::HashMap;
use std::io::{Read, Write};
use std::net::TcpStream;
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, Command, Stdio};
use std::sync::Mutex;
use std::time::Duration;

const CONTROL: &str = "127.0.0.1:8764";
const AVATAR_BYTES: usize = 64 * 64 * 4;

/// Le programme lancé ; son entrée standard reste ouverte tant que le launcher vit (il s'arrête à sa
/// fermeture).
#[derive(Default)]
pub struct Tailnet {
    proc: Mutex<Option<(Child, ChildStdin)>>,
    found: Mutex<bool>,
}

fn program() -> Option<PathBuf> {
    if let Ok(p) = std::env::var("X2_TAILNET") {
        return Some(PathBuf::from(p));
    }
    let name = if cfg!(windows) { "x2-tailnet.exe" } else { "x2-tailnet" };
    let dir = std::env::current_exe().ok()?.parent()?.to_path_buf();
    [dir.join(name), dir.join("resources").join(name), dir.join("../lib/Type X Recomp").join(name)]
        .into_iter()
        .find(|p| p.is_file())
}

impl Tailnet {
    /// Démarre x2-tailnet s'il est livré avec le launcher (sinon le lobby est simplement indisponible).
    pub fn start(&self, data: &Path) {
        let Some(exe) = program() else { return };
        *self.found.lock().unwrap() = true;
        let nanos = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.subsec_nanos()).unwrap_or(0);
        let mut cmd = Command::new(exe);
        cmd.arg("--state")
            .arg(data.join("tailnet"))
            .arg("--hostname")
            .arg(format!("x2-{:06x}", (nanos ^ std::process::id()) & 0xffffff))
            .stdin(Stdio::piped())
            .stdout(Stdio::null())
            .stderr(Stdio::null());
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
        }
        if let Ok(mut child) = cmd.spawn() {
            if let Some(stdin) = child.stdin.take() {
                *self.proc.lock().unwrap() = Some((child, stdin));
            }
        }
    }

    pub fn stop(&self) {
        if let Some((mut child, stdin)) = self.proc.lock().unwrap().take() {
            drop(stdin);
            let _ = child.kill();
        }
    }

    pub fn status(&self) -> Value {
        match http("GET", "/status", "") {
            Ok((200, body)) => serde_json::from_str(&body).unwrap_or_else(|_| json!({"state": "error", "error": "réponse illisible"})),
            Ok((code, _)) => json!({"state": "error", "error": format!("x2-tailnet a répondu {code}")}),
            Err(_) if !*self.found.lock().unwrap() => json!({"state": "missing", "error": "x2-tailnet n'est pas installé avec le launcher"}),
            Err(_) => json!({"state": "starting"}),
        }
    }
}

fn http(method: &str, path: &str, body: &str) -> std::io::Result<(u16, String)> {
    let mut s = TcpStream::connect_timeout(&CONTROL.parse().unwrap(), Duration::from_millis(500))?;
    s.set_read_timeout(Some(Duration::from_secs(2)))?;
    write!(s, "{method} {path} HTTP/1.0\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{body}", body.len())?;
    let mut out = String::new();
    s.read_to_string(&mut out)?;
    let code = out.split_whitespace().nth(1).and_then(|c| c.parse().ok()).unwrap_or(0);
    let body = out.split_once("\r\n\r\n").map(|x| x.1.to_string()).unwrap_or_default();
    Ok((code, body))
}

/// Fixe l'adversaire de la partie en cours (IP Tailscale) ; chaîne vide = aucun.
pub fn set_peer(ip: &str) -> Result<(), String> {
    match http("POST", "/peer", &json!({ "ip": ip }).to_string()) {
        Ok((204, _)) => Ok(()),
        Ok((code, _)) => Err(format!("x2-tailnet a refusé l'adversaire ({code})")),
        Err(e) => Err(format!("x2-tailnet injoignable : {e}")),
    }
}

/// L'environnement réglé du jeu, avec celui du match par-dessus (clés communes remplacées sur place).
pub fn merge_env(base: Vec<(String, String)>, extra: &HashMap<String, String>) -> Vec<(String, String)> {
    let mut out: Vec<(String, String)> = base.into_iter().map(|(k, v)| match extra.get(&k) { Some(n) => (k, n.clone()), None => (k, v) }).collect();
    let mut add: Vec<_> = extra.iter().filter(|(k, _)| !out.iter().any(|(o, _)| o == *k)).map(|(k, v)| (k.clone(), v.clone())).collect();
    add.sort();
    out.extend(add);
    out
}

/// Avatar 64 × 64 RGBA pour le bandeau du jeu : <dir>/<nom>.rgba.
pub fn write_avatar_to(dir: &Path, name: &str, rgba: &[u8]) -> Result<PathBuf, String> {
    if rgba.len() != AVATAR_BYTES {
        return Err(format!("avatar de {} octets (attendu {AVATAR_BYTES})", rgba.len()));
    }
    if name.is_empty() || name.len() > 32 || !name.chars().all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-') {
        return Err("nom d'avatar invalide".into());
    }
    std::fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    let p = dir.join(format!("{name}.rgba"));
    std::fs::write(&p, rgba).map_err(|e| e.to_string())?;
    Ok(p)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashMap;

    #[test]
    fn merge_env_remplace_et_ajoute() {
        let base = vec![("X2NET_MODE".to_string(), "host".to_string()), ("A".to_string(), "1".to_string())];
        let mut extra = HashMap::new();
        extra.insert("X2NET_MODE".to_string(), "join".to_string());
        extra.insert("X2NET_MATCH".to_string(), "m1".to_string());
        let out = merge_env(base, &extra);
        assert_eq!(out[0], ("X2NET_MODE".to_string(), "join".to_string()));
        assert_eq!(out[1], ("A".to_string(), "1".to_string()));
        assert_eq!(out[2], ("X2NET_MATCH".to_string(), "m1".to_string()));
        assert_eq!(out.len(), 3);
    }

    #[test]
    fn avatar_taille_exacte_seulement() {
        let dir = std::env::temp_dir().join(format!("x2av-{}", std::process::id()));
        assert!(write_avatar_to(&dir, "Nico", &[0u8; 100]).is_err());
        let p = write_avatar_to(&dir, "Nico", &vec![7u8; 64 * 64 * 4]).unwrap();
        assert_eq!(std::fs::read(&p).unwrap().len(), 16384);
        assert!(write_avatar_to(&dir, "../x", &vec![0u8; 16384]).is_err(), "nom de fichier refusé");
        let _ = std::fs::remove_dir_all(&dir);
    }
}
