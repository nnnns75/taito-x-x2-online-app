//! Replays of online matches. The netplay library (x2-utf8fix / x2-netwin) records the confirmed
//! buttons of both players into the file named by X2_REPLAY_FILE (<base>.x2rp: a 64-byte header,
//! then 12 bytes a frame) and, once the two consoles have exchanged their profiles, the pseudos
//! and ranks of both players into <base>.x2rp.joueurs ("side rank pseudo" a line). The launcher
//! writes <base>.json when the match starts: date, game, mode and what it knows of the players
//! (from the lobby: both; in a direct match: only this player). X2NET_MODE=replay plays one back.

use serde_json::{json, Value};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

const HEADER: u64 = 64;
const RECORD: u64 = 12;

pub fn dir(data: &Path) -> PathBuf {
    data.join("replays")
}

/// "2026-12-06_01-40-12" (UTC) for `secs` since 1970.
fn stamp(secs: u64) -> String {
    let days = (secs / 86400) as i64;
    let rest = secs % 86400;
    // civil_from_days (Howard Hinnant)
    let z = days + 719468;
    let era = z.div_euclid(146097);
    let doe = z - era * 146097;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let y = yoe + era * 400 + if m <= 2 { 1 } else { 0 };
    format!("{y:04}-{m:02}-{d:02}_{:02}-{:02}-{:02}", rest / 3600, rest % 3600 / 60, rest % 60)
}

fn take_rank(env: &mut HashMap<String, String>, key: &str) -> Value {
    env.remove(key).and_then(|v| v.parse::<i64>().ok()).map_or(Value::Null, Value::from)
}

/// For an online match (X2NET_MODE host, join or watch): names the replay file in `env`
/// (X2_REPLAY_FILE) and writes its description. The keys X2RP_* (what the page knows of the match)
/// are taken out of `env`: X2RP_TITLE, X2RP_ME_RANK, X2RP_OP_NAME, X2RP_OP_RANK; a spectator (watch,
/// side 0) gives the two players instead: X2RP_P1_NAME, X2RP_P1_RANK, X2RP_P2_NAME, X2RP_P2_RANK.
pub fn prepare(data: &Path, game: &str, env: &mut HashMap<String, String>) -> Option<PathBuf> {
    prune(data);
    let title = env.remove("X2RP_TITLE");
    let me_rank = take_rank(env, "X2RP_ME_RANK");
    let op_name = env.remove("X2RP_OP_NAME").filter(|n| !n.is_empty());
    let op_rank = take_rank(env, "X2RP_OP_RANK");
    let p1 = (env.remove("X2RP_P1_NAME").filter(|n| !n.is_empty()), take_rank(env, "X2RP_P1_RANK"));
    let p2 = (env.remove("X2RP_P2_NAME").filter(|n| !n.is_empty()), take_rank(env, "X2RP_P2_RANK"));
    let side = match env.get("X2NET_MODE").map(String::as_str) {
        Some("host" | "1") => 1,
        Some("join" | "2") => 2,
        Some("watch") => 0,
        _ => return None,
    };
    let dir = dir(data);
    std::fs::create_dir_all(&dir).ok()?;
    let secs = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
    let safe: String = game.chars().filter(|c| c.is_ascii_alphanumeric() || *c == '-' || *c == '_').collect();
    let base = format!("{}_{safe}", stamp(secs));
    let players = if side == 0 {
        vec![json!({"side": 1, "pseudo": p1.0, "rank": p1.1}), json!({"side": 2, "pseudo": p2.0, "rank": p2.1})]
    } else {
        let me = json!({"side": side, "pseudo": env.get("X2NET_NAME"), "rank": me_rank});
        let op = json!({"side": 3 - side, "pseudo": op_name, "rank": op_rank});
        if side == 1 { vec![me, op] } else { vec![op, me] }
    };
    let desc = json!({
        "version": 1,
        "time": secs,
        "game": game,
        "title": title,
        "mode": if side == 0 { "watch" } else if env.contains_key("X2NET_MATCH") { "lobby" } else { "direct" },
        "side": side,
        "players": players,
    });
    std::fs::write(dir.join(format!("{base}.json")), serde_json::to_vec_pretty(&desc).ok()?).ok()?;
    let file = dir.join(format!("{base}.x2rp"));
    env.insert("X2_REPLAY_FILE".into(), file.to_string_lossy().into_owned());
    Some(file)
}

/// Pseudos and ranks the library wrote ("side rank pseudo" a line).
fn read_players(path: &Path) -> Vec<(i64, i64, String)> {
    let Ok(text) = std::fs::read_to_string(path) else { return vec![] };
    text.lines()
        .filter_map(|l| {
            let mut it = l.splitn(3, ' ');
            let side = it.next()?.parse().ok()?;
            let rank = it.next()?.parse().ok()?;
            Some((side, rank, it.next().unwrap_or("").trim().to_string()))
        })
        .collect()
}

/// A replay's id: its base name, checked (no path in it).
fn valid_id(id: &str) -> bool {
    !id.is_empty() && id.len() < 200 && id.chars().all(|c| c.is_ascii_alphanumeric() || c == '-' || c == '_')
}

/// How long a replay is kept: a week after its match, it is deleted.
pub const KEEP: std::time::Duration = std::time::Duration::from_secs(7 * 24 * 3600);

/// Deletes the replays older than KEEP (their files' last change, so a match still being
/// recorded is never touched). Called when the list is read and when a match starts.
pub fn prune(data: &Path) {
    let Ok(rd) = std::fs::read_dir(dir(data)) else { return };
    let now = std::time::SystemTime::now();
    for e in rd.flatten() {
        let name = e.file_name();
        let name = name.to_string_lossy();
        if !(name.ends_with(".json") || name.ends_with(".x2rp") || name.ends_with(".x2rp.joueurs")) {
            continue;
        }
        let old = e.metadata().and_then(|m| m.modified()).ok().and_then(|t| now.duration_since(t).ok()).is_some_and(|age| age > KEEP);
        if old {
            let _ = std::fs::remove_file(e.path());
        }
    }
}

/// The replays, newest first: the description, completed with the library's players, the file and
/// the length in seconds. Matches that recorded nothing (no file, or the header only) are left out.
pub fn list(data: &Path) -> Vec<Value> {
    prune(data);
    let dir = dir(data);
    let Ok(rd) = std::fs::read_dir(&dir) else { return vec![] };
    let mut out = vec![];
    for e in rd.flatten() {
        let path = e.path();
        if path.extension().and_then(|x| x.to_str()) != Some("json") {
            continue;
        }
        let Some(id) = path.file_stem().and_then(|s| s.to_str()).map(str::to_string) else { continue };
        if !valid_id(&id) {
            continue;
        }
        let file = dir.join(format!("{id}.x2rp"));
        let size = std::fs::metadata(&file).map(|m| m.len()).unwrap_or(0);
        if size <= HEADER {
            continue;
        }
        let Ok(mut desc) = std::fs::read(&path).map_err(|_| ()).and_then(|b| serde_json::from_slice::<Value>(&b).map_err(|_| ())) else { continue };
        let mut joueurs = file.clone().into_os_string();
        joueurs.push(".joueurs");
        let known = read_players(Path::new(&joueurs));
        if let Some(players) = desc.get_mut("players").and_then(Value::as_array_mut) {
            for p in players.iter_mut() {
                let side = p["side"].as_i64().unwrap_or(0);
                if let Some((_, rank, pseudo)) = known.iter().find(|k| k.0 == side) {
                    if p["pseudo"].as_str().map_or(true, str::is_empty) && !pseudo.is_empty() {
                        p["pseudo"] = Value::from(pseudo.clone());
                    }
                    if p["rank"].is_null() {
                        p["rank"] = Value::from(*rank);
                    }
                }
            }
        }
        desc["id"] = Value::from(id);
        desc["file"] = Value::from(file.to_string_lossy().into_owned());
        desc["seconds"] = Value::from((size - HEADER) / RECORD / 60);
        out.push(desc);
    }
    out.sort_by_key(|d| std::cmp::Reverse(d["time"].as_u64().unwrap_or(0)));
    out
}

/// The game and the environment that play replay `id` back.
pub fn playback(data: &Path, id: &str) -> Result<(String, HashMap<String, String>), String> {
    if !valid_id(id) {
        return Err("Invalid replay.".into());
    }
    let dir = dir(data);
    let desc: Value = std::fs::read(dir.join(format!("{id}.json")))
        .ok()
        .and_then(|b| serde_json::from_slice(&b).ok())
        .ok_or("This replay is gone.")?;
    let game = desc["game"].as_str().ok_or("This replay names no game.")?.to_string();
    let file = dir.join(format!("{id}.x2rp"));
    if !file.is_file() {
        return Err("This replay is gone.".into());
    }
    let mut env = HashMap::new();
    env.insert("X2NET_MODE".into(), "replay".into());
    env.insert("X2_REPLAY_FILE".into(), file.to_string_lossy().into_owned());
    Ok((game, env))
}

pub fn delete(data: &Path, id: &str) -> Result<(), String> {
    if !valid_id(id) {
        return Err("Invalid replay.".into());
    }
    let dir = dir(data);
    for name in [format!("{id}.json"), format!("{id}.x2rp"), format!("{id}.x2rp.joueurs")] {
        let p = dir.join(name);
        if p.exists() {
            std::fs::remove_file(&p).map_err(|e| e.to_string())?;
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn prunes_old_replays() {
        let data = std::env::temp_dir().join(format!("x2-replay-prune-{}", std::process::id()));
        let d = dir(&data);
        std::fs::create_dir_all(&d).unwrap();
        let old = d.join("old.x2rp");
        let new = d.join("new.x2rp");
        std::fs::write(&old, b"x").unwrap();
        std::fs::write(&new, b"x").unwrap();
        let f = std::fs::File::options().write(true).open(&old).unwrap();
        f.set_modified(std::time::SystemTime::now() - KEEP - std::time::Duration::from_secs(60)).unwrap();
        drop(f);
        prune(&data);
        assert!(!old.exists());
        assert!(new.exists());
        let _ = std::fs::remove_dir_all(&data);
    }

    #[test]
    fn records_a_watched_match() {
        let data = std::env::temp_dir().join(format!("x2-replays-watch-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&data);
        let mut env: HashMap<String, String> = [
            ("X2NET_MODE", "watch"),
            ("X2NET_NAME", "Spectateur"),
            ("X2RP_P1_NAME", "Nico"),
            ("X2RP_P1_RANK", "14"),
            ("X2RP_P2_NAME", "Ryuji"),
            ("X2RP_P2_RANK", "7"),
        ]
        .into_iter()
        .map(|(k, v)| (k.to_string(), v.to_string()))
        .collect();
        let file = prepare(&data, "goketsuji", &mut env).unwrap();
        assert!(!env.keys().any(|k| k.starts_with("X2RP_")));
        assert_eq!(env["X2_REPLAY_FILE"], file.to_string_lossy());
        let desc: Value = serde_json::from_slice(&std::fs::read(file.with_extension("json")).unwrap()).unwrap();
        assert_eq!(desc["mode"], "watch");
        assert_eq!(desc["side"], 0);
        assert_eq!(desc["players"][0]["pseudo"], "Nico");
        assert_eq!(desc["players"][1]["rank"], 7);
        let _ = std::fs::remove_dir_all(&data);
    }

    #[test]
    fn stamps_dates() {
        assert_eq!(stamp(0), "1970-01-01_00-00-00");
        assert_eq!(stamp(1_796_521_212), "2026-12-06_01-40-12");
    }

    #[test]
    fn records_lists_and_deletes() {
        let data = std::env::temp_dir().join(format!("x2-replays-test-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&data);
        let mut env: HashMap<String, String> = [
            ("X2NET_MODE", "join"),
            ("X2NET_NAME", "Moi"),
            ("X2RP_TITLE", "Gouketsuji Ichizoku"),
            ("X2RP_ME_RANK", "3"),
        ]
        .into_iter()
        .map(|(k, v)| (k.to_string(), v.to_string()))
        .collect();
        let file = prepare(&data, "goketsuji", &mut env).unwrap();
        assert!(!env.contains_key("X2RP_TITLE") && env["X2_REPLAY_FILE"] == file.to_string_lossy());
        // nothing recorded yet: not listed
        assert!(list(&data).is_empty());
        std::fs::write(&file, vec![0u8; (HEADER + RECORD * 600) as usize]).unwrap();
        let mut j = file.clone().into_os_string();
        j.push(".joueurs");
        std::fs::write(&j, "2 3 Moi\n1 12 Rival du soir\n").unwrap();
        let l = list(&data);
        assert_eq!(l.len(), 1);
        assert_eq!(l[0]["seconds"], 10);
        assert_eq!(l[0]["players"][0]["pseudo"], "Rival du soir");
        assert_eq!(l[0]["players"][0]["rank"], 12);
        assert_eq!(l[0]["players"][1]["rank"], 3);
        let id = l[0]["id"].as_str().unwrap().to_string();
        let (game, penv) = playback(&data, &id).unwrap();
        assert_eq!(game, "goketsuji");
        assert_eq!(penv["X2NET_MODE"], "replay");
        assert!(playback(&data, "../x").is_err());
        delete(&data, &id).unwrap();
        assert!(list(&data).is_empty() && !file.exists());
        let _ = std::fs::remove_dir_all(&data);
    }

    #[test]
    fn offline_launch_records_nothing() {
        let mut env = HashMap::new();
        assert!(prepare(Path::new("/nonexistent"), "goketsuji", &mut env).is_none());
    }
}
