//! Installing a new release from the launcher (« Installer et redémarrer »): the release's zip for
//! this system is downloaded from the project's GitHub releases only, checked against the SHA-256
//! GitHub publishes with it, unpacked, and its files put in place of the installed ones; then the
//! launcher starts again. The library, settings, account and replays are elsewhere (the data
//! folder) and are not touched.
//!
//! Linux: the running AppImage ($APPIMAGE) is replaced (the old one kept as `<name>.ancien`); the
//! package's llvm/ folder next to it is updated too, or, for an install without it (the AppImage
//! started by ~/.local/bin/typex-recomp), the fix library's files in ~/.local/share/typex2-llvm.
//! A file in use keeps running from its old copy: each new file is written beside its target and
//! renamed over it.
//! Windows: a running program can't be overwritten but can be renamed: each replaced file is moved
//! to `<name>.old-update` first; those are deleted at the next start (`cleanup`).
use serde::Deserialize;
use serde_json::json;
use sha2::{Digest, Sha256};
use std::fs;
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::Duration;
use tauri::{AppHandle, Emitter, Manager};

const RELEASE_BY_TAG: &str = "https://api.github.com/repos/nnnns75/taito-x-x2-online-app/releases/tags/";
const MAX_ZIP: u64 = 3 << 30;
#[cfg_attr(not(windows), allow(dead_code))]
const OLD: &str = "old-update";

#[derive(Deserialize, Clone)]
pub(crate) struct Asset {
    pub name: String,
    #[serde(default)]
    pub size: u64,
    #[serde(default)]
    pub browser_download_url: String,
    #[serde(default)]
    pub digest: Option<String>,
}

/// The release file for this system: TypeX-Recomp-<version>-Linux-SteamOS.zip or -Windows.zip.
pub(crate) fn platform_asset(assets: &[Asset]) -> Option<&Asset> {
    let suffix = if cfg!(target_os = "linux") {
        "-Linux-SteamOS.zip"
    } else if cfg!(windows) {
        "-Windows.zip"
    } else {
        return None;
    };
    assets.iter().find(|a| a.name.starts_with("TypeX-Recomp-") && a.name.ends_with(suffix))
}

/// The link stays on GitHub's release downloads of the project.
fn download_allowed(url: &str) -> bool {
    url.starts_with("https://github.com/nnnns75/taito-x-x2-online-app/releases/download/")
}

fn progress(app: &AppHandle, v: serde_json::Value) {
    let _ = app.emit("update-progress", v);
}

fn client(timeout: Option<Duration>) -> Result<reqwest::blocking::Client, String> {
    let mut b = reqwest::blocking::Client::builder()
        .https_only(true)
        .redirect(reqwest::redirect::Policy::limited(5))
        .connect_timeout(Duration::from_secs(10))
        .user_agent(concat!("typex2-launcher/", env!("CARGO_PKG_VERSION")));
    if let Some(t) = timeout {
        b = b.timeout(t);
    }
    b.build().map_err(|e| e.to_string())
}

#[derive(Deserialize)]
struct Release {
    tag_name: String,
    draft: bool,
    #[serde(default)]
    assets: Vec<Asset>,
}

fn fetch_asset(tag: &str) -> Result<Asset, String> {
    if !tag.starts_with('v') || !tag[1..].chars().all(|c| c.is_ascii_alphanumeric() || c == '.' || c == '-') {
        return Err("The release tag is not a version.".into());
    }
    let body = client(Some(Duration::from_secs(20)))?
        .get(format!("{RELEASE_BY_TAG}{tag}"))
        .header("Accept", "application/vnd.github+json")
        .send()
        .and_then(|r| r.error_for_status())
        .and_then(|r| r.bytes())
        .map_err(|e| format!("GitHub: {e}"))?;
    let r: Release = serde_json::from_slice(&body).map_err(|_| "GitHub sent an invalid answer.".to_string())?;
    if r.draft || r.tag_name != tag {
        return Err("This release can't be installed.".into());
    }
    let a = platform_asset(&r.assets).ok_or("This release has no package for this system.")?.clone();
    if !download_allowed(&a.browser_download_url) || a.size == 0 || a.size > MAX_ZIP {
        return Err("This release's package can't be installed.".into());
    }
    Ok(a)
}

fn download(on: &dyn Fn(serde_json::Value), a: &Asset, to: &Path) -> Result<(), String> {
    let mut resp = client(None)?.get(&a.browser_download_url).send().map_err(|e| format!("Download: {e}"))?;
    if !resp.status().is_success() {
        return Err(format!("Download: {}", resp.status()));
    }
    let mut file = fs::File::create(to).map_err(|e| e.to_string())?;
    let mut h = Sha256::new();
    let (mut got, mut shown) = (0u64, 0u64);
    let mut buf = vec![0u8; 1 << 16];
    on(json!({"step": "download", "done": 0, "total": a.size}));
    loop {
        let n = resp.read(&mut buf).map_err(|e| format!("Download: {e}"))?;
        if n == 0 {
            break;
        }
        got += n as u64;
        if got > a.size {
            return Err("The download is larger than announced.".into());
        }
        h.update(&buf[..n]);
        file.write_all(&buf[..n]).map_err(|e| e.to_string())?;
        if got - shown >= 1 << 20 {
            shown = got;
            on(json!({"step": "download", "done": got, "total": a.size}));
        }
    }
    file.flush().map_err(|e| e.to_string())?;
    if got != a.size {
        return Err("The download is incomplete.".into());
    }
    if let Some(want) = a.digest.as_deref().and_then(|d| d.strip_prefix("sha256:")) {
        if format!("{:x}", h.finalize()) != want.to_ascii_lowercase() {
            return Err("The downloaded package is not the published one (its checksum differs).".into());
        }
    }
    Ok(())
}

fn unpack(zip: &Path, to: &Path) -> Result<PathBuf, String> {
    let _ = fs::remove_dir_all(to);
    fs::create_dir_all(to).map_err(|e| e.to_string())?;
    let mut cmd = if cfg!(target_os = "linux") {
        // the system's unzip, without the AppImage's libraries
        #[cfg(target_os = "linux")]
        let mut c = crate::external::outside_command("unzip").unwrap_or_else(|| Command::new("unzip"));
        #[cfg(not(target_os = "linux"))]
        let mut c = Command::new("unzip");
        c.arg("-q").arg(zip).arg("-d").arg(to);
        c
    } else {
        let mut c = Command::new("tar");
        c.arg("-xf").arg(zip).arg("-C").arg(to);
        c
    };
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        cmd.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
    }
    let out = cmd.stdin(Stdio::null()).output().map_err(|e| format!("Unpacking: {e}"))?;
    if !out.status.success() {
        return Err(format!("Unpacking failed: {}", String::from_utf8_lossy(&out.stderr).trim()));
    }
    // the zip holds one folder, TypeX-Recomp-<version>-<system>
    let mut dirs = fs::read_dir(to).map_err(|e| e.to_string())?.flatten().filter(|e| e.path().is_dir());
    let root = dirs.next().map(|e| e.path()).ok_or("The package is empty.")?;
    let main = if cfg!(windows) { "Type X Recomp.exe" } else { "TypeX-Recomp.AppImage" };
    if !root.join(main).is_file() {
        return Err("This is not a Type X Recomp package.".into());
    }
    Ok(root)
}

/// Every file (and link) under `dir`, as paths relative to it.
fn files(dir: &Path) -> Vec<PathBuf> {
    let mut out = vec![];
    let mut stack = vec![PathBuf::new()];
    while let Some(rel) = stack.pop() {
        let Ok(rd) = fs::read_dir(dir.join(&rel)) else { continue };
        for e in rd.flatten() {
            let r = rel.join(e.file_name());
            match e.file_type() {
                Ok(t) if t.is_dir() => stack.push(r),
                Ok(_) => out.push(r),
                Err(_) => {}
            }
        }
    }
    out
}

/// Puts `src` at `dst`: a rename when they share a disk, else a copy beside `dst` renamed over it.
fn place(src: &Path, dst: &Path) -> Result<(), String> {
    if let Some(p) = dst.parent() {
        fs::create_dir_all(p).map_err(|e| e.to_string())?;
    }
    #[cfg(windows)]
    if dst.exists() {
        let old = dst.with_file_name(format!("{}.{OLD}", dst.file_name().unwrap_or_default().to_string_lossy()));
        let _ = fs::remove_file(&old);
        fs::rename(dst, &old).map_err(|e| format!("{}: {e}", dst.display()))?;
    }
    if fs::rename(src, dst).is_ok() {
        return Ok(());
    }
    let tmp = dst.with_file_name(format!("{}.new-update", dst.file_name().unwrap_or_default().to_string_lossy()));
    let _ = fs::remove_file(&tmp);
    let meta = fs::symlink_metadata(src).map_err(|e| e.to_string())?;
    #[cfg(unix)]
    if meta.file_type().is_symlink() {
        std::os::unix::fs::symlink(fs::read_link(src).map_err(|e| e.to_string())?, &tmp).map_err(|e| e.to_string())?;
        return fs::rename(&tmp, dst).map_err(|e| format!("{}: {e}", dst.display()));
    }
    let _ = meta;
    fs::copy(src, &tmp).map_err(|e| format!("{}: {e}", dst.display()))?;
    fs::rename(&tmp, dst).map_err(|e| format!("{}: {e}", dst.display()))
}

/// Where each file of the package goes on this install.
fn targets(root: &Path) -> Result<Vec<(PathBuf, PathBuf)>, String> {
    let mut out = vec![];
    #[cfg(target_os = "linux")]
    {
        let appimage = PathBuf::from(std::env::var_os("APPIMAGE").ok_or("Automatic install works from the AppImage only.")?);
        let dir = appimage.parent().ok_or("No AppImage folder.")?.to_path_buf();
        let package = dir.join("typex-recomp.sh").is_file();
        let own_llvm = dir.join("llvm").is_dir();
        let home_llvm = std::env::var_os("HOME").map(|h| Path::new(&h).join(".local/share/typex2-llvm")).filter(|p| p.is_dir());
        for rel in files(root) {
            let src = root.join(&rel);
            let s = rel.to_string_lossy().replace('\\', "/");
            let dst = if s == "TypeX-Recomp.AppImage" {
                Some(appimage.clone())
            } else if let Some(sub) = s.strip_prefix("llvm/") {
                if own_llvm {
                    Some(dir.join(&rel))
                } else if let (Some(h), false) = (&home_llvm, sub.contains('/')) {
                    // without the package's llvm/: only the fix library's files (x2-*), not the compiler
                    sub.starts_with("x2-").then(|| h.join(sub))
                } else {
                    None
                }
            } else if package {
                Some(dir.join(&rel))
            } else {
                None
            };
            if let Some(d) = dst {
                out.push((src, d));
            }
        }
    }
    #[cfg(windows)]
    {
        let exe = std::env::current_exe().map_err(|e| e.to_string())?;
        let dir = exe.parent().ok_or("No program folder.")?.to_path_buf();
        for rel in files(root) {
            let dst = if rel.as_os_str() == "Type X Recomp.exe" { exe.clone() } else { dir.join(&rel) };
            out.push((root.join(&rel), dst));
        }
    }
    Ok(out)
}

/// The launcher, started again once this one has quit (2 s later: the network relay's port is free).
fn restart_command() -> Result<Command, String> {
    #[cfg(target_os = "linux")]
    {
        let appimage = PathBuf::from(std::env::var_os("APPIMAGE").ok_or("No AppImage.")?);
        let dir = appimage.parent().unwrap_or(Path::new("/")).to_path_buf();
        let home_script = std::env::var_os("HOME").map(|h| Path::new(&h).join(".local/bin/typex-recomp"));
        let target = if dir.join("typex-recomp.sh").is_file() {
            dir.join("typex-recomp.sh")
        } else if let Some(s) = home_script.filter(|s| s.is_file()) {
            s
        } else {
            appimage
        };
        let mut cmd = crate::external::outside_command("bash").unwrap_or_else(|| Command::new("bash"));
        cmd.arg("-c").arg("sleep 2; exec \"$0\"").arg(target).current_dir(dir);
        cmd.stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null());
        #[cfg(unix)]
        {
            use std::os::unix::process::CommandExt;
            cmd.process_group(0);
        }
        Ok(cmd)
    }
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        let exe = std::env::current_exe().map_err(|e| e.to_string())?;
        let mut cmd = Command::new(&exe);
        cmd.env("X2_UPDATE_WAIT", "2").current_dir(exe.parent().unwrap_or(Path::new(".")));
        cmd.creation_flags(0x0000_0008 | 0x0000_0200); // DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP
        Ok(cmd)
    }
    #[cfg(not(any(target_os = "linux", windows)))]
    Err("Automatic install is not available on this system.".into())
}

fn install(app: &AppHandle, data: &Path, tag: &str) -> Result<(), String> {
    let asset = fetch_asset(tag)?;
    let dir = data.join("update");
    fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
    let zip = dir.join(&asset.name);
    let result = (|| {
        download(&|v| progress(app, v), &asset, &zip)?;
        progress(app, json!({"step": "unpack"}));
        let root = unpack(&zip, &dir.join("files"))?;
        let _ = fs::remove_file(&zip);
        let plan = targets(&root)?;
        if plan.is_empty() {
            return Err("Nothing to install.".into());
        }
        progress(app, json!({"step": "install"}));
        #[cfg(target_os = "linux")]
        if let Some((_, appimage)) = plan.iter().find(|(s, _)| s.ends_with("TypeX-Recomp.AppImage")) {
            // the previous version, kept beside the new one
            let keep = appimage.with_file_name(format!("{}.ancien", appimage.file_name().unwrap_or_default().to_string_lossy()));
            let _ = fs::remove_file(&keep);
            let _ = fs::hard_link(appimage, &keep).or_else(|_| fs::copy(appimage, &keep).map(|_| ()));
        }
        for (src, dst) in &plan {
            place(src, dst)?;
        }
        Ok(())
    })();
    let _ = fs::remove_file(&zip);
    let _ = fs::remove_dir_all(dir.join("files"));
    result
}

/// Downloads and installs release `tag`, then restarts the launcher.
#[tauri::command]
pub async fn install_update(app: AppHandle, tag: String) -> Result<(), String> {
    if cfg!(target_os = "android") {
        return Err("Automatic install is not available on this system.".into());
    }
    {
        let state = app.state::<crate::AppState>();
        if state.running.lock().map(|r| r.is_some()).unwrap_or(true) {
            return Err("Close the game first.".into());
        }
    }
    let data = app.state::<crate::AppState>().data.clone();
    let a = app.clone();
    tauri::async_runtime::spawn_blocking(move || install(&a, &data, &tag)).await.map_err(|e| e.to_string())??;
    progress(&app, json!({"step": "restart"}));
    restart_command()?.spawn().map_err(|e| format!("Restart: {e}"))?;
    std::thread::sleep(Duration::from_millis(300));
    app.exit(0);
    Ok(())
}

/// At start: the files a Windows update moved aside, and a restart's wait for the old launcher.
pub fn startup() {
    if let Some(s) = std::env::var_os("X2_UPDATE_WAIT").and_then(|s| s.to_str().and_then(|s| s.parse::<u64>().ok())) {
        std::thread::sleep(Duration::from_secs(s.min(10)));
        std::env::remove_var("X2_UPDATE_WAIT");
    }
    #[cfg(windows)]
    if let Some(dir) = std::env::current_exe().ok().and_then(|e| e.parent().map(Path::to_path_buf)) {
        std::thread::spawn(move || {
            for rel in files(&dir) {
                if rel.to_string_lossy().ends_with(&format!(".{OLD}")) {
                    let _ = fs::remove_file(dir.join(rel));
                }
            }
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn asset(name: &str) -> Asset {
        Asset { name: name.into(), size: 1, browser_download_url: String::new(), digest: None }
    }

    #[test]
    fn picks_this_systems_package() {
        let list = [asset("TypeX-Recomp-0.9.2-Linux-SteamOS.zip"), asset("TypeX-Recomp-0.9.2-Windows.zip"), asset("TypeX-Recomp-Windows-lobby.zip")];
        let got = platform_asset(&list).map(|a| a.name.as_str());
        if cfg!(target_os = "linux") {
            assert_eq!(got, Some("TypeX-Recomp-0.9.2-Linux-SteamOS.zip"));
        } else if cfg!(windows) {
            assert_eq!(got, Some("TypeX-Recomp-0.9.2-Windows.zip"));
        }
        assert!(platform_asset(&[asset("TypeX-Recomp-Windows-lobby.zip")]).is_none() || !cfg!(windows));
    }

    #[test]
    fn downloads_only_from_the_project() {
        assert!(download_allowed("https://github.com/nnnns75/taito-x-x2-online-app/releases/download/v0.9.2/TypeX-Recomp-0.9.2-Windows.zip"));
        for u in ["http://github.com/nnnns75/taito-x-x2-online-app/releases/download/x", "https://github.com/other/repo/releases/download/x", "https://evil.com/nnnns75/taito-x-x2-online-app/releases/download/x"] {
            assert!(!download_allowed(u), "{u}");
        }
    }

    /// X2_TEST_ZIP=<a release zip> cargo test -- --ignored install_layouts : unpacks it and installs it
    /// over a copy shaped like the package (llvm/ beside the AppImage) and like an install whose fix
    /// library is in ~/.local/share/typex2-llvm.
    #[test]
    #[ignore]
    #[cfg(target_os = "linux")]
    fn install_layouts() {
        let zip = PathBuf::from(std::env::var("X2_TEST_ZIP").expect("X2_TEST_ZIP"));
        let t = std::env::temp_dir().join(format!("x2-install-{}", std::process::id()));
        let _ = fs::remove_dir_all(&t);
        let root = unpack(&zip, &t.join("files")).unwrap();
        // package layout
        let pkg = t.join("pkg");
        fs::create_dir_all(pkg.join("llvm")).unwrap();
        fs::write(pkg.join("typex-recomp.sh"), b"old").unwrap();
        fs::write(pkg.join("TypeX-Recomp.AppImage"), b"old").unwrap();
        fs::write(pkg.join("llvm/x2-utf8fix.so"), b"old").unwrap();
        fs::write(pkg.join("llvm/x2-rank.txt"), b"mine").unwrap();
        std::env::set_var("APPIMAGE", pkg.join("TypeX-Recomp.AppImage"));
        let plan = targets(&root).unwrap();
        for (s, d) in &plan {
            let tmp = t.join("copy");
            let _ = fs::remove_file(&tmp);
            if fs::symlink_metadata(s).unwrap().file_type().is_symlink() {
                std::os::unix::fs::symlink(fs::read_link(s).unwrap(), &tmp).unwrap();
            } else {
                fs::copy(s, &tmp).unwrap();
            }
            place(&tmp, d).unwrap();
        }
        assert!(fs::metadata(pkg.join("TypeX-Recomp.AppImage")).unwrap().len() > 1_000_000);
        assert!(fs::metadata(pkg.join("llvm/x2-utf8fix.so")).unwrap().len() > 1000);
        assert!(pkg.join("llvm/wrap").exists());
        assert_eq!(fs::read(pkg.join("llvm/x2-rank.txt")).unwrap(), b"mine");
        // AppImage alone, fix library in $HOME/.local/share/typex2-llvm
        let solo = t.join("solo");
        let home = t.join("home");
        fs::create_dir_all(&solo).unwrap();
        fs::create_dir_all(home.join(".local/share/typex2-llvm")).unwrap();
        fs::write(solo.join("TypeX-Recomp.AppImage"), b"old").unwrap();
        std::env::set_var("APPIMAGE", solo.join("TypeX-Recomp.AppImage"));
        let real_home = std::env::var_os("HOME");
        std::env::set_var("HOME", &home);
        let plan = targets(&root).unwrap();
        if let Some(h) = real_home {
            std::env::set_var("HOME", h);
        }
        let dsts: Vec<_> = plan.iter().map(|(_, d)| d.clone()).collect();
        assert!(dsts.contains(&solo.join("TypeX-Recomp.AppImage")));
        assert!(dsts.contains(&home.join(".local/share/typex2-llvm/x2-utf8fix.so")));
        assert!(dsts.iter().all(|d| d.starts_with(&solo) || d.starts_with(home.join(".local/share/typex2-llvm"))));
        assert!(!dsts.iter().any(|d| d.to_string_lossy().contains("/wrap/") || d.ends_with("LISEZMOI.txt")));
        eprintln!("package: {} files, AppImage alone: {} files", fs::read_dir(&pkg).unwrap().count(), plan.len());
        let _ = fs::remove_dir_all(&t);
    }

    /// A real download from the project's releases (0.9.0's Windows zip, 87 MB): redirect, size, SHA-256.
    #[test]
    #[ignore]
    fn real_download_checks_the_digest() {
        let r: Release = serde_json::from_slice(
            &client(Some(Duration::from_secs(20))).unwrap().get(format!("{RELEASE_BY_TAG}v0.9.0")).send().unwrap().bytes().unwrap(),
        )
        .unwrap();
        let mut a = r.assets.into_iter().find(|a| a.name.ends_with("-Windows.zip")).unwrap();
        assert!(download_allowed(&a.browser_download_url) && a.digest.is_some());
        let to = std::env::temp_dir().join(format!("x2-dl-{}.zip", std::process::id()));
        download(&|_| {}, &a, &to).unwrap();
        a.digest = Some(format!("sha256:{}", "0".repeat(64)));
        assert!(download(&|_| {}, &a, &to).unwrap_err().contains("checksum"));
        let _ = fs::remove_file(&to);
    }

    #[test]
    fn places_files_over_old_ones() {
        let d = std::env::temp_dir().join(format!("x2-selfupdate-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(d.join("new/sub")).unwrap();
        fs::write(d.join("new/sub/a.txt"), b"new").unwrap();
        fs::create_dir_all(d.join("old/sub")).unwrap();
        fs::write(d.join("old/sub/a.txt"), b"old").unwrap();
        assert_eq!(files(&d.join("new")), vec![PathBuf::from("sub/a.txt")]);
        place(&d.join("new/sub/a.txt"), &d.join("old/sub/a.txt")).unwrap();
        assert_eq!(fs::read(d.join("old/sub/a.txt")).unwrap(), b"new");
        let _ = fs::remove_dir_all(&d);
    }
}
