import { useTranslation } from "react-i18next";
import { Section } from "@/components/common";
import { Avatar } from "@/components/lobby/Avatar";
import { ChallengePicker } from "@/components/lobby/ChallengePicker";
import { RankEmblem } from "@/components/lobby/RankEmblem";
import { useAppState } from "@/hooks";
import { cn } from "@/lib";
import { RANK_NAMES } from "@/lib/lobby/ranks";
import { gameTitle } from "@/components/lobby/gameTitle";
import { UserCheck, UserPlus } from "lucide-react";
import { Button } from "@/components/ui";
import { useFriends, useLobby } from "@/stores";

/** a ping in ms, coloured: good under 80 ms, fair under 150, poor above */
export function Ping({ ms }: { ms: number | null | undefined }) {
  if (ms == null) return null;
  return <span className={cn("tabular-nums", ms < 80 ? "text-lime" : ms < 150 ? "text-amber" : "text-destructive")}>{ms} ms</span>;
}

/** The players online (the server's list, without me): avatar, light, best rank, challenge. */
export function PlayersPanel() {
  const { t } = useTranslation();
  const me = useLobby((s) => s.me?.pseudo);
  const everyone = useLobby((s) => s.players);
  const players = everyone.filter((p) => p.pseudo !== me);
  const myMatch = useLobby((s) => s.match);
  // the game of a match in progress: the host announces it (watch), its opponent is named there
  const playing = (pseudo: string) =>
    everyone.find((o) => o.pseudo === pseudo)?.watch?.game ??
    everyone.find((o) => o.watch?.opponent === pseudo)?.watch?.game ??
    (myMatch && myMatch.opponent.pseudo === pseudo ? myMatch.game : undefined);
  const openProfile = useLobby((s) => s.openProfile);
  const myPing = useLobby((s) => s.ping);
  const { data } = useAppState();
  const friends = useFriends((s) => s.friends);
  const putFriend = useFriends((s) => s.put);
  return (
    <Section title={t("lobby.online", { count: players.length })} description={myPing != null ? <>{t("lobby.myPing")} <Ping ms={myPing} /></> : undefined}>
      {players.length === 0 ? (
        <p className="px-5 pb-4 pt-1 text-sm text-muted-foreground">{t("lobby.nobody")}</p>
      ) : (
        <ul className="pb-2">
          {players.map((p) => (
            <li key={p.pseudo} className="flex flex-wrap items-center gap-3 border-t border-border/60 px-5 py-2.5 first:border-t-0">
              <button type="button" className="flex min-w-0 flex-1 items-center gap-3 text-left" onClick={() => openProfile(p.pseudo)}>
                <Avatar pseudo={p.pseudo} hash={p.avatarHash} size={40} status={p.status} />
                <span className="min-w-0">
                  <span className="block truncate font-medium">{p.pseudo}</span>
                  <span className="text-xs">
                    <span className={p.status === "match" ? "text-amber" : "text-lime"}>
                      {p.status !== "match" ? t("lobby.available") : playing(p.pseudo) ? t("lobby.inMatchOn", { game: gameTitle(data, playing(p.pseudo)!) }) : t("lobby.inMatch")}
                    </span>
                    {p.ping != null && <span className="text-muted-foreground"> · <Ping ms={p.ping} /></span>}
                  </span>
                  {/* rank: the best one over the games played, Beginner before any match */}
                  <span className="block truncate text-xs text-muted-foreground">
                    {p.best ? t("lobby.bestRankOn", { rank: RANK_NAMES[p.best.rank], game: gameTitle(data, p.best.game) }) : RANK_NAMES[0]}
                  </span>
                </span>
                <RankEmblem rank={p.best?.rank ?? 0} width={96} className="ml-auto" />
              </button>
              {/* a friend for direct IP matches (the En ligne page's direct match, their IP entered there) */}
              {friends.some((f) => f.name === p.pseudo) ? (
                <span className="inline-flex size-8 items-center justify-center text-lime" title={t("direct.isFriend")}><UserCheck className="size-4" /></span>
              ) : (
                <Button variant="ghost" size="icon-sm" title={t("direct.addFriend")} aria-label={t("direct.addFriend")} onClick={() => putFriend(p.pseudo)}>
                  <UserPlus />
                </Button>
              )}
              <ChallengePicker player={p} />
            </li>
          ))}
        </ul>
      )}
    </Section>
  );
}
