import type { AppStateData } from "@/lib/types";

/** A game's title from its id (catalog first, then the games found). */
export const gameTitle = (data: AppStateData | undefined, id: string) => data?.catalog.find((g) => g.id === id)?.title ?? data?.games.find((g) => g.id === id)?.title ?? id;
