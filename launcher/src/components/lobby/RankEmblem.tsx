import ranks from "@/assets/ranks.png";
import { RANK_NAMES } from "@/lib/lobby/ranks";
import { cn } from "@/lib";

/** A rank's emblem, cut from the sheet (4 columns of 240 × 90, 12 rows). */
export function RankEmblem({ rank, width = 120, className }: { rank: number; width?: number; className?: string }) {
  const h = (width * 90) / 240;
  return (
    <span
      role="img"
      aria-label={RANK_NAMES[rank]}
      title={RANK_NAMES[rank]}
      className={cn("inline-block shrink-0 bg-no-repeat", className)}
      style={{ width, height: h, backgroundImage: `url(${ranks})`, backgroundSize: `${width * 4}px ${h * 12}px`, backgroundPosition: `${-(rank % 4) * width}px ${-Math.floor(rank / 4) * h}px` }}
    />
  );
}
