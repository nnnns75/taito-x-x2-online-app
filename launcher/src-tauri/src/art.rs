//! Game art for the library cards: the user's own ES-DE scraped media (fanart, screenshots,
//! title screens, miximages, covers) for the game's folder, found in ES-DE's media folder and
//! only read. Without any, `remote` fetches the game's Steam art or a console port's libretro
//! thumbnail once (a game it doesn't know is looked up on Steam by its folder's title).
use std::fs;
use std::path::{Path, PathBuf};

/// Biggest image handed to the window (fanart is a few hundred KB to a few MB).
const MAX_BYTES: u64 = 8 << 20;
const KINDS: [&str; 5] = ["fanart", "screenshots", "titlescreens", "miximages", "covers"];
const EXTS: [&str; 3] = ["jpg", "png", "jpeg"];

/// ES-DE's home folders: ~/ES-DE (desktop), the shared storage's ES-DE folder (Android).
fn esde_homes() -> Vec<PathBuf> {
    let mut v = Vec::new();
    if cfg!(target_os = "android") {
        v.push(PathBuf::from("/storage/emulated/0/ES-DE"));
    }
    for var in ["HOME", "USERPROFILE"] {
        if let Ok(h) = std::env::var(var) {
            v.push(Path::new(&h).join("ES-DE"));
            v.push(Path::new(&h).join(".emulationstation"));
        }
    }
    v
}

/// The media folder: es_settings.xml's MediaDirectory when set, else <home>/downloaded_media.
fn media_dirs() -> Vec<PathBuf> {
    let mut v = Vec::new();
    for home in esde_homes() {
        let settings = fs::read_to_string(home.join("settings/es_settings.xml")).unwrap_or_default();
        if let Some(custom) = setting(&settings, "MediaDirectory").filter(|s| !s.is_empty()) {
            v.push(PathBuf::from(custom));
        }
        v.push(home.join("downloaded_media"));
    }
    v.retain(|d| d.is_dir());
    v
}

/// `<string name="key" value="..." />` in ES-DE's settings file
fn setting(xml: &str, key: &str) -> Option<String> {
    let at = xml.find(&format!("name=\"{key}\""))?;
    let rest = &xml[at..];
    let v = rest.find("value=\"")? + 7;
    let end = rest[v..].find('"')?;
    Some(rest[v..v + end].to_string())
}

/// The names ES-DE gives the game: its folder's name, with and without the .x2 suffix.
fn names(game: &Path) -> Vec<String> {
    let Some(base) = game.file_name().and_then(|n| n.to_str()) else { return Vec::new() };
    let mut v = vec![base.to_string()];
    match base.strip_suffix(".x2") {
        Some(stem) => v.push(stem.to_string()),
        None => v.push(format!("{base}.x2")),
    }
    v
}

/// The first image found for a game folder.
pub fn find(game: &Path) -> Option<PathBuf> {
    let names = names(game);
    let dirs = media_dirs();
    for kind in KINDS {
        for media in &dirs {
            let Ok(systems) = fs::read_dir(media) else { continue };
            for system in systems.flatten() {
                let dir = system.path().join(kind);
                for name in &names {
                    for ext in EXTS {
                        let p = dir.join(format!("{name}.{ext}"));
                        if p.is_file() {
                            return Some(p);
                        }
                    }
                }
            }
        }
    }
    None
}

/// Where a game's card art comes from when the user has no ES-DE media for it.
enum Source {
    /// the game's Steam release (its 616x353 capsule, else its header)
    Steam(u32),
    /// a console port's libretro thumbnail (system, kind, name), from libretro-thumbnails on GitHub
    /// (thumbnails.libretro.com no longer serves them)
    Libretro(&'static str, &'static str, &'static str),
}

/// The known games' art. Any other game is looked up on Steam by its title (see `search`).
const KNOWN: [(&str, Source); 17] = [
    ("kof12", Source::Libretro("Sony - PlayStation 3", "Named_Snaps", "King of Fighters XII, The (USA) (En,Ja,Fr,De,Es,It)")),
    ("kof13", Source::Steam(222940)),
    ("kof13cl", Source::Steam(222940)),
    ("ssf4ae", Source::Libretro("Sony - PlayStation 3", "Named_Boxarts", "Super Street Fighter IV Arcade Edition (USA)")),
    ("bbct", Source::Steam(263300)),
    ("bbcs", Source::Steam(294810)),
    ("kof98um", Source::Steam(222420)),
    ("kof98umfe", Source::Steam(222420)),
    ("kofmira", Source::Libretro("Sony - PlayStation 2", "Named_Snaps", "KOF - Maximum Impact Regulation A (Japan)")),
    ("kof2002um", Source::Steam(222440)),
    ("hsf2", Source::Steam(1842989)),
    ("vsav", Source::Steam(1685750)), // Capcom Fighting Collection (Vampire Savior)
    ("sfiii3", Source::Steam(586200)), // Street Fighter 30th Anniversary Collection
    ("sfz3", Source::Steam(586200)),
    ("aquapazza", Source::Steam(3229260)),
    ("ikaruga", Source::Steam(253750)),
    ("chaoscode", Source::Steam(536560)),
];

pub(crate) fn url_part(s: &str) -> String {
    s.bytes()
        .map(|b| if b.is_ascii_alphanumeric() || b"-_.~".contains(&b) { (b as char).to_string() } else { format!("%{b:02X}") })
        .collect()
}

fn urls(source: &Source) -> Vec<String> {
    match source {
        Source::Steam(app) => ["capsule_616x353.jpg", "header.jpg"]
            .iter()
            .map(|f| format!("https://cdn.cloudflare.steamstatic.com/steam/apps/{app}/{f}"))
            .collect(),
        Source::Libretro(system, kind, name) => vec![format!(
            "https://raw.githubusercontent.com/libretro-thumbnails/{}/master/{kind}/{}.png",
            url_part(&system.replace(' ', "_")),
            url_part(name)
        )],
    }
}

/// A title's words, lower case, without "the" in front: "The King of Fighters XIII" and
/// "THE KING OF FIGHTERS XIII" compare equal, "...XII" and "...XIII GLOBAL MATCH" do not.
pub(crate) fn words(s: &str) -> Vec<String> {
    let mut w: Vec<String> = s
        .split(|c: char| !c.is_alphanumeric())
        .filter(|w| !w.is_empty())
        .map(|w| w.to_lowercase())
        .collect();
    if w.first().map(|f| f == "the").unwrap_or(false) {
        w.remove(0);
    }
    w
}

/// The title a game folder's name gives ("Million Arthur Arcana Blood (1.05.00)(JPN)[...]" ->
/// "Million Arthur Arcana Blood"): up to its first bracket, without a trailing " - 301906".
pub fn folder_title(game: &Path) -> Option<String> {
    let name = game.file_name()?.to_str()?;
    let name = name.strip_suffix(".x2").unwrap_or(name);
    let cut = name.find(['(', '[']).unwrap_or(name.len());
    let mut t = name[..cut].trim().to_string();
    if let Some((head, tail)) = t.rsplit_once(" - ") {
        if tail.chars().all(|c| c.is_ascii_digit()) {
            t = head.trim().to_string();
        }
    }
    (!t.is_empty()).then_some(t)
}

pub(crate) fn client() -> Option<reqwest::Client> {
    crate::updates::root_certs(reqwest::Client::builder())
        .https_only(true)
        .connect_timeout(std::time::Duration::from_secs(5))
        .timeout(std::time::Duration::from_secs(20))
        .user_agent(concat!("typex2-launcher/", env!("CARGO_PKG_VERSION")))
        .build()
        .ok()
}

/// The Steam app whose name starts with the title's words (its edition may add some:
/// "Chaos Code" finds "CHAOS CODE -NEW SIGN OF CATASTROPHE-"), from Steam's store search.
pub(crate) async fn search(client: &reqwest::Client, title: &str, reached: &mut bool) -> Option<u32> {
    let want = words(title);
    if want.is_empty() {
        return None;
    }
    let url = format!("https://store.steampowered.com/api/storesearch/?term={}&cc=us&l=english", url_part(title));
    let body = client.get(&url).send().await.ok()?.text().await.ok()?;
    *reached = true;
    let v: serde_json::Value = serde_json::from_str(&body).ok()?;
    v["items"].as_array()?.iter().find_map(|item| {
        let name = words(item["name"].as_str()?);
        (name.len() >= want.len() && name[..want.len()] == want[..]).then(|| item["id"].as_u64())?.map(|id| id as u32)
    })
}

/// The game's card art, fetched once into <data>/art: its known source, else a Steam release
/// found by its title. A game with none is asked about again a week later.
pub async fn remote(data: &Path, id: &str, title: Option<&str>) -> Option<PathBuf> {
    let dir = data.join("art");
    for ext in ["jpg", "png"] {
        let p = dir.join(format!("{id}.{ext}"));
        if p.is_file() {
            return Some(p);
        }
    }
    let none = dir.join(format!("{id}.none"));
    if let Ok(age) = fs::metadata(&none).and_then(|m| m.modified()).map(|t| t.elapsed().unwrap_or_default()) {
        if age < std::time::Duration::from_secs(7 * 24 * 3600) {
            return None;
        }
    }
    let client = client()?;
    let mut reached = false;
    if let Some((_, known)) = KNOWN.iter().find(|k| k.0 == id) {
        if let Some(p) = fetch(&client, &urls(known), &dir, id, &mut reached).await {
            return Some(p);
        }
    }
    if let Some(app) = match title {
        Some(t) => search(&client, t, &mut reached).await,
        None => None,
    } {
        if let Some(p) = fetch(&client, &urls(&Source::Steam(app)), &dir, id, &mut reached).await {
            return Some(p);
        }
    }
    // nothing found, though the servers answered: don't ask again on every visit to the library
    if reached {
        let _ = fs::create_dir_all(&dir);
        let _ = fs::write(&none, b"");
    }
    None
}

/// The first of these images that downloads, saved as <dir>/<id>.jpg or .png.
async fn fetch(client: &reqwest::Client, urls: &[String], dir: &Path, id: &str, reached: &mut bool) -> Option<PathBuf> {
    for url in urls {
        let Ok(response) = client.get(url).send().await else { continue };
        *reached = true;
        if !response.status().is_success() {
            continue;
        }
        let Ok(bytes) = response.bytes().await else { continue };
        let ext = if bytes.starts_with(&[0x89, b'P', b'N', b'G']) {
            "png"
        } else if bytes.starts_with(&[0xFF, 0xD8, 0xFF]) {
            "jpg"
        } else {
            continue;
        };
        if bytes.len() as u64 > MAX_BYTES {
            continue;
        }
        fs::create_dir_all(dir).ok()?;
        let cache = dir.join(format!("{id}.{ext}"));
        fs::write(&cache, &bytes).ok()?;
        let _ = fs::remove_file(dir.join(format!("{id}.none")));
        return Some(cache);
    }
    None
}

/// The image as a data: URL for the window.
pub fn data_url(path: &Path) -> Option<String> {
    if fs::metadata(path).ok()?.len() > MAX_BYTES {
        return None;
    }
    let bytes = fs::read(path).ok()?;
    let mime = if bytes.starts_with(&[0x89, b'P', b'N', b'G']) { "image/png" } else { "image/jpeg" };
    Some(format!("data:{mime};base64,{}", base64(&bytes)))
}

fn base64(data: &[u8]) -> String {
    const T: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(data.len().div_ceil(3) * 4);
    for c in data.chunks(3) {
        let n = (c[0] as u32) << 16 | (*c.get(1).unwrap_or(&0) as u32) << 8 | *c.get(2).unwrap_or(&0) as u32;
        out.push(T[(n >> 18) as usize & 63] as char);
        out.push(T[(n >> 12) as usize & 63] as char);
        out.push(if c.len() > 1 { T[(n >> 6) as usize & 63] as char } else { '=' });
        out.push(if c.len() > 2 { T[n as usize & 63] as char } else { '=' });
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn encodes_base64() {
        assert_eq!(base64(b"Man"), "TWFu");
        assert_eq!(base64(b"Ma"), "TWE=");
        assert_eq!(base64(b"M"), "TQ==");
    }

    #[test]
    fn reads_media_directory() {
        let xml = r#"<string name="MediaDirectory" value="/sdcard/media" />"#;
        assert_eq!(setting(xml, "MediaDirectory").as_deref(), Some("/sdcard/media"));
    }

    #[test]
    fn titles_from_folders() {
        let t = |p: &str| folder_title(Path::new(p));
        assert_eq!(t("/r/Million Arthur Arcana Blood (1.05.00)(2018-02-01)(JPN)[Taito NESiCAxLive2][TP]").as_deref(), Some("Million Arthur Arcana Blood"));
        assert_eq!(t("/r/Aquapazza Aquaplus Dream Match - 301906").as_deref(), Some("Aquapazza Aquaplus Dream Match"));
        assert_eq!(t("/r/Chaos Code -  New Sign of Catastrophe[402603]").as_deref(), Some("Chaos Code -  New Sign of Catastrophe"));
    }

    #[test]
    fn title_words() {
        assert_eq!(words("THE KING OF FIGHTERS '98"), vec!["king", "of", "fighters", "98"]);
        assert_eq!(words("Million Arthur: Arcana Blood"), words("Million Arthur Arcana Blood"));
    }

    #[test]
    fn names_with_and_without_x2() {
        assert_eq!(names(Path::new("/r/KOF.x2")), vec!["KOF.x2", "KOF"]);
        assert_eq!(names(Path::new("/g/KOF")), vec!["KOF", "KOF.x2"]);
    }
}
