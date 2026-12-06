import type { MatchMsg, Player } from "@/lib/lobby/protocol";

/** The game's environment for a lobby match (x2-utf8fix.c sections 9 and 12). The game talks to
 *  x2-tailnet on 127.0.0.1:7201, which relays to the opponent; `test` overrides the ports (two
 *  instances on one computer, without x2-tailnet). */
export function matchEnv(m: MatchMsg, me: string, avatars: { mine?: string; op?: string }, test?: { peer: string; port: string }): Record<string, string> {
  const env: Record<string, string> = {
    X2NET_MODE: m.side === 1 ? "host" : "join",
    X2NET_PEER: test?.peer ?? "127.0.0.1:7201",
    X2NET_PORT: test?.port ?? "7200",
    X2NET_DELAY: String(m.delay),
    X2NET_NAME: me,
    X2NET_MATCH: m.match,
    X2RANK_SERVER: `${m.me.rank}:${m.me.pts}`,
    // for the replay's description (the launcher takes them out before starting the game)
    X2RP_ME_RANK: String(m.me.rank),
    X2RP_OP_NAME: m.opponent.pseudo,
    X2RP_OP_RANK: String(m.opponent.rank),
  };
  if (avatars.mine) env.X2NET_AVATAR = avatars.mine;
  if (avatars.op) env.X2NET_OP_AVATAR = avatars.op;
  return env;
}

/** The game's environment to watch `host`'s match (X2NET_MODE=watch, x2-utf8fix.c spectators): the
 *  game reaches the host through x2-tailnet like a player (127.0.0.1:7201, its peer set to the host's
 *  address) and listens on 7200 for the answers; `test` overrides the ports. Ranks and pseudos are
 *  for the replay's description. Null when the player is not hosting a match. */
export function watchEnv(host: Player, me: string, test?: { peer: string; port: string }): Record<string, string> | null {
  const w = host.watch;
  if (!w) return null;
  return {
    X2NET_MODE: "watch",
    X2NET_PEER: test?.peer ?? "127.0.0.1:7201",
    X2NET_WATCH_PORT: test?.port ?? "7200",
    X2NET_NAME: me,
    X2RP_P1_NAME: host.pseudo,
    X2RP_P1_RANK: String(w.ranks[0]),
    X2RP_P2_NAME: w.opponent,
    X2RP_P2_RANK: String(w.ranks[1]),
  };
}
