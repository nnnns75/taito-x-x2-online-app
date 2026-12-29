import { useTranslation } from "react-i18next";
import { Section } from "@/components/common";
import { Button } from "@/components/ui";
import { useLobby } from "@/stores";

const GAME = "outrun2sdx";
const DELAYS = [3, 4, 5, 6, 7, 8, 9, 10, 12];

/** OutRun 2 races of 2 to 4 players, each on their own computer: rooms of the lobby. */
export function OutRunRooms() {
  const { t } = useTranslation();
  const { games, rooms, room, roomError, roomSend, me } = useLobby();
  if (!me || !games.includes(GAME)) return null;
  const mine = rooms.find((r) => r.id === room);
  const host = mine?.host === me.pseudo;
  const ready = mine?.members.find((m) => m.pseudo === me.pseudo)?.ready;
  const canStart = !!mine && mine.members.length >= 2 && mine.members.every((m) => m.ready) && !mine.playing;
  return (
    <Section title={t("outrun.title")} description={t("outrun.text")}>
      <div className="flex flex-col gap-3 px-5 pb-4">
        {roomError && <p className="text-sm text-destructive">{roomError}</p>}
        {mine ? (
          <>
            <ul className="text-sm">
              {mine.members.map((m) => (
                <li key={m.pseudo} className="flex justify-between gap-3 py-0.5">
                  <span>{m.slot + 1}. {m.pseudo}{m.pseudo === mine.host ? ` (${t("outrun.host")})` : ""}{m.ping != null ? ` · ${m.ping} ms` : ""}</span>
                  <span className={m.ready ? "text-lime" : "text-muted-foreground"}>{m.ready ? t("outrun.ready") : t("outrun.waiting")}</span>
                </li>
              ))}
            </ul>
            {host && (
              <label className="flex items-center gap-2 text-sm">
                {t("outrun.delay")}
                <select className="x2-select" value={mine.delay} onChange={(e) => roomSend({ type: "room_set", delay: Number(e.target.value) })}>
                  {DELAYS.map((d) => <option key={d} value={d}>{d}</option>)}
                </select>
                <span className="text-muted-foreground">{t("outrun.delayHint")}</span>
              </label>
            )}
            <div className="flex gap-2">
              {host ? (
                <Button disabled={!canStart} onClick={() => roomSend({ type: "room_start" })}>{t("outrun.start")}</Button>
              ) : (
                <Button disabled={mine.playing} onClick={() => roomSend({ type: "room_ready", ready: !ready })}>{ready ? t("outrun.notReady") : t("outrun.imReady")}</Button>
              )}
              <Button variant="outline" onClick={() => roomSend({ type: "room_leave" })}>{t("outrun.leave")}</Button>
            </div>
          </>
        ) : (
          <>
            {rooms.filter((r) => r.game === GAME).map((r) => (
              <div key={r.id} className="flex items-center justify-between gap-3 text-sm">
                <span>{r.host} · {r.members.length}/4{r.playing ? ` · ${t("outrun.racing")}` : ""}</span>
                <Button size="sm" disabled={r.playing || r.members.length >= 4} onClick={() => roomSend({ type: "room_join", room: r.id })}>{t("outrun.join")}</Button>
              </div>
            ))}
            {!rooms.some((r) => r.game === GAME) && <p className="text-sm text-muted-foreground">{t("outrun.noRooms")}</p>}
            <div>
              <Button onClick={() => roomSend({ type: "room_create", game: GAME })}>{t("outrun.create")}</Button>
            </div>
          </>
        )}
      </div>
    </Section>
  );
}
