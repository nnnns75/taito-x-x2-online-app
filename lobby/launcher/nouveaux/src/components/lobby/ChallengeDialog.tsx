import { useEffect, useState } from "react";
import { useTranslation } from "react-i18next";
import { Avatar } from "@/components/lobby/Avatar";
import { gameTitle } from "@/components/lobby/gameTitle";
import { RankEmblem } from "@/components/lobby/RankEmblem";
import { Button, Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui";
import { useAppState } from "@/hooks";
import { useLobby } from "@/stores";

/** A challenge received: stays until answered or expired (60 s countdown). */
export function ChallengeDialog() {
  const { t } = useTranslation();
  const { data } = useAppState();
  const c = useLobby((s) => s.challenges[0]);
  const player = useLobby((s) => s.players.find((p) => p.pseudo === c?.from));
  const answer = useLobby((s) => s.answer);
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    if (!c) return;
    const id = setInterval(() => setNow(Date.now()), 250);
    return () => clearInterval(id);
  }, [c]);
  const left = c ? Math.max(0, Math.ceil((c.until - now) / 1000)) : 0;
  useEffect(() => {
    if (c && left === 0) useLobby.setState((s) => ({ challenges: s.challenges.filter((x) => x !== c) }));
  }, [c, left]);
  if (!c) return null;
  return (
    <Dialog open onOpenChange={(open) => !open && answer(c.from, false)}>
      <DialogContent showCloseButton={false}>
        <DialogHeader>
          <DialogTitle>{t("lobby.challenged")}</DialogTitle>
          <DialogDescription>{t("lobby.challengeText", { pseudo: c.from, game: gameTitle(data, c.game) })}</DialogDescription>
        </DialogHeader>
        <div className="flex items-center gap-4">
          <Avatar pseudo={c.from} hash={player?.avatarHash} size={64} status="online" />
          <div className="min-w-0 flex-1">
            <div className="font-display text-xl font-bold">{c.from}</div>
            <div className="text-sm text-muted-foreground">{gameTitle(data, c.game)}</div>
          </div>
          {player?.best && <RankEmblem rank={player.best.rank} width={100} />}
        </div>
        <div className="h-1 overflow-hidden rounded-full bg-muted">
          <div className="h-full bg-amber transition-[width] duration-200" style={{ width: `${(100 * left) / 60}%` }} />
        </div>
        <DialogFooter>
          <span className="mr-auto self-center text-xs tabular-nums text-muted-foreground">{t("lobby.secondsLeft", { count: left })}</span>
          <Button variant="outline" onClick={() => answer(c.from, false)}>{t("lobby.decline")}</Button>
          <Button onClick={() => answer(c.from, true)}>{t("lobby.accept")}</Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  );
}
