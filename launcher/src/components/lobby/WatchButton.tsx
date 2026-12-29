import { Eye } from "lucide-react";
import { useTranslation } from "react-i18next";
import { Button } from "@/components/ui";
import { useAppState } from "@/hooks";
import type { Player } from "@/lib/lobby/protocol";
import type { AppStateData } from "@/lib/types";
import { useLobby } from "@/stores";

export const canWatch = (data: AppStateData | undefined, id: string) => !!data?.games.some((g) => g.id === id && g.supported && g.found && g.library.state === "ready");

/** « Watch » the match or broadcast of `player`; nothing when they have none. */
export function WatchButton({ player: p }: { player: Player }) {
  const { t } = useTranslation();
  const { data } = useAppState();
  const watching = useLobby((s) => s.watching);
  const busy = useLobby((s) => !!s.match);
  const watch = useLobby((s) => s.watch);
  if (!p.watch) return null;
  return (
    <Button size="sm" variant="secondary" disabled={!canWatch(data, p.watch.game) || busy || !!watching || !!data?.running} onClick={() => void watch(p.pseudo)}>
      <Eye /> {watching === p.pseudo ? t("lobby.watching") : t("lobby.watch")}
    </Button>
  );
}
