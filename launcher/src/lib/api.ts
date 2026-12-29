import type { AppStateData, DeviceList, GameMeta, GameSettings, ReleaseInfo, Replay } from "@/lib/types";
import { mockInvoke } from "@/lib/mockApi";

/** In the app: the Rust commands (src-tauri/src/lib.rs). In a plain browser (npm run dev):
 *  the mock, so the pages can be worked on without the app. */
export const inTauri = typeof window !== "undefined" && "__TAURI_INTERNALS__" in window;

async function call<T>(cmd: string, args?: Record<string, unknown>): Promise<T> {
  if (!inTauri) return mockInvoke(cmd, args) as Promise<T>;
  const { invoke } = await import("@tauri-apps/api/core");
  return invoke<T>(cmd, args);
}

export const api = {
  loadState: () => call<AppStateData>("load_state"),
  /** A game's art for its card (ES-DE media or a libretro thumbnail) as a data: URL, or null. */
  gameArt: (id: string) => call<string | null>("game_art", { id }),
  gameMeta: (id: string) => call<GameMeta | null>("game_meta", { id }),
  addGame: (path: string) => call<{ id: string; title: string }>("add_game", { path }),
  /** Every supported game under a folder of game folders, added (or its folder updated). */
  scanFolder: (path: string) => call<{ id: string; title: string; new: boolean }[]>("scan_folder", { path }),
  removeGame: (id: string, deleteBuilds: boolean) => call<void>("remove_game", { id, deleteBuilds }),
  saveGameSettings: (id: string, settings: GameSettings) => call<void>("save_game_settings", { id, settings }),
  saveBuildSettings: (ndk: string, jobs: number) => call<void>("save_build_settings", { ndk, jobs }),
  buildLibrary: (id: string) => call<void>("build_library", { id }),
  exportTarget: (target: string, ids: string[]) => call<void>("export", { target, ids }),
  installTools: (ids: string[]) => call<void>("install_tools", { ids }),
  removeTools: () => call<void>("remove_tools"),
  cancelJob: () => call<void>("cancel_job"),
  deleteBuilds: (id: string) => call<void>("delete_builds", { id }),
  launch: (id: string) => call<void>("launch", { id }),
  /** A lobby match: the game with the match's environment over its settings (nothing saved). */
  launchMatch: (id: string, env: Record<string, string>) => call<void>("launch_match", { id, env }),
  /** Recorded online matches, newest first. */
  listReplays: () => call<Replay[]>("list_replays"),
  /** The replays' folder (made if missing). */
  replaysFolder: () => call<string>("replays_folder"),
  playReplay: (id: string) => call<void>("play_replay", { id }),
  deleteReplay: (id: string) => call<void>("delete_replay", { id }),
  gameMode: () => call<boolean>("game_mode"),
  publicIp: () => call<{ ip: string; shared: boolean } | null>("public_ip"),
  /** x2-tailnet (the built-in Tailscale node): starting, running (with its address), error or missing. */
  tailnetStatus: () => call<{ state: "starting" | "running" | "error" | "missing"; ip?: string; error?: string }>("tailnet_status"),
  tailnetPeer: (ip: string) => call<void>("tailnet_peer", { ip }),
  /** A 64 × 64 RGBA avatar for the game's banner; returns its path. */
  writeAvatar: (name: string, rgba: number[]) => call<string>("write_avatar", { name, rgba }),
  stop: () => call<void>("stop"),
  /** The next controller button pressed (X2_PAD name), or null when cancelled. */
  readPad: () => call<string | null>("read_pad"),
  saveLanguage: (language: string) => call<void>("save_language", { language }),
  saveUpdateCheck: (enabled: boolean) => call<void>("save_update_check", { enabled }),
  /** The newest launcher release on GitHub, or null when there is none. */
  checkRelease: () => call<ReleaseInfo | null>("check_release"),
  openRelease: (tag: string) => call<void>("open_release", { tag }),
  installUpdate: (tag: string) => call<void>("install_update", { tag }),
  /** Android devices adb sees, or adb: false without adb. */
  listDevices: () => call<DeviceList>("list_devices"),
  /** The last export of a target to a device: "app" (installed) or "core" (copied for RetroArch). */
  sendExport: (target: string, serial: string) => call<string>("send_export", { target, serial }),
  /** Android: the system screen granting "All files access". */
  allowAllFiles: () => call<void>("allow_all_files"),
};

export async function pickFolder(title: string): Promise<string | null> {
  if (!inTauri) return "/Games/The King of Fighters XIII";
  const { open } = await import("@tauri-apps/plugin-dialog");
  const r = await open({ directory: true, multiple: false, title });
  return typeof r === "string" ? r : null;
}

export async function reveal(path: string) {
  if (!inTauri) return;
  // through the launcher: from the AppImage the system's opener needs a clean environment
  await call<void>("reveal_path", { path });
}

export async function listen<T>(event: string, handler: (payload: T) => void): Promise<() => void> {
  if (!inTauri) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<T>(event, (e) => handler(e.payload));
}

/** A web page in the system's browser. */
export async function openUrl(url: string) {
  if (!inTauri) return void window.open(url, "_blank");
  await call<void>("open_external", { url });
}
