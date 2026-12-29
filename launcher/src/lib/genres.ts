import type { GameEntry } from "@/lib/types";

/** Shoot'em ups; every other recognised game is a versus fighting game. */
const SHMUPS = new Set(["ikaruga", "akaikatana", "raiden3", "raiden4", "senjinaleste"]);

/** recognised games that are neither: listed under "other" */
const OTHERS = new Set(["rastansaga", "outrun2sdx"]);

/** arcade games of the KONAMI folder, run by TeknoParrot: their own section */
const KONAMI = new Set(["gticlub3", "silenthill", "otomedius", "mga", "bg4tuned"]);

/** Neo-Geo MVS games (native neogecomp ports): their own section, apart from Taito Type X */
const NEOGEO = (g: GameEntry) => g.id.startsWith("neo-");

/** Hyper Neo-Geo 64 recompilations (Windows programs run by Wine): their own section */
const HNG64 = (g: GameEntry) => g.id.startsWith("hng-");

export type Genre = "neogeo" | "hng64" | "konami" | "fighting" | "shmup" | "other";
/** a library section: a genre, the favourites or the games popular on the lobby */
export type SectionKey = Genre | "favorites" | "popular";

/** The name a game is sorted by: its title without a leading "The" (KOF at K). */
const sortName = (g: GameEntry) => g.title.replace(/^the\s+/i, "");
/** Games in alphabetical order (numbers in titles compared as numbers, accents and case ignored). */
export function byTitle(games: GameEntry[]): GameEntry[] {
  return [...games].sort((a, b) => sortName(a).localeCompare(sortName(b), undefined, { numeric: true, sensitivity: "base" }));
}

/** The library's sections (the Library page and the sidebar), empty ones left out, games in alphabetical order.
 *  "other": games the launcher doesn't recognise yet. */
export function genreSections(games: GameEntry[]): { key: Genre; games: GameEntry[] }[] {
  const sections: { key: Genre; games: GameEntry[] }[] = [
    { key: "fighting", games: games.filter((g) => g.info && !NEOGEO(g) && !HNG64(g) && !KONAMI.has(g.id) && !SHMUPS.has(g.id) && !OTHERS.has(g.id)) },
    { key: "shmup", games: games.filter((g) => SHMUPS.has(g.id)) },
    { key: "neogeo", games: games.filter(NEOGEO) },
    { key: "hng64", games: games.filter(HNG64) },
    { key: "konami", games: games.filter((g) => KONAMI.has(g.id)) },
    { key: "other", games: games.filter((g) => !NEOGEO(g) && !HNG64(g) && (!g.info || OTHERS.has(g.id)) && !SHMUPS.has(g.id)) },
  ];
  return sections.filter((s) => s.games.length > 0).map((s) => ({ ...s, games: byTitle(s.games) }));
}
