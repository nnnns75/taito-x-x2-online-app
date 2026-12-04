import type { MatchMsg } from "@/lib/lobby/protocol";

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
  };
  if (avatars.mine) env.X2NET_AVATAR = avatars.mine;
  if (avatars.op) env.X2NET_OP_AVATAR = avatars.op;
  return env;
}
