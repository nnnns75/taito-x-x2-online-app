import assert from "node:assert/strict";
import { test } from "node:test";
import { roomEnv, roomPeer } from "../src/lib/lobby/roomEnv.ts";

const go = { type: "room_go" as const, room: "r1", game: "outrun2sdx", match: 123456, slot: 0, players: 4, mode: "race", delay: 6, names: ["a", "b", "c", "d"], peers: ["100.64.0.2", "100.64.0.3", "100.64.0.4"] };

test("l'hôte écoute sur 7200, sans adresse ni pair unique", () => {
  assert.deepEqual(roomEnv(go), { OR2_NET_SLOT: "0", OR2_NET_PLAYERS: "4", OR2_NET_HOST: "", OR2_NET_PORT: "7200", OR2_NET_MATCH: "123456", OR2_NET_DELAY: "6" });
  assert.equal(roomPeer(go), "");
});

test("un invité passe par x2-tailnet (7201), écoute sur 7200, et son pair est l'hôte", () => {
  const guest = { ...go, slot: 2, peers: ["100.64.0.1"] };
  assert.deepEqual(roomEnv(guest), { OR2_NET_SLOT: "2", OR2_NET_PLAYERS: "4", OR2_NET_HOST: "127.0.0.1", OR2_NET_PORT: "7201", OR2_NET_BIND: "7200", OR2_NET_MATCH: "123456", OR2_NET_DELAY: "6" });
  assert.equal(roomPeer(guest), "100.64.0.1");
});
