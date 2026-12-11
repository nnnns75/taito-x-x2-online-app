/** Messages of the lobby server (lobby/server/hub.js on the NAS), JSON over WebSocket. */
export interface GameStat { game: string; rank: number; pts: number; wins: number; losses: number }
export interface RecentMatch { match: string; game: string; opponent: string; won: boolean; at: number }
export interface Profile {
  pseudo: string;
  avatarHash: string | null;
  stats: GameStat[];
  total: { wins: number; losses: number };
  best: { game: string; rank: number } | null;
  recent: RecentMatch[];
}
export interface Player { pseudo: string; avatarHash: string | null; status: "online" | "match"; games: string[]; best: { game: string; rank: number } | null;
  /** round trip to the lobby server in ms, measured by the server (null: not measured yet) */
  ping?: number | null;
  /** the host (player 1) of a match in progress: what a spectator needs (server with spectators) */
  watch?: WatchInfo }
/** `solo`: a game played alone and broadcast (Lobby.cast), `opponent` empty */
export interface WatchInfo { match: string; game: string; opponent: string; ip: string; ranks: [number, number]; solo?: boolean }
export interface RoundResult { rank: number; pts: number; wins: number; losses: number; delta: number; promoted: boolean; demoted: boolean }
export interface MatchMsg {
  type: "match";
  match: string;
  game: string;
  side: 1 | 2;
  peer: string;
  delay: number;
  me: { rank: number; pts: number };
  opponent: { pseudo: string; rank: number; pts: number; avatarHash: string | null };
}

export type ServerMsg =
  | { type: "error"; message: string }
  | { type: "welcome"; pseudo: string; token: string; profile: Profile }
  | { type: "players"; players: Player[] }
  | { type: "online"; pseudo: string; avatarHash: string | null }
  | { type: "offline"; pseudo: string }
  | { type: "avatar"; pseudo: string; data: string | null }
  | ({ type: "profile" } & Profile)
  | { type: "challenge"; from: string; game: string; expires: number }
  | { type: "challenge_gone"; from?: string; to?: string }
  | { type: "declined"; by: string }
  | MatchMsg
  | { type: "round"; match: string; round: number; state: "counted" | "disputed"; me?: RoundResult }
  | { type: "kicked"; reason: string }
  | { type: "ok"; what: string }
  | { type: "pong"; t: number };

export type ClientMsg =
  | { type: "register" | "login"; pseudo: string; password: string }
  | { type: "resume"; token: string }
  | { type: "logout" }
  | { type: "games"; ids: string[] }
  | { type: "tailnet"; ip: string }
  | { type: "set_avatar"; data: string }
  | { type: "set_password"; old: string; new: string }
  | { type: "avatar" | "profile"; pseudo: string }
  | { type: "challenge"; to: string; game: string }
  | { type: "accept" | "decline"; from: string }
  | { type: "result"; match: string; round: number; won: boolean }
  | { type: "match_end"; match: string }
  | { type: "cast_start"; game: string }
  | { type: "cast_end" }
  | { type: "ping"; t: number };
