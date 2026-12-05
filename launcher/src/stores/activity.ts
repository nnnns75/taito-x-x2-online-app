import { create } from "zustand";
import type { JobEvent } from "@/lib";

const MAX_LINES = 4000;
const append = (lines: string[], line: string) => (lines.length >= MAX_LINES ? [...lines.slice(-MAX_LINES + 1), line] : [...lines, line]);

interface Activity {
  /** The latest event of the running (or last) job. */
  job: JobEvent | null;
  /** When the running job started and when its compile step started (ms since epoch). */
  started: number | null;
  compileStarted: number | null;
  buildLog: string[];
  gameLog: string[];
  onJob: (e: JobEvent) => void;
  onBuildLine: (line: string) => void;
  onGameLine: (line: string) => void;
  clear: (which: "build" | "game") => void;
}

/** What the backend reports while it works: the job's progress and the build and game output. */
export const useActivity = create<Activity>((set) => ({
  job: null,
  started: null,
  compileStarted: null,
  buildLog: [],
  gameLog: [],
  onJob: (job) =>
    set((s) => {
      const fresh = !s.job || s.job.job !== job.job || ["done", "error", "cancelled"].includes(s.job.step);
      const now = Date.now();
      const started = fresh ? now : s.started ?? now;
      const compileStarted = job.step === "compile" ? (fresh || s.job?.step !== "compile" ? now : s.compileStarted ?? now) : fresh ? null : s.compileStarted;
      return { job, started, compileStarted };
    }),
  onBuildLine: (line) => set((s) => ({ buildLog: append(s.buildLog, line) })),
  onGameLine: (line) => set((s) => ({ gameLog: append(s.gameLog, line) })),
  clear: (which) => set(which === "build" ? { buildLog: [] } : { gameLog: [] }),
}));
