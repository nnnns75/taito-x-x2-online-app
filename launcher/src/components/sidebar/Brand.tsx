import appIcon from "@/assets/app-icon.png";
import { cn } from "@/lib";
import { useUi } from "@/stores";

/** Space Invaders' crab, 11 x 8: the Taito Station sign's invader. */
const INVADER = ["..X.....X..", "...X...X...", "..XXXXXXX..", ".XX.XXX.XX.", "XXXXXXXXXXX", "X.XXXXXXX.X", "X.X.....X.X", "...XX.XX..."];

function Invader({ className }: { className?: string }) {
  return (
    <svg viewBox="0 0 11 8" className={className} shapeRendering="crispEdges" aria-hidden>
      {INVADER.flatMap((row, y) => [...row].map((c, x) => (c === "X" ? <rect key={`${x}-${y}`} x={x} y={y} width={1} height={1} fill="currentColor" /> : null)))}
    </svg>
  );
}

/** The Taito Station skin's sign: the white invader and the name on a red banner. */
function TaitoBanner() {
  return (
    <div className="flex h-9 items-center gap-2 rounded-[3px] bg-[#e60012] px-2.5 text-white shadow-[0_2px_8px_rgb(230_0_18/0.35)] max-md:px-1.5">
      <Invader className="h-[18px] w-auto" />
      <span className="font-['Silkscreen'] text-[15px] font-bold leading-none tracking-[0.04em] whitespace-nowrap max-md:hidden">TAITO STATION</span>
    </div>
  );
}

/** The app icon and the name; in the Taito Station skin, its red banner. */
export function Brand() {
  const skin = useUi((s) => s.skin);
  if (skin === "taito") return <TaitoBanner />;
  return (
    <div className="flex items-center gap-2.5 max-md:justify-center">
      <img src={appIcon} alt="" className={cn("size-9 rounded-md")} />
      <div className="leading-tight max-md:hidden">
        <div className="font-display text-sm font-bold tracking-[0.18em]">MULTI-ARCADE</div>
        <div className="font-display text-[10px] tracking-[0.3em] text-muted-foreground">RECOMP</div>
      </div>
    </div>
  );
}
