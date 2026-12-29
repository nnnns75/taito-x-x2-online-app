import type { RoomGoMsg } from "./protocol.ts";

/** OutRun 2 room match (or2net.c). Guests reach the host through x2-tailnet (127.0.0.1:7201, which
 *  answers to 127.0.0.1:7200); the host listens on 7200 and has one local lane per guest. */
export function roomEnv(m: RoomGoMsg): Record<string, string> {
  const guest = m.slot > 0;
  return {
    OR2_NET_SLOT: String(m.slot),
    OR2_NET_PLAYERS: String(m.players),
    OR2_NET_HOST: guest ? "127.0.0.1" : "",
    OR2_NET_PORT: guest ? "7201" : "7200",
    ...(guest ? { OR2_NET_BIND: "7200" } : {}),
    OR2_NET_MATCH: String(m.match),
    OR2_NET_DELAY: String(m.delay),
  };
}

/** x2-tailnet's single peer for this room match: the host for a guest, nobody for the host. */
export const roomPeer = (m: RoomGoMsg): string => (m.slot > 0 ? (m.peers[0] ?? "") : "");
