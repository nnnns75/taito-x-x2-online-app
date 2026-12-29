import { cn } from "@/lib";

/** a ping in ms, coloured: good under 80 ms, fair under 150, poor above */
export function Ping({ ms }: { ms: number | null | undefined }) {
  if (ms == null) return null;
  return <span className={cn("tabular-nums", ms < 80 ? "text-lime" : ms < 150 ? "text-amber" : "text-destructive")}>{ms} ms</span>;
}
