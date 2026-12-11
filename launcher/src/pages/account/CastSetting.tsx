import { useTranslation } from "react-i18next";
import { Section, SwitchRow } from "@/components/common";
import { useLobby } from "@/stores";

/** « Broadcast my games »: a game started alone while logged in can be watched from the lobby
 *  (X2NET_MODE=solo, Lobby.play). Off by default. */
export function CastSetting() {
  const { t } = useTranslation();
  const cast = useLobby((s) => s.cast);
  const setCast = useLobby((s) => s.setCast);
  return (
    <Section title={t("lobby.castTitle")}>
      <SwitchRow title={t("lobby.castLabel")} description={t("lobby.castText")} checked={cast} onChange={setCast} />
    </Section>
  );
}
