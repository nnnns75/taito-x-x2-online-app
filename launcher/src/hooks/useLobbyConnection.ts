import { useEffect } from "react";
import { useAppState } from "@/hooks/useAppState";
import { useLobby } from "@/stores";

/** Starts the lobby connection once, and keeps the server told which games are ready here. */
export function useLobbyConnection() {
  const { data } = useAppState();
  useEffect(() => useLobby.getState().start(), []);
  const ready = (data?.games ?? []).filter((g) => g.supported && (!g.info?.script || g.id.startsWith("neo-") || g.id.startsWith("hng-")) && g.library.state === "ready").map((g) => g.id).sort().join(",");
  useEffect(() => useLobby.getState().setGames(ready ? ready.split(",") : []), [ready]);
}
