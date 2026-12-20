import { useEffect, useState, type ReactNode } from "react";
import { useTranslation } from "react-i18next";
import appIcon from "@/assets/app-icon.png";
import { Dot } from "@/components/sidebar/Dot";
import { useAppState, useGameArt } from "@/hooks";
import { cn } from "@/lib";
import { useLobby, useUi, type Page } from "@/stores";

/** A controller button's label, as a fighting game draws it in its menus. */
function Key({ children, className }: { children: ReactNode; className?: string }) {
  return (
    <span className={cn("inline-flex h-6 min-w-6 items-center justify-center rounded-md border border-white/40 bg-black/50 px-1.5 font-display text-[11px] font-bold not-italic text-white", className)}>
      {children}
    </span>
  );
}

/** The "sf6" layout (beta): the pages as big slanted tabs across the top, LB / RB going from one to
 *  the next (useControllerNav), the game page counting as the library's. */
export function TopTabs() {
  const { t } = useTranslation();
  const { data } = useAppState();
  const { page, go } = useUi();
  const lobby = useLobby((s) => s.conn);
  const signedIn = useLobby((s) => !!s.me);
  const desktop = data?.os !== "android";
  const tabs: [Page, string][] = [
    ...(desktop ? ([["account", t("nav.online")]] as [Page, string][]) : []),
    ["library", t("nav.library")],
    ...(desktop ? ([["replays", t("nav.replays")], ["export", t("nav.export")], ["tools", t("nav.tools")]] as [Page, string][]) : []),
    ["log", t("nav.log")],
    ["about", t("nav.about")],
  ];
  const current = page === "game" ? "library" : page;
  return (
    <header className="drag fixed inset-x-0 top-0 z-20 sf-top border-b-2 border-[var(--sf-accent)]" data-tauri-drag-region>
      <div className="flex h-20 items-center gap-4 px-5">
        <img src={appIcon} alt="Multi-Arcade Recomp" title={`Multi-Arcade Recomp v${data?.version ?? ""}`} className="size-10 shrink-0 rounded-lg" />
        <nav className="no-drag flex min-w-0 flex-1 items-center justify-center gap-0.5">
          <Key className="mr-2 shrink-0">LB</Key>
          {tabs.map(([p, label]) => {
            const active = current === p;
            return (
              <button
                key={p}
                type="button"
                data-toptab={p}
                aria-current={active ? "page" : undefined}
                onClick={() => go(p)}
                className={cn(
                  "sf-tab relative -skew-x-12 px-3.5 py-1.5 font-display text-lg font-black uppercase italic tracking-tight whitespace-nowrap transition-all duration-200 outline-none",
                  active ? "sf-tab-on mx-2 scale-110" : "text-foreground/55 hover:text-foreground",
                )}
              >
                <span className="inline-flex skew-x-12 items-center gap-2">
                  {label}
                  {p === "account" && <Dot className={lobby === "online" && signedIn ? "bg-lime" : lobby === "connecting" ? "animate-pulse bg-amber" : "bg-muted-foreground/40"} />}
                  {p === "log" && data?.job && <Dot className="animate-pulse bg-cyan" />}
                </span>
              </button>
            );
          })}
          <Key className="ml-2 shrink-0">RB</Key>
        </nav>
      </div>
    </header>
  );
}

/** The art of the game last chosen, full screen behind the page, as a fighting game's menu shows its
 *  mode's key art; with no game chosen yet, the first one's. */
export function HeroBackdrop() {
  const { data } = useAppState();
  const hero = useUi((s) => s.hero);
  const gameId = useUi((s) => s.gameId);
  const page = useUi((s) => s.page);
  const wanted = (page === "game" ? gameId : hero) ?? hero ?? data?.games[0]?.id ?? "";
  // the art follows once the focus rests: going quickly along a row loads no full-screen picture
  const [id, setId] = useState(wanted);
  useEffect(() => {
    const timer = setTimeout(() => setId(wanted), 250);
    return () => clearTimeout(timer);
  }, [wanted]);
  const { data: art } = useGameArt(id);
  return (
    <div className="pointer-events-none sf-backdrop fixed inset-0 -z-10 overflow-hidden">
      {art && <img key={id} src={art} alt="" className="sf-hero absolute inset-0 size-full object-cover" />}
      <div className="sf-veil absolute inset-0" />
      <div className="sf-stripes absolute inset-0" />
    </div>
  );
}

/** The buttons' meaning, along the bottom edge. */
export function PadHints() {
  const { t } = useTranslation();
  const hints: [string, string][] = [
    ["A", t("sf6.play")],
    ["X", t("sf6.details")],
    ["B", t("sf6.back")],
    ["LB / RB", t("sf6.tabs")],
  ];
  return (
    <footer className="pointer-events-none fixed inset-x-0 bottom-0 z-20 flex sf-foot h-11 items-center justify-end gap-6 px-8 text-sm">
      {hints.map(([k, label]) => (
        <span key={k} className="flex items-center gap-2">
          <Key>{k}</Key>
          {label}
        </span>
      ))}
    </footer>
  );
}
