//! A game's sheet, looked up online when it is added to the library (and once for games added
//! before): release date, publisher, developer, genre and its logo. From the game's Steam release
//! (found by its title, as art.rs does), else from Wikidata (a video game item of that name, its
//! logo on Wikimedia Commons). Kept in <data>/meta/<id>.json and <id>.png; a game neither knows is
//! asked about again a week later.
use serde_json::{json, Value};
use std::fs;
use std::path::{Path, PathBuf};

use crate::art::{client, data_url, search, url_part, words};

const RETRY: std::time::Duration = std::time::Duration::from_secs(7 * 24 * 3600);
const MAX_LOGO: usize = 4 << 20;

fn dir(data: &Path) -> PathBuf {
    data.join("meta")
}

/// The sheet already looked up, without asking anyone.
pub fn cached(data: &Path, id: &str) -> Option<Value> {
    let text = fs::read_to_string(dir(data).join(format!("{id}.json"))).ok()?;
    serde_json::from_str(&text).ok()
}

/// The year in a date as Steam ("28 Aug, 2014") or Wikidata ("+2014-08-28T00:00:00Z") writes it.
fn year_of(date: &str) -> Option<u32> {
    let bytes = date.as_bytes();
    (0..bytes.len().saturating_sub(3)).find_map(|i| {
        let w = &date.get(i..i + 4)?;
        let edge = |j: Option<usize>| j.and_then(|j| bytes.get(j)).map(|b| !b.is_ascii_digit()).unwrap_or(true);
        (w.bytes().all(|b| b.is_ascii_digit()) && edge(i.checked_sub(1)) && edge(Some(i + 4))).then(|| w.parse().ok())?
    })
    .filter(|y| (1970..2100).contains(y))
}

async fn get_json(client: &reqwest::Client, url: &str) -> Option<Value> {
    let r = client.get(url).send().await.ok()?;
    if !r.status().is_success() {
        return None;
    }
    serde_json::from_str(&r.text().await.ok()?).ok()
}

async fn get_image(client: &reqwest::Client, url: &str) -> Option<Vec<u8>> {
    let r = client.get(url).send().await.ok()?;
    if !r.status().is_success() {
        return None;
    }
    let b = r.bytes().await.ok()?;
    let image = b.starts_with(&[0x89, b'P', b'N', b'G']) || b.starts_with(&[0xFF, 0xD8, 0xFF]);
    (image && b.len() <= MAX_LOGO).then(|| b.to_vec())
}

fn strings(v: &Value) -> Vec<String> {
    v.as_array().map(|a| a.iter().filter_map(|s| s.as_str().map(str::to_string)).collect()).unwrap_or_default()
}

/// Steam: the store's details of the release whose name starts with the title, and its logo.
async fn steam(client: &reqwest::Client, title: &str) -> Option<(Value, Option<Vec<u8>>)> {
    let mut reached = false;
    let app = search(client, title, &mut reached).await?;
    let v = get_json(client, &format!("https://store.steampowered.com/api/appdetails?appids={app}&l=english")).await?;
    let d = &v[app.to_string()]["data"];
    if d.is_null() {
        return None;
    }
    let date = d["release_date"]["date"].as_str().unwrap_or("").to_string();
    let sheet = json!({
        "source": "steam",
        "name": d["name"],
        "released": date,
        "year": year_of(&date),
        "publisher": strings(&d["publishers"]).join(", "),
        "developer": strings(&d["developers"]).join(", "),
        "genre": d["genres"].as_array().map(|g| g.iter().filter_map(|x| x["description"].as_str()).collect::<Vec<_>>().join(", ")).unwrap_or_default(),
    });
    let logo = get_image(client, &format!("https://cdn.cloudflare.steamstatic.com/steam/apps/{app}/logo.png")).await;
    Some((sheet, logo))
}

/// An item's English label.
async fn label(client: &reqwest::Client, q: &str) -> Option<String> {
    let v = get_json(client, &format!("https://www.wikidata.org/wiki/Special:EntityData/{}.json", url_part(q))).await?;
    v["entities"][q]["labels"]["en"]["value"].as_str().map(str::to_string)
}

fn claim_ids(claims: &Value, prop: &str) -> Vec<String> {
    claims[prop]
        .as_array()
        .map(|a| a.iter().filter_map(|c| c["mainsnak"]["datavalue"]["value"]["id"].as_str().map(str::to_string)).collect())
        .unwrap_or_default()
}

/// Wikidata: the first video game (instance of Q7889) whose label has the title's words.
async fn wikidata(client: &reqwest::Client, title: &str) -> Option<(Value, Option<Vec<u8>>)> {
    let want = words(title);
    let found = get_json(
        client,
        &format!("https://www.wikidata.org/w/api.php?action=wbsearchentities&search={}&language=en&type=item&limit=7&format=json", url_part(title)),
    )
    .await?;
    for hit in found["search"].as_array()? {
        let Some(q) = hit["id"].as_str() else { continue };
        let name = words(hit["label"].as_str().unwrap_or(""));
        if name.len() < want.len() || name[..want.len()] != want[..] {
            continue;
        }
        let Some(v) = get_json(client, &format!("https://www.wikidata.org/wiki/Special:EntityData/{q}.json")).await else { continue };
        let claims = &v["entities"][q]["claims"];
        if !claim_ids(claims, "P31").iter().any(|c| c == "Q7889") {
            continue;
        }
        let date = claims["P577"][0]["mainsnak"]["datavalue"]["value"]["time"].as_str().unwrap_or("").to_string();
        let names = |prop: &'static str| {
            let ids = claim_ids(claims, prop);
            async move {
                let mut out = Vec::new();
                for id in ids.iter().take(3) {
                    if let Some(l) = label(client, id).await {
                        out.push(l);
                    }
                }
                out.join(", ")
            }
        };
        let publisher = names("P123").await;
        let developer = names("P178").await;
        let genre = names("P136").await;
        let sheet = json!({
            "source": "wikidata",
            "name": hit["label"],
            "released": date.trim_start_matches('+').split('T').next().unwrap_or(""),
            "year": year_of(&date),
            "publisher": publisher,
            "developer": developer,
            "genre": genre,
        });
        let logo = match claims["P154"][0]["mainsnak"]["datavalue"]["value"].as_str() {
            Some(file) => get_image(client, &format!("https://commons.wikimedia.org/wiki/Special:FilePath/{}?width=512", url_part(&file.replace(' ', "_")))).await,
            None => None,
        };
        return Some((sheet, logo));
    }
    None
}

/// The game's sheet: the one kept, else looked up now (Steam, then Wikidata) and kept.
pub async fn lookup(data: &Path, id: &str, title: &str) -> Option<Value> {
    if let Some(v) = cached(data, id) {
        return Some(v);
    }
    let dir = dir(data);
    let none = dir.join(format!("{id}.none"));
    if let Ok(age) = fs::metadata(&none).and_then(|m| m.modified()).map(|t| t.elapsed().unwrap_or_default()) {
        if age < RETRY {
            return None;
        }
    }
    let client = client()?;
    let found = match steam(&client, title).await {
        Some((sheet, Some(logo))) => Some((sheet, Some(logo))),
        // Steam's sheet without a logo: Wikidata's logo (and its fields where Steam has none)
        Some((mut sheet, None)) => {
            if let Some((wiki, logo)) = wikidata(&client, title).await {
                for k in ["publisher", "developer", "genre", "released", "year"] {
                    if sheet[k].is_null() || sheet[k] == "" {
                        sheet[k] = wiki[k].clone();
                    }
                }
                Some((sheet, logo))
            } else {
                Some((sheet, None))
            }
        }
        None => wikidata(&client, title).await,
    };
    fs::create_dir_all(&dir).ok()?;
    let Some((mut sheet, logo)) = found else {
        let _ = fs::write(&none, b"");
        return None;
    };
    if let Some(bytes) = logo {
        let ext = if bytes.starts_with(&[0x89, b'P']) { "png" } else { "jpg" };
        let file = dir.join(format!("{id}.logo.{ext}"));
        if fs::write(&file, &bytes).is_ok() {
            sheet["logo"] = json!(file.file_name().and_then(|f| f.to_str()));
        }
    }
    sheet["title"] = json!(title);
    let _ = fs::write(dir.join(format!("{id}.json")), serde_json::to_string_pretty(&sheet).ok()?);
    let _ = fs::remove_file(&none);
    Some(sheet)
}

/// The sheet with its logo as a data: URL, for the window.
pub fn for_window(data: &Path, mut sheet: Value) -> Value {
    let logo = sheet["logo"].as_str().map(|f| dir(data).join(f)).and_then(|p| data_url(&p));
    sheet["logo"] = json!(logo);
    sheet
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn years_from_dates() {
        assert_eq!(year_of("28 Aug, 2014"), Some(2014));
        assert_eq!(year_of("+2011-07-20T00:00:00Z"), Some(2011));
        assert_eq!(year_of("Coming soon"), None);
        assert_eq!(year_of("12345"), None);
    }
    /// online: cargo test --release meta::tests::looks_up -- --ignored --nocapture
    #[test]
    #[ignore]
    fn looks_up() {
        let dir = std::env::temp_dir().join("x2-meta-test");
        let _ = fs::remove_dir_all(&dir);
        for (id, title) in [("ikaruga", "Ikaruga"), ("raiden4", "Raiden IV"), ("yatagarasu", "Yatagarasu"), ("chaoscode", "Chaos Code")] {
            let m = tauri::async_runtime::block_on(lookup(&dir, id, title));
            println!("{id}: {}", m.map(|m| m.to_string()).unwrap_or("-".into()));
        }
    }
}
