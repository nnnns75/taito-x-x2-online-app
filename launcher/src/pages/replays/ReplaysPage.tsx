import { useQuery, useQueryClient } from "@tanstack/react-query";
import { Clapperboard, FolderOpen, Play, Trash2 } from "lucide-react";
import { useTranslation } from "react-i18next";
import { Empty, PageHeader } from "@/components/common";
import { RankEmblem } from "@/components/lobby/RankEmblem";
import { Button } from "@/components/ui";
import { useAction, useAppState, useGameMeta } from "@/hooks";
import { api, errorText, reveal as revealPath } from "@/lib";
import { RANK_NAMES } from "@/lib/lobby/ranks";
import type { Replay, ReplayPlayer } from "@/lib/types";
import { toast } from "sonner";

/** Recorded online matches: date and time, game, both players with their rank; watch, delete. */
export function ReplaysPage() {
  const { t } = useTranslation();
  const { data: replays } = useQuery({ queryKey: ["replays"], queryFn: api.listReplays, staleTime: 0 });
  const reveal = async () => {
    try {
      await revealPath(await api.replaysFolder());
    } catch (e) {
      toast.error(errorText(e));
    }
  };
  return (
    <>
      <PageHeader
        kicker={t("nav.replays")}
        title={t("replays.title")}
        description={t("replays.description")}
        actions={<Button variant="secondary" onClick={reveal}><FolderOpen /> {t("replays.folder")}</Button>}
      />
      {replays && replays.length === 0 ? (
        <Empty icon={<Clapperboard />} title={t("replays.emptyTitle")}>{t("replays.emptyText")}</Empty>
      ) : (
        <div className="flex flex-col gap-3">{replays?.map((r) => <ReplayRow key={r.id} replay={r} />)}</div>
      )}
    </>
  );
}

function ReplayRow({ replay: r }: { replay: Replay }) {
  const { t, i18n } = useTranslation();
  const qc = useQueryClient();
  const { data } = useAppState();
  const { data: meta } = useGameMeta(r.game);
  const play = useAction(api.playReplay);
  const del = useAction(api.deleteReplay);
  const entry = data?.games.find((g) => g.id === r.game);
  const title = entry?.title ?? r.title ?? r.game;
  const when = new Date(r.time * 1000);
  const date = when.toLocaleDateString(i18n.language || undefined, { weekday: "short", day: "numeric", month: "long", year: "numeric" });
  const time = when.toLocaleTimeString(i18n.language || undefined, { hour: "2-digit", minute: "2-digit" });
  const length = `${Math.floor(r.seconds / 60)}:${String(r.seconds % 60).padStart(2, "0")}`;
  const p1 = r.players.find((p) => p.side === 1);
  const p2 = r.players.find((p) => p.side === 2);
  const canPlay = !!entry && entry.library.state === "ready" && !data?.running;
  const remove = () => {
    if (!window.confirm(t("replays.deleteAsk"))) return;
    del.mutate(r.id, { onSuccess: () => qc.invalidateQueries({ queryKey: ["replays"] }) });
  };
  return (
    <div className="surface flex flex-wrap items-center gap-4 rounded-xl px-4 py-3">
      <div className="flex size-14 shrink-0 items-center justify-center overflow-hidden rounded-lg bg-white p-1">
        {meta?.logo ? <img src={meta.logo} alt="" className="max-h-full max-w-full object-contain" /> : <Clapperboard className="size-6 text-black/50" />}
      </div>
      <div className="min-w-40 flex-1">
        <div className="font-display font-semibold leading-snug">{title}</div>
        <div className="text-xs text-muted-foreground">
          {date} · {time} · {length} · {t(r.mode === "lobby" ? "replays.lobby" : r.mode === "watch" ? "replays.watched" : "replays.direct")}
        </div>
      </div>
      <div className="flex min-w-64 flex-1 items-center justify-center gap-3">
        <PlayerCell player={p1} label="J1" me={r.side === 1} />
        <span className="font-display text-sm font-bold text-amber">VS</span>
        <PlayerCell player={p2} label="J2" me={r.side === 2} />
      </div>
      <div className="flex shrink-0 gap-2">
        <Button onClick={() => play.mutate(r.id)} disabled={!canPlay || play.isPending} title={entry ? undefined : t("replays.noGame")}>
          <Play /> {t("replays.watch")}
        </Button>
        <Button variant="secondary" size="icon" onClick={remove} title={t("replays.delete")} aria-label={t("replays.delete")}>
          <Trash2 />
        </Button>
      </div>
    </div>
  );
}

function PlayerCell({ player, label, me }: { player?: ReplayPlayer; label: string; me: boolean }) {
  const { t } = useTranslation();
  const rank = player?.rank ?? null;
  return (
    <div className="flex min-w-0 flex-col items-center text-center">
      <div className="text-[10px] font-semibold uppercase tracking-[0.2em] text-cyan">{label}{me ? ` · ${t("replays.you")}` : ""}</div>
      <div className="max-w-36 truncate text-sm font-semibold">{player?.pseudo || t("replays.unknown")}</div>
      {rank !== null && rank >= 0 && rank < RANK_NAMES.length ? (
        <>
          <RankEmblem rank={rank} width={80} />
          <div className="text-[11px] text-muted-foreground">{RANK_NAMES[rank]}</div>
        </>
      ) : (
        <div className="text-[11px] text-muted-foreground">{t("replays.noRank")}</div>
      )}
    </div>
  );
}
