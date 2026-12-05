import test from "node:test";
import assert from "node:assert/strict";
import { declareHint, AUTO_RESULT_GAMES } from "../src/lib/lobby/declareHint.ts";

test("jeu à déclarer : rappel L3 / R3", () => {
  assert.equal(declareHint("kof98umfe", ["hsf2"]), "Fin de combat : maintenez L3 si vous avez gagné, R3 si vous avez perdu.");
});

test("jeu lu automatiquement : pas de rappel", () => {
  assert.equal(declareHint("hsf2", ["hsf2"]), null);
});

test("liste par défaut : HSF2 est lu automatiquement", () => {
  assert.ok(AUTO_RESULT_GAMES.includes("hsf2"));
  assert.equal(declareHint("hsf2", AUTO_RESULT_GAMES), null);
});

test("Gouketsuji est lu automatiquement : pas de rappel", () => {
  assert.equal(declareHint("goketsuji", AUTO_RESULT_GAMES), null);
});
