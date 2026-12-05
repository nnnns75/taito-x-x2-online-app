import { useEffect, useState } from "react";
import { useTranslation } from "react-i18next";
import { bytes } from "@/lib";
import { jobLabel, stepText } from "@/lib";
import { cn } from "@/lib";
import { useActivity } from "@/stores";
import type { JobEvent } from "@/lib";

/** The steps of a game build in order, and the share of the whole each one takes (compile dominates). */
const BUILD_STEPS: Record<string, [number, number, number]> = {
  // step: [index, start %, end %]
  hash: [1, 0, 3],
  reuse: [1, 3, 90],
  generate: [2, 3, 12],
  compile: [3, 12, 95],
  link: [4, 95, 100],
};

function clock(ms: number): string {
  const s = Math.max(0, Math.round(ms / 1000));
  const m = Math.floor(s / 60);
  return `${m}:${String(s % 60).padStart(2, "0")}`;
}

/** Overall percentage of a game build, from its step and that step's count. */
function overall(job: JobEvent): number | null {
  const st = BUILD_STEPS[job.step];
  if (!st) return null;
  const [, a, b] = st;
  const frac = job.total ? Math.min(1, (job.done ?? 0) / job.total) : 0;
  return a + (b - a) * frac;
}

/** The running job's progress, when `match` (a job id or prefix) is the running job. */
export function JobProgress({ match, className }: { match: string; className?: string }) {
  const { t } = useTranslation();
  const job = useActivity((s) => s.job);
  const started = useActivity((s) => s.started);
  const compileStarted = useActivity((s) => s.compileStarted);
  const running = !!job && job.job.startsWith(match) && !["done", "error", "cancelled"].includes(job.step);
  const [now, setNow] = useState(Date.now());
  useEffect(() => {
    if (!running) return;
    const id = setInterval(() => setNow(Date.now()), 1000);
    return () => clearInterval(id);
  }, [running]);
  if (!running || !job) return null;
  const total = job.total ?? 0;
  const done = job.done ?? 0;
  const isBuild = job.job.startsWith("library:") || job.job.startsWith("export:");
  const whole = isBuild ? overall(job) : null;
  const pct = whole !== null ? whole : total > 0 ? Math.min(100, (done / total) * 100) : null;
  const count = total > 0 ? (job.step === "download" ? t("jobs.bytesOf", { done: bytes(done), total: bytes(total) }) : t("jobs.files", { done, total })) : null;
  const stepNo = isBuild && BUILD_STEPS[job.step] ? t("jobs.stepOf", { n: BUILD_STEPS[job.step][0], total: 4 }) : null;
  const elapsed = started ? now - started : 0;
  // time left: from the compile rate (files done per ms since the compile step began)
  let left: number | null = null;
  if (job.step === "compile" && compileStarted && done > 0 && total > done) left = ((now - compileStarted) / done) * (total - done) * 1.05;
  else if (job.step === "link") left = 3000;
  return (
    <div className={cn("surface-inset rounded-xl px-4 py-3", className)}>
      <div className="mb-2 flex items-center justify-between gap-3 text-xs">
        <span className="font-medium text-foreground">
          {jobLabel(t, job.job)}: {stepText(t, job)}
          {stepNo && <span className="ml-2 text-muted-foreground">({stepNo})</span>}
        </span>
        {pct !== null && <span className="tabular-nums font-semibold text-foreground">{Math.floor(pct)} %</span>}
      </div>
      <div className="h-1.5 overflow-hidden rounded-full bg-white/5">
        {pct === null ? (
          <div className="h-full w-1/3 animate-pulse rounded-full bg-gradient-to-r from-cyan/30 via-cyan to-cyan/30" />
        ) : (
          <div className="h-full rounded-full bg-gradient-to-r from-amber to-pink transition-[width] duration-300" style={{ width: `${pct}%` }} />
        )}
      </div>
      <div className="mt-2 flex items-center justify-between gap-3 text-[11px] tabular-nums text-muted-foreground">
        <span>{count ?? ""}</span>
        <span>
          {t("jobs.elapsed", { time: clock(elapsed) })}
          {left !== null && <> · {t("jobs.left", { time: clock(left) })}</>}
        </span>
      </div>
    </div>
  );
}
