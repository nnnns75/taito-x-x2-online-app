import { useTranslation } from "react-i18next";
import { Eye } from "lucide-react";
import { Section } from "@/components/common";
import { Avatar } from "@/components/lobby/Avatar";
import { gameTitle } from "@/components/lobby/gameTitle";
import { Button } from "@/components/ui";
import { useAppState } from "@/hooks";
import { RANK_NAMES } from "@/lib/lobby/ranks";
import { useLobby } from "@/stores";

/** The matches in progress (announced by their host, Player.watch) and the games broadcast by a player alone (WatchInfo.solo), each with « Watch »: the game
 *  starts as a spectator (X2NET_MODE=watch), catches up with the match, then follows it live. Hidden
 *  when there is none (or with a lobby server that does not announce them). */
export function LiveMatches() {
  const { t } = useTranslation();
  const { data } = useAppState();
  const me = useLobby((s) => s.me?.pseudo);
  const watching = useLobby((s) => s.watching);
  const busy = useLobby((s) => !!s.match);
  const watch = useLobby((s) => s.watch);
  const live = useLobby((s) => s.players).filter((p) => p.watch && p.pseudo !== me && p.watch.opponent !== me);
  if (live.length === 0) return null;
  const ready = (id: string) => !!data?.games.some((g) => g.id === id && g.supported && g.found && g.library.state === "ready");
  return (
    <Section title={t("lobby.liveTitle", { count: live.length })} description={t("lobby.liveHint")}>
      <ul className="pb-2">
        {live.map((p) => {
          const w = p.watch!;
          const can = ready(w.game);
          return (
            <li key={p.pseudo} className="flex flex-wrap items-center gap-3 border-t border-border/60 px-5 py-2.5 first:border-t-0">
              <Avatar pseudo={p.pseudo} hash={p.avatarHash} size={32} status="match" />
              <span className="min-w-0 flex-1">
                <span className="block truncate font-medium">
                  {w.solo ? (
                    <>
                      {p.pseudo} <span className="text-muted-foreground">{t("lobby.soloPlaying")}</span>
                    </>
                  ) : (
                    <>
                      {p.pseudo} <span className="text-muted-foreground">({RANK_NAMES[w.ranks[0]] ?? RANK_NAMES[0]})</span> {t("lobby.versus")} {w.opponent}{" "}
                      <span className="text-muted-foreground">({RANK_NAMES[w.ranks[1]] ?? RANK_NAMES[0]})</span>
                    </>
                  )}
                </span>
                <span className="block truncate text-xs text-muted-foreground">{gameTitle(data, w.game)}{can ? "" : ` · ${t("lobby.watchNoGame")}`}</span>
              </span>
              <Button size="sm" variant="secondary" disabled={!can || busy || !!watching || !!data?.running} onClick={() => void watch(p.pseudo)}>
                <Eye /> {watching === p.pseudo ? t("lobby.watching") : t("lobby.watch")}
              </Button>
            </li>
          );
        })}
      </ul>
    </Section>
  );
}
