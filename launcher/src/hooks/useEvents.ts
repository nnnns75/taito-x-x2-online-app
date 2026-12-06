import { useEffect } from "react";
import { useQueryClient } from "@tanstack/react-query";
import { toast } from "sonner";
import { i18n } from "@/i18n";
import { listen } from "@/lib";
import { jobLabel } from "@/lib";
import type { JobEvent } from "@/lib";
import { useActivity, useLobby } from "@/stores";

/** A failed tool's message is a heading and its last output lines: the error is near the end. */
function errorSummary(message?: string) {
  const lines = (message ?? "").split("\n").filter((l) => l.trim());
  if (lines.length <= 4) return lines.join("\n");
  return [lines[0], "…", ...lines.slice(-3)].join("\n");
}

/** The backend's events into the stores; the state is refreshed when a job or a game ends. */
export function useEvents() {
  const qc = useQueryClient();
  useEffect(() => {
    const { onJob, onBuildLine, onGameLine } = useActivity.getState();
    const t = i18n.t;
    const subs = [
      listen<JobEvent>("job", (e) => {
        onJob(e);
        if (e.step === "done" || e.step === "error" || e.step === "cancelled") {
          qc.invalidateQueries({ queryKey: ["state"] });
          if (e.step === "done") toast.success(t("jobs.finished", { job: jobLabel(t, e.job) }));
          if (e.step === "error") toast.error(t("jobs.failed", { job: jobLabel(t, e.job) }), { description: errorSummary(e.message) });
        }
      }),
      listen<{ job: string; line: string }>("job-log", (e) => onBuildLine(e.line)),
      listen<string>("game-output", (line) => {
        onGameLine(line);
        useLobby.getState().onGameLine(line);
      }),
      listen<{ running: string | null; code?: number | null }>("game-state", (e) => {
        qc.invalidateQueries({ queryKey: ["state"] });
        if (!e.running) qc.invalidateQueries({ queryKey: ["replays"] }); // a match just recorded
        useLobby.getState().onGameState(e.running);
        if (!e.running && e.code) toast.error(t("jobs.gameStopped", { code: e.code }));
      }),
    ];
    return () => subs.forEach((p) => p.then((off) => off()));
  }, [qc]);
}
