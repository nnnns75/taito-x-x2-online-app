import { api } from "@/lib";

/** Comfort mode (a handheld held at arm's length): a thick scrollbar, a larger interface, the right
 *  stick scrolls and the page is dragged by hand. "auto": on in Steam's Game Mode. <html data-comfort> */
export type Comfort = "auto" | "on" | "off";
const KEY = "x2.comfort";
let gameMode = false;

export const storedComfort = (): Comfort => {
  try {
    const v = localStorage.getItem(KEY);
    return v === "on" || v === "off" ? v : "auto";
  } catch {
    return "auto";
  }
};

export const comfortOn = () => "comfort" in document.documentElement.dataset;

const apply = (mode: Comfort) => {
  const on = mode === "on" || (mode === "auto" && gameMode);
  if (on) document.documentElement.dataset.comfort = "";
  else delete document.documentElement.dataset.comfort;
};

export const setComfort = (mode: Comfort) => {
  try {
    localStorage.setItem(KEY, mode);
  } catch {
    /* kept for this session only */
  }
  apply(mode);
};

/** A mouse (what Game Mode makes of a finger) drags the page; a real touch already scrolls it. */
const dragToScroll = () => {
  let from: { y: number; top: number; box: HTMLElement; moved: boolean } | null = null;
  const box = (el: Element | null) => {
    for (let e = el as HTMLElement | null; e; e = e.parentElement)
      if (e.scrollHeight > e.clientHeight && /auto|scroll/.test(getComputedStyle(e).overflowY)) return e;
    return null;
  };
  window.addEventListener("pointerdown", (e) => {
    from = null;
    const el = e.target as Element;
    if (!comfortOn() || e.pointerType === "touch" || e.button !== 0 || el.closest("input, textarea, select, button, a, [role=switch], [role=listbox]")) return;
    const b = box(el);
    // the scrollbar itself keeps its own drag
    if (b && e.clientX < b.getBoundingClientRect().left + b.clientWidth) from = { y: e.clientY, top: b.scrollTop, box: b, moved: false };
  });
  window.addEventListener("pointermove", (e) => {
    if (!from || !(e.buttons & 1)) return;
    const d = e.clientY - from.y;
    if (!from.moved && Math.abs(d) < 8) return;
    from.moved = true;
    from.box.scrollTop = from.top - d;
  });
  window.addEventListener("pointerup", () => (from = null));
};

export const startComfort = () => {
  apply(storedComfort());
  dragToScroll();
  void api
    .gameMode()
    .then((v) => {
      gameMode = !!v;
      apply(storedComfort());
    })
    .catch(() => {});
};
