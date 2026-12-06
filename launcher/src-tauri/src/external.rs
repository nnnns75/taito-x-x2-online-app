//! Opening web pages and folders outside the app. From the AppImage, the system's opener
//! (xdg-open) inherited the AppImage's environment: its LD_LIBRARY_PATH made `flatpak run` (the
//! Steam Deck's Firefox is a flatpak) load the AppImage's older OpenSSL and stop at once, so no
//! link opened. Here it gets the environment back without the AppImage's paths.

#[cfg(target_os = "linux")]
use std::process::{Command, Stdio};
use tauri::AppHandle;
use tauri_plugin_opener::OpenerExt;

/// `program`, with the variables the AppImage set removed (PATH and XDG_DATA_DIRS keep their
/// entries outside the AppImage); None when not running from an AppImage.
#[cfg(target_os = "linux")]
pub(crate) fn outside_command(program: &str) -> Option<Command> {
    let appdir = std::env::var("APPDIR").ok().filter(|d| !d.is_empty())?;
    let mut cmd = Command::new(program);
    for (key, value) in std::env::vars_os() {
        let v = value.to_string_lossy();
        if !v.contains(appdir.as_str()) {
            continue;
        }
        let k = key.to_string_lossy();
        if k == "PATH" || k == "XDG_DATA_DIRS" {
            let kept: Vec<&str> = v.split(':').filter(|p| !p.is_empty() && !p.contains(appdir.as_str())).collect();
            cmd.env(&key, kept.join(":"));
        } else {
            cmd.env_remove(&key);
        }
    }
    for k in ["APPDIR", "APPIMAGE", "ARGV0", "OWD", "PYTHONDONTWRITEBYTECODE", "GTK_THEME", "QT_WAYLAND_RECONNECT"] {
        cmd.env_remove(k);
    }
    cmd.stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null());
    Some(cmd)
}

#[cfg(target_os = "linux")]
fn xdg_open(target: &str) -> Option<Result<(), String>> {
    let mut cmd = outside_command("xdg-open")?;
    Some(cmd.arg(target).spawn().map(|mut child| {
        // reaped in the background, so no zombie is left
        std::thread::spawn(move || {
            let _ = child.wait();
        });
    }).map_err(|e| format!("xdg-open: {e}")))
}

/// Opens a web page (https only) in the user's browser.
pub fn open_url(app: &AppHandle, url: &str) -> Result<(), String> {
    if !url.starts_with("https://") {
        return Err("Only https links are opened.".into());
    }
    #[cfg(target_os = "linux")]
    if let Some(r) = xdg_open(url) {
        return r;
    }
    app.opener().open_url(url, None::<&str>).map_err(|e| e.to_string())
}

/// Shows a file or folder in the file manager (from the AppImage: opens its folder).
pub fn reveal(app: &AppHandle, path: &str) -> Result<(), String> {
    #[cfg(target_os = "linux")]
    {
        let p = std::path::Path::new(path);
        let dir = if p.is_dir() { p } else { p.parent().unwrap_or(p) };
        if let Some(r) = xdg_open(&dir.to_string_lossy()) {
            return r;
        }
    }
    app.opener().reveal_item_in_dir(path).map_err(|e| e.to_string())
}

#[tauri::command]
pub fn open_external(app: AppHandle, url: String) -> Result<(), String> {
    open_url(&app, &url)
}

#[tauri::command]
pub fn reveal_path(app: AppHandle, path: String) -> Result<(), String> {
    reveal(&app, &path)
}

#[cfg(all(test, target_os = "linux"))]
mod tests {
    #[test]
    fn strips_the_appimage_paths() {
        let path = std::env::var_os("PATH");
        std::env::set_var("APPDIR", "/tmp/.mount_test");
        std::env::set_var("X2_TEST_LD", "/tmp/.mount_test/usr/lib");
        std::env::set_var("PATH", "/tmp/.mount_test/usr/bin:/usr/bin");
        let cmd = super::outside_command("true").unwrap();
        let envs: Vec<_> = cmd.get_envs().map(|(k, v)| (k.to_string_lossy().into_owned(), v.map(|v| v.to_string_lossy().into_owned()))).collect();
        assert!(envs.contains(&("X2_TEST_LD".into(), None)));
        assert!(envs.contains(&("PATH".into(), Some("/usr/bin".into()))));
        if let Some(p) = path {
            std::env::set_var("PATH", p);
        }
        std::env::remove_var("APPDIR");
        assert!(envs.contains(&("APPDIR".into(), None)));
    }
}
