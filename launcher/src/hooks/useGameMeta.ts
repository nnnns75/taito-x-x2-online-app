import { useQuery } from "@tanstack/react-query";
import { api } from "@/lib";

/** A game's sheet and logo (looked up online once, then kept), or null. */
export function useGameMeta(id: string) {
  return useQuery({ queryKey: ["meta", id], queryFn: () => api.gameMeta(id), staleTime: Infinity, gcTime: Infinity, retry: false });
}
