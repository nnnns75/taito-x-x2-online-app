import test from "node:test";
import assert from "node:assert/strict";
import { matchEnv, watchEnv } from "../src/lib/lobby/matchEnv.ts";

const match = { type: "match", match: "m1", game: "hsf2", side: 1, peer: "100.64.0.2", delay: 3, me: { rank: 14, pts: 300 }, opponent: { pseudo: "Ryuji", rank: 7, pts: 120, avatarHash: null } } as const;

test("hôte : environnement complet avec avatars", () => {
  assert.deepEqual(matchEnv(match, "Nico", { mine: "/d/avatars/Nico.rgba", op: "/d/avatars/Ryuji.rgba" }), {
    X2NET_MODE: "host", X2NET_PEER: "127.0.0.1:7201", X2NET_PORT: "7200", X2NET_DELAY: "3", X2NET_NAME: "Nico",
    X2NET_MATCH: "m1", X2RANK_SERVER: "14:300", X2RP_ME_RANK: "14", X2RP_OP_NAME: "Ryuji", X2RP_OP_RANK: "7", X2NET_AVATAR: "/d/avatars/Nico.rgba", X2NET_OP_AVATAR: "/d/avatars/Ryuji.rgba",
  });
});

test("invité sans avatar ; ports de test", () => {
  const env = matchEnv({ ...match, side: 2 }, "Ryuji", {}, { peer: "127.0.0.1:7301", port: "7302" });
  assert.equal(env.X2NET_MODE, "join");
  assert.equal(env.X2NET_PEER, "127.0.0.1:7301");
  assert.equal(env.X2NET_PORT, "7302");
  assert.equal("X2NET_AVATAR" in env, false);
});

test("spectateur : par x2-tailnet, joueurs du replay ; rien sans match hébergé", () => {
  const host = { pseudo: "Nico", avatarHash: null, status: "match", games: ["hsf2"], best: null,
    watch: { match: "m1", game: "hsf2", opponent: "Ryuji", ip: "100.64.0.1", ranks: [14, 7] } } as const;
  assert.deepEqual(watchEnv({ ...host, watch: { ...host.watch, ranks: [14, 7] } }, "Ken"), {
    X2NET_MODE: "watch", X2NET_PEER: "127.0.0.1:7201", X2NET_WATCH_PORT: "7200", X2NET_NAME: "Ken",
    X2RP_P1_NAME: "Nico", X2RP_P1_RANK: "14", X2RP_P2_NAME: "Ryuji", X2RP_P2_RANK: "7",
  });
  assert.equal(watchEnv({ ...host, watch: undefined }, "Ken"), null);
});
