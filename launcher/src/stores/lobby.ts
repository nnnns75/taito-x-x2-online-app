import { create } from "zustand";
import { api, inTauri } from "@/lib/api";
import { toAvatarDataUrl, toRgba64 } from "@/lib/lobby/avatar";
import { matchEnv, watchEnv } from "@/lib/lobby/matchEnv";
import { queryClient } from "@/lib/queryClient";
import type { AppStateData } from "@/lib/types";
import { AUTO_RESULT_GAMES, declareHint } from "@/lib/lobby/declareHint";
import { parseMatchLine } from "@/lib/lobby/matchLine";
import type { ClientMsg, MatchMsg, Player, Profile, RoomClientMsg, RoomGoMsg, RoomView, RoundResult, ServerMsg } from "@/lib/lobby/protocol";
import { roomEnv, roomPeer } from "@/lib/lobby/roomEnv";

/** The online lobby (the server on the NAS, reached through x2-tailnet on 127.0.0.1:8765).
 *  localStorage "x2lobby-url": another server (tests); "x2lobby-test": "peer,port" for a match
 *  between two instances on one computer. */
const TOKEN = "x2lobby-token";
const RETRY_MS = 5000;
const TOAST_MS = 5000;
/** a ping to the server this often; once it has answered one, silence for DEAD_MS = connection lost */
const PING_MS = 10000;
const DEAD_MS = 30000;

export type Conn = "offline" | "connecting" | "online";
export interface Toast { id: number; kind: "online" | "declined" | "round" | "info"; pseudo?: string; avatarHash?: string | null; text?: string; round?: RoundResult }
export interface Challenge { from: string; game: string; until: number }

interface Lobby {
  conn: Conn;
  /** why the lobby can't be reached, or why we were disconnected */
  reason: string;
  /** the last error the server sent (login refused, invalid image…) */
  error: string;
  me: Profile | null;
  /** the login form stays on screen while the sign-in sweep plays (LoginForm) */
  veil: boolean;
  /** my round trip to the lobby server, in ms */
  ping: number | null;
  players: Player[];
  toasts: Toast[];
  challenges: Challenge[];
  match: MatchMsg | null;
  /** the game rooms open on the lobby, the one this player is in, and what went wrong there */
  rooms: RoomView[];
  room: string | null;
  roomError: string;
  roomSend: (m: RoomClientMsg) => void;
  /** the host whose match this computer is watching (spectator), until the game closes */
  watching: string | null;
  /** broadcast the games played alone: others can watch them from the lobby (localStorage "x2lobby-cast") */
  cast: boolean;
  /** the game this computer is broadcasting, until it closes */
  casting: string | null;
  /** avatars by hash (data: URLs) */
  avatars: Record<string, string>;
  /** profiles opened, by pseudo */
  profiles: Record<string, Profile>;
  viewing: string | null;
  /** the games ready on this computer (sent to the server: challenges only on games both have) */
  games: string[];
  start: () => void;
  setGames: (ids: string[]) => void;
  login: (pseudo: string, password: string) => void;
  register: (pseudo: string, password: string) => void;
  logout: () => void;
  reconnect: () => void;
  challenge: (to: string, game: string) => void;
  answer: (from: string, accept: boolean) => void;
  /** watch the match `host` is hosting (Player.watch) */
  watch: (host: string) => Promise<void>;
  setCast: (on: boolean) => void;
  /** starts a game for this player alone: broadcast (X2NET_MODE=solo) when `cast` is on and the lobby reachable */
  play: (game: { id: string; script?: string | null }) => Promise<void>;
  setAvatar: (file: Blob) => Promise<void>;
  setPassword: (old: string, neu: string) => void;
  openProfile: (pseudo: string | null) => void;
  avatarOf: (hash: string | null | undefined, pseudo: string) => string | null;
  dismiss: (id: number) => void;
  onGameLine: (line: string) => void;
  onGameState: (running: string | null) => void;
}

let ws: WebSocket | null = null;
let retry: ReturnType<typeof setTimeout> | null = null;
let stopped = false; // kicked or logged out: no automatic reconnection
let started = false;
let toastSeq = 0;
let tailnetIp = "";
/** a room match is running; its last network message (why it ended) */
let roomPlaying = false;
let netLine = "";
let heartbeat: ReturnType<typeof setInterval> | null = null;
let lastHeard = 0;
let pongs = false; // the server answers pings (an older server does not)
const wantedAvatars = new Map<string, string>(); // hash -> pseudo asked

const send = (m: ClientMsg) => {
  if (ws && ws.readyState === WebSocket.OPEN) ws.send(JSON.stringify(m));
};

export const useLobby = create<Lobby>((set, get) => {
  const toast = (t: Omit<Toast, "id">) => {
    const id = ++toastSeq;
    set((s) => ({ toasts: [...s.toasts, { ...t, id }].slice(-3) }));
    setTimeout(() => get().dismiss(id), TOAST_MS);
  };
  const needAvatar = (pseudo: string, hash: string | null | undefined) => {
    if (!hash || get().avatars[hash] || wantedAvatars.has(hash)) return;
    wantedAvatars.set(hash, pseudo);
    send({ type: "avatar", pseudo });
  };

  async function launchMatch(m: MatchMsg) {
    const me = get().me;
    if (!me) return;
    const paths: { mine?: string; op?: string } = {};
    try {
      for (const [key, pseudo, hash] of [["mine", me.pseudo, me.avatarHash], ["op", m.opponent.pseudo, m.opponent.avatarHash]] as const) {
        const data = hash ? get().avatars[hash] : null;
        if (data) paths[key] = await api.writeAvatar(pseudo, await toRgba64(data));
      }
    } catch {
      /* the banner simply has no avatar */
    }
    const test = localStorage.getItem("x2lobby-test")?.split(",");
    try {
      if (!test) await api.tailnetPeer(m.peer);
      const env = matchEnv(m, me.pseudo, paths, test ? { peer: test[0], port: test[1] } : undefined);
      const title = queryClient.getQueryData<AppStateData>(["state"])?.games.find((g) => g.id === m.game)?.title;
      if (title) env.X2RP_TITLE = title;
      await api.launchMatch(m.game, env);
      const hint = declareHint(m.game, AUTO_RESULT_GAMES);
      if (hint) toast({ kind: "info", text: hint });
    } catch (e) {
      toast({ kind: "info", text: String(e) });
      send({ type: "match_end", match: m.match });
      set({ match: null });
    }
  }

  async function launchRoom(m: RoomGoMsg) {
    netLine = "";
    try {
      await api.tailnetPeer(roomPeer(m));
      await api.launchMatch(m.game, roomEnv(m));
      roomPlaying = true;
    } catch (e) {
      set({ roomError: String(e) });
      send({ type: "room_end" });
    }
  }

  function onMessage(m: ServerMsg) {
    lastHeard = Date.now();
    switch (m.type) {
      case "pong":
        pongs = true;
        if (m.t) set({ ping: Math.max(1, Math.round(performance.now() - m.t)) });
        return;
      case "welcome":
        localStorage.setItem(TOKEN, m.token);
        set({ conn: "online", reason: "", error: "", me: m.profile });
        needAvatar(m.pseudo, m.profile.avatarHash);
        send({ type: "games", ids: get().games });
        if (tailnetIp) send({ type: "tailnet", ip: tailnetIp });
        if (get().casting) send({ type: "cast_start", game: get().casting! });
        return;
      case "error":
        if (get().me) set({ roomError: m.message });
        if (!get().me && /Session/.test(m.message)) localStorage.removeItem(TOKEN);
        set({ error: m.message });
        return;
      case "players":
        set({ players: m.players });
        m.players.forEach((p) => needAvatar(p.pseudo, p.avatarHash));
        return;
      case "online":
        needAvatar(m.pseudo, m.avatarHash);
        toast({ kind: "online", pseudo: m.pseudo, avatarHash: m.avatarHash });
        return;
      case "offline":
        set((s) => ({ challenges: s.challenges.filter((c) => c.from !== m.pseudo) }));
        return;
      case "avatar":
        if (m.data) {
          const data = m.data;
          for (const [hash, pseudo] of wantedAvatars)
            if (pseudo === m.pseudo) {
              wantedAvatars.delete(hash);
              set((s) => ({ avatars: { ...s.avatars, [hash]: data } }));
            }
        }
        return;
      case "profile": {
        const { type: _t, ...p } = m;
        set((s) => ({ profiles: { ...s.profiles, [p.pseudo]: p }, me: s.me?.pseudo === p.pseudo ? p : s.me }));
        needAvatar(p.pseudo, p.avatarHash);
        return;
      }
      case "challenge":
        set((s) => ({ challenges: [...s.challenges.filter((c) => c.from !== m.from), { from: m.from, game: m.game, until: Date.now() + m.expires }] }));
        return;
      case "challenge_gone":
        if (m.from) set((s) => ({ challenges: s.challenges.filter((c) => c.from !== m.from) }));
        if (m.to) toast({ kind: "info", pseudo: m.to, text: "challengeExpired" });
        return;
      case "declined":
        toast({ kind: "declined", pseudo: m.by });
        return;
      case "match":
        set((s) => ({ match: m, challenges: s.challenges.filter((c) => c.from !== m.opponent.pseudo) }));
        void launchMatch(m);
        return;
      case "round":
        if (m.state === "counted" && m.me) {
          toast({ kind: "round", round: m.me });
          const me = get().me;
          if (me) send({ type: "profile", pseudo: me.pseudo });
        } else toast({ kind: "info", text: "roundDisputed" });
        return;
      case "rooms":
        set({ rooms: m.rooms });
        return;
      case "room_joined":
        set({ room: m.room, roomError: "" });
        return;
      case "room_closed":
        set({ room: null, roomError: m.reason });
        return;
      case "room_go":
        set({ roomError: "" });
        void launchRoom(m);
        return;
      case "kicked":
        stopped = true;
        set({ conn: "offline", reason: m.reason, me: null, players: [], match: null });
        return;
      case "ok":
        if (m.what === "password") toast({ kind: "info", text: "passwordChanged" });
        return;
    }
  }

  function connect(url: string) {
    if (ws || stopped) return;
    set({ conn: "connecting" });
    const sock = new WebSocket(url);
    ws = sock;
    sock.onopen = () => {
      lastHeard = Date.now();
      pongs = false;
      if (heartbeat) clearInterval(heartbeat);
      heartbeat = setInterval(() => {
        if (ws !== sock) return;
        if (pongs && Date.now() - lastHeard > DEAD_MS) {
          // the server is gone: a close handshake would wait on the dead link, so drop it now
          sock.close();
          sock.onclose?.(new CloseEvent("close"));
          return;
        }
        send({ type: "ping", t: performance.now() });
      }, PING_MS);
      send({ type: "ping", t: performance.now() });
      const token = localStorage.getItem(TOKEN);
      if (token) send({ type: "resume", token });
      else set({ conn: "online" }); // reachable, waiting for a login
    };
    sock.onmessage = (e) => {
      try {
        onMessage(JSON.parse(e.data as string) as ServerMsg);
      } catch {
        /* ignore */
      }
    };
    sock.onclose = () => {
      if (ws !== sock) return;
      ws = null;
      if (heartbeat) clearInterval(heartbeat);
      heartbeat = null;
      const was = get().match;
      set((s) => ({ conn: "offline", me: null, ping: null, players: [], challenges: [], reason: stopped ? s.reason : "lobbyUnreachable", match: was }));
      schedule();
    };
  }

  async function tick() {
    retry = null;
    if (ws || stopped) return;
    // the browser preview (npm run dev): ?lobby=ws://…&token=… for a server of tests
    const q = inTauri ? null : new URLSearchParams(location.search);
    if (q?.get("token") && !localStorage.getItem(TOKEN)) localStorage.setItem(TOKEN, q.get("token")!);
    const override = localStorage.getItem("x2lobby-url") ?? q?.get("lobby") ?? null;
    if (override) {
      // a test server: the address on the network still goes to the server (challenges need it)
      tailnetIp = await api.tailnetStatus().then((st) => st.ip ?? "", () => "");
      return connect(override);
    }
    try {
      const st = await api.tailnetStatus();
      if (st.state === "running") {
        tailnetIp = st.ip ?? "";
        return connect("ws://127.0.0.1:8765");
      }
      set({ conn: "offline", reason: st.state === "missing" ? "tailnetMissing" : st.state === "error" ? st.error ?? "tailnetError" : "tailnetStarting" });
    } catch (e) {
      set({ conn: "offline", reason: String(e) });
    }
    schedule();
  }
  function schedule() {
    if (!retry && !stopped) retry = setTimeout(() => void tick(), RETRY_MS);
  }

  return {
    conn: "offline",
    reason: "tailnetStarting",
    error: "",
    me: null,
    veil: false,
    ping: null,
    players: [],
    toasts: [],
    challenges: [],
    match: null,
    rooms: [],
    room: null,
    roomError: "",
    roomSend: (m) => {
      if (m.type === "room_leave") set({ room: null });
      set({ roomError: "" });
      send(m);
    },
    watching: null,
    cast: localStorage.getItem("x2lobby-cast") === "1",
    casting: null,
    avatars: {},
    profiles: {},
    viewing: null,
    games: [],
    start: () => {
      if (started) return;
      started = true;
      void tick();
    },
    setGames: (ids) => {
      if (ids.join() === get().games.join()) return;
      set({ games: ids });
      if (get().me) send({ type: "games", ids });
    },
    login: (pseudo, password) => {
      set({ error: "" });
      send({ type: "login", pseudo, password });
    },
    register: (pseudo, password) => {
      set({ error: "" });
      send({ type: "register", pseudo, password });
    },
    logout: () => {
      send({ type: "logout" });
      localStorage.removeItem(TOKEN);
      set({ me: null, players: [], challenges: [], viewing: null });
    },
    reconnect: () => {
      stopped = false;
      set({ reason: "" });
      void tick();
    },
    challenge: (to, game) => send({ type: "challenge", to, game }),
    watch: async (pseudo) => {
      const me = get().me;
      const host = get().players.find((p) => p.pseudo === pseudo);
      if (!me || !host?.watch || get().match || get().watching) return;
      const test = localStorage.getItem("x2lobby-test")?.split(",");
      const env = watchEnv(host, me.pseudo, test ? { peer: test[0], port: test[1] } : undefined);
      if (!env) return;
      const title = queryClient.getQueryData<AppStateData>(["state"])?.games.find((g) => g.id === host.watch?.game)?.title;
      if (title) env.X2RP_TITLE = title;
      set({ watching: pseudo });
      try {
        if (!test) await api.tailnetPeer(host.watch.ip);
        await api.launchMatch(host.watch.game, env);
      } catch (e) {
        toast({ kind: "info", text: String(e) });
        set({ watching: null });
        if (inTauri && !test) void api.tailnetPeer("").catch(() => {});
      }
    },
    setCast: (on) => {
      localStorage.setItem("x2lobby-cast", on ? "1" : "0");
      set({ cast: on });
    },
    play: async (game) => {
      const s = get();
      // the spectators reach the game through x2-tailnet (its UDP port 7200), like in a match
      if (s.cast && s.me && s.conn === "online" && tailnetIp && !game.script && !s.match && !s.watching && inTauri) {
        const started = await api.launchMatch(game.id, { X2NET_MODE: "solo", X2NET_PORT: "7200", X2NET_NAME: s.me.pseudo }).then(
          () => true,
          () => false, // no online play here (Android): the game starts the usual way
        );
        if (started) {
          set({ casting: game.id });
          send({ type: "cast_start", game: game.id });
          return;
        }
      }
      await api.launch(game.id);
    },
    answer: (from, accept) => {
      send({ type: accept ? "accept" : "decline", from });
      set((s) => ({ challenges: s.challenges.filter((c) => c.from !== from) }));
    },
    setAvatar: async (file) => {
      try {
        const data = await toAvatarDataUrl(file);
        set({ error: "" });
        send({ type: "set_avatar", data });
      } catch (e) {
        set({ error: e instanceof Error ? e.message : String(e) });
      }
    },
    setPassword: (old, neu) => send({ type: "set_password", old, new: neu }),
    openProfile: (pseudo) => {
      set({ viewing: pseudo });
      if (pseudo) send({ type: "profile", pseudo });
    },
    avatarOf: (hash, pseudo) => {
      if (!hash) return null;
      const a = get().avatars[hash];
      if (!a) needAvatar(pseudo, hash);
      return a ?? null;
    },
    dismiss: (id) => set((s) => ({ toasts: s.toasts.filter((t) => t.id !== id) })),
    onGameLine: (line) => {
      if (roomPlaying && line.startsWith("[net] ")) netLine = line.slice(6);
      const r = parseMatchLine(line);
      const m = get().match;
      if (r && m && r.match === m.match) send({ type: "result", match: r.match, round: r.round, won: r.won });
    },
    onGameState: (running) => {
      if (!running && roomPlaying) {
        roomPlaying = false;
        if (netLine.includes("(joueur") || netLine.includes("liaison") || netLine.includes("versions")) set({ roomError: netLine });
        send({ type: "room_end" });
        void api.tailnetPeer("").catch(() => {});
      }
      if (!running && get().casting) {
        set({ casting: null });
        send({ type: "cast_end" });
      }
      if (!running && get().watching) {
        set({ watching: null });
        if (inTauri && !localStorage.getItem("x2lobby-test")) void api.tailnetPeer("").catch(() => {});
      }
      const m = get().match;
      if (running || !m) return;
      send({ type: "match_end", match: m.match });
      set({ match: null });
      if (inTauri && !localStorage.getItem("x2lobby-test")) void api.tailnetPeer("").catch(() => {});
    },
  };
});
