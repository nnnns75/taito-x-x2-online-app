//! Native ports (games::Game::script): the launcher's game settings turned into the port's own
//! settings before it starts. Senjin Aleste reads `game/aleste.ini` (its [config] section is
//! synchronised with the game's config.txt at start-up, see the port's README).
use crate::config::GameSettings;
use std::path::Path;

/// The launcher's X2_PAD buttons as the port's "launcher button numbers" (README: 9 LB, 10 RB,
/// 11 A, 12 B, 13 X, 14 Y); the triggers and stick clicks have none.
fn button_number(button: &str) -> Option<u8> {
    Some(match button {
        "l1" => 9,
        "r1" => 10,
        "south" => 11,
        "east" => 12,
        "west" => 13,
        "north" => 14,
        _ => return None,
    })
}

/// BUTTON_01..04 (Shot, Power-up, Rapid shot, Blow) from an X2_PAD line whose actions are 1-4;
/// the first button found for an action wins (the port takes one button per action). Empty = the
/// port's defaults (A B X Y).
fn aleste_buttons(pad: &str) -> Vec<(String, String)> {
    let mut pad = pad.trim().to_string();
    if pad.is_empty() {
        pad = "south=1,east=2,west=3,north=4".into();
    }
    let mut out: Vec<(String, String)> = Vec::new();
    for action in 1..=4u8 {
        let digit = char::from(b'0' + action);
        let button = pad
            .split([',', ' '])
            .filter_map(|p| p.split_once('='))
            .find(|(b, k)| k.trim() == digit.to_string() && button_number(b.trim()).is_some())
            .and_then(|(b, _)| button_number(b.trim()));
        out.push((format!("BUTTON_{action:02}"), button.map(|n| n.to_string()).unwrap_or_else(|| "0".into())));
    }
    out
}

/// `key=value` set in `[section]` of an ini text, the other lines kept as they are (the key
/// added at the end of the section, the section at the end of the file, when missing).
pub fn ini_set(text: &str, section: &str, key: &str, value: &str) -> String {
    let mut lines: Vec<String> = text.lines().map(str::to_string).collect();
    let header = format!("[{section}]");
    let start = lines.iter().position(|l| l.trim().eq_ignore_ascii_case(&header));
    let Some(start) = start else {
        if lines.last().is_some_and(|l| !l.trim().is_empty()) {
            lines.push(String::new());
        }
        lines.push(header);
        lines.push(format!("{key}={value}"));
        return lines.join("\n") + "\n";
    };
    let end = lines[start + 1..].iter().position(|l| l.trim_start().starts_with('[')).map_or(lines.len(), |i| start + 1 + i);
    let found = lines[start + 1..end].iter().position(|l| l.split_once('=').is_some_and(|(k, _)| k.trim().eq_ignore_ascii_case(key)));
    match found {
        Some(i) => lines[start + 1 + i] = format!("{key}={value}"),
        None => {
            // after the section's last non-empty line
            let mut at = end;
            while at > start + 1 && lines[at - 1].trim().is_empty() {
                at -= 1;
            }
            lines.insert(at, format!("{key}={value}"));
        }
    }
    lines.join("\n") + "\n"
}

/// Writes the settings a native port understands into its own files.
pub fn prepare(id: &str, dir: &Path, s: &GameSettings) -> Result<(), String> {
    if id != "senjinaleste" {
        return Ok(());
    }
    let ini = dir.join("game").join("aleste.ini");
    let mut text = std::fs::read_to_string(&ini).unwrap_or_default();
    let mut set = |k: &str, v: String| text = ini_set(&text, "config", k, &v);
    set("FULLSCREEN", (s.fullscreen as u8).to_string());
    set("FPS_DISP", (s.fps as u8).to_string());
    if s.scale > 0 {
        set("DISP_SCALE_X", (s.scale * 100).to_string());
        set("DISP_SCALE_Y", (s.scale * 100).to_string());
    }
    for (k, v) in aleste_buttons(&s.pad) {
        set(&k, v);
    }
    std::fs::write(&ini, text).map_err(|e| format!("Could not write {}: {e}", ini.display()))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ini_keys_are_set_in_their_section_only() {
        let t = "[config]\nFULLSCREEN=1\nFPS_DISP=0\n[video]\nlatency=1\n[config.sync]\nFULLSCREEN=1\n";
        let t = ini_set(t, "config", "FULLSCREEN", "0");
        let t = ini_set(&t, "config", "BUTTON_01", "11");
        assert_eq!(t, "[config]\nFULLSCREEN=0\nFPS_DISP=0\nBUTTON_01=11\n[video]\nlatency=1\n[config.sync]\nFULLSCREEN=1\n");
        assert_eq!(ini_set("", "config", "A", "1"), "[config]\nA=1\n");
    }

    #[test]
    fn pad_lines_become_aleste_buttons() {
        let b = aleste_buttons("");
        assert_eq!(b.iter().map(|(_, v)| v.as_str()).collect::<Vec<_>>(), ["11", "12", "13", "14"]);
        let b = aleste_buttons("south=2,east=1,west=3,north=-,l1=4,r1=-,l2=1,r2=-,l3=-,r3=-");
        assert_eq!(b.iter().map(|(_, v)| v.as_str()).collect::<Vec<_>>(), ["12", "11", "13", "9"]);
        let b = aleste_buttons("south=1,east=-,west=-,north=-,l1=-,r1=-,l2=-,r2=-,l3=-,r3=-");
        assert_eq!(b[1].1, "0"); // no button: the action is off
    }
}
