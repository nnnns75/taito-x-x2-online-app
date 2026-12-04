import { useTranslation } from "react-i18next";
import { Section } from "@/components/common";
import { Avatar } from "@/components/lobby/Avatar";
import { ChallengePicker } from "@/components/lobby/ChallengePicker";
import { RankEmblem } from "@/components/lobby/RankEmblem";
import { useLobby } from "@/stores";

/** The players online (the server's list, without me): avatar, light, best rank, challenge. */
export function PlayersPanel() {
  const { t } = useTranslation();
  const me = useLobby((s) => s.me?.pseudo);
  const players = useLobby((s) => s.players).filter((p) => p.pseudo !== me);
  const openProfile = useLobby((s) => s.openProfile);
  return (
    <Section title={t("lobby.online", { count: players.length })}>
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
                  <span className={p.status === "match" ? "text-xs text-amber" : "text-xs text-lime"}>{p.status === "match" ? t("lobby.inMatch") : t("lobby.available")}</span>
                </span>
                {p.best && <RankEmblem rank={p.best.rank} width={96} className="ml-auto" />}
              </button>
              <ChallengePicker player={p} />
            </li>
          ))}
        </ul>
      )}
    </Section>
  );
}
