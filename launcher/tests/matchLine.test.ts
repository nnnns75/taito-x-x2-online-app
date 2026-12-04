import test from "node:test";
import assert from "node:assert/strict";
import { parseMatchLine } from "../src/lib/lobby/matchLine.ts";

test("ligne de résultat du jeu", () => {
  assert.deepEqual(parseMatchLine("[x2-match] m42 3 win"), { match: "m42", round: 3, won: true });
  assert.deepEqual(parseMatchLine("[x2-match] m42 0 loss"), { match: "m42", round: 0, won: false });
});

test("autres lignes ignorées", () => {
  assert.equal(parseMatchLine("[x2-rang] Nico : victoire"), null);
  assert.equal(parseMatchLine("[x2-match] m42 3"), null);
  assert.equal(parseMatchLine("[x2-match] m42 x win"), null);
  assert.equal(parseMatchLine("bla [x2-match] m42 1 win"), null);
});
