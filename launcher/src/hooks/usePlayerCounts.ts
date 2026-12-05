import { useMemo } from "react";
import { useLobby } from "@/stores";

/** Players on the lobby server per game: those online who have it (me included), and how many of
 *  them are in a match; `others`: without me. Empty while not connected. */
export function usePlayerCounts(): Map<string, { online: number; match: number; others: number }> {
  const players = useLobby((s) => s.players);
  const me = useLobby((s) => s.me?.pseudo);
  return useMemo(() => {
    const counts = new Map<string, { online: number; match: number; others: number }>();
    for (const p of players)
      for (const g of p.games ?? []) {
        const c = counts.get(g) ?? { online: 0, match: 0, others: 0 };
        c.online++;
        if (p.pseudo !== me) c.others++;
        if (p.status === "match") c.match++;
        counts.set(g, c);
      }
    return counts;
  }, [players, me]);
}
