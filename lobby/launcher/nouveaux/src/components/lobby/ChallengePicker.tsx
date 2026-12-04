import { Swords } from "lucide-react";
import { useTranslation } from "react-i18next";
import { gameTitle } from "@/components/lobby/gameTitle";
import { Button } from "@/components/ui";
import { useAppState } from "@/hooks";
import type { Player } from "@/lib/lobby/protocol";
import { useLobby } from "@/stores";

/** "Challenge": one button per game both players have ready; none → a disabled button. */
export function ChallengePicker({ player }: { player: Player }) {
  const { t } = useTranslation();
  const { data } = useAppState();
  const mine = useLobby((s) => s.games);
  const challenge = useLobby((s) => s.challenge);
  const common = player.games.filter((g) => mine.includes(g));
  if (player.status === "match") return <span className="text-xs text-amber">{t("lobby.inMatch")}</span>;
  if (!common.length)
    return (
      <Button size="sm" variant="outline" disabled title={t("lobby.noCommon")}>
        {t("lobby.noCommon")}
      </Button>
    );
  return (
    <div className="flex flex-wrap justify-end gap-1.5">
      {common.map((g) => (
        <Button key={g} size="sm" variant="outline" onClick={() => challenge(player.pseudo, g)} title={t("lobby.challengeOn", { game: gameTitle(data, g) })}>
          <Swords />
          {common.length === 1 ? t("lobby.challenge") : gameTitle(data, g)}
        </Button>
      ))}
    </div>
  );
}
