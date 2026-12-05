import type { GameEntry } from "@/lib/types";

/** Shoot'em ups; every other recognised game is a versus fighting game. */
const SHMUPS = new Set(["ikaruga", "akaikatana", "raiden3", "raiden4", "senjinaleste"]);

export type Genre = "fighting" | "shmup" | "other";
/** a library section: a genre, the favourites or the games popular on the lobby */
export type SectionKey = Genre | "favorites" | "popular";

/** The library's sections (the Library page and the sidebar), empty ones left out, games kept in order.
 *  "other": games the launcher doesn't recognise yet. */
export function genreSections(games: GameEntry[]): { key: Genre; games: GameEntry[] }[] {
  const sections: { key: Genre; games: GameEntry[] }[] = [
    { key: "fighting", games: games.filter((g) => g.info && !SHMUPS.has(g.id)) },
    { key: "shmup", games: games.filter((g) => SHMUPS.has(g.id)) },
    { key: "other", games: games.filter((g) => !g.info && !SHMUPS.has(g.id)) },
  ];
  return sections.filter((s) => s.games.length > 0);
}
