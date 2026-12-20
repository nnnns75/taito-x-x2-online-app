/** Games whose end of fight the netplay module reads from memory (x2-rkauto.h): nothing to declare. */
export const AUTO_RESULT_GAMES: readonly string[] = ["hsf2", "goketsuji"];

/** Reminder shown when a lobby match starts, for games where players declare the result (L3 / R3 held). */
export function declareHint(game: string, auto: readonly string[]): string | null {
  return auto.includes(game) || game.startsWith("neo-") || game.startsWith("hng-") ? null : "Fin de combat : maintenez L3 si vous avez gagné, R3 si vous avez perdu.";
}
