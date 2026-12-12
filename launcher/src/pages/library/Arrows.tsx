import { useEffect, useRef, useState, type ReactNode } from "react";
import { ChevronDown, ChevronLeft, ChevronRight, ChevronUp } from "lucide-react";

/** Which ways there is more to see, kept up to date as the box scrolls, resizes or changes. */
function useMore(get: () => HTMLElement | null, axis: "x" | "y") {
  const [more, setMore] = useState({ before: false, after: false });
  useEffect(() => {
    const el = get();
    if (!el) return;
    let raf = 0;
    const measure = () => {
      raf = 0;
      // the content's edges against the box's: right in both reading directions
      const box = el.getBoundingClientRect();
      const kids = [...el.children].map((c) => c.getBoundingClientRect()).filter((r) => r.width && r.height);
      const before = kids.some((r) => (axis === "x" ? r.left < box.left - 8 : r.top < box.top - 8));
      const after = kids.some((r) => (axis === "x" ? r.right > box.right + 8 : r.bottom > box.bottom + 8));
      setMore((m) => (m.before === before && m.after === after ? m : { before, after }));
    };
    const later = () => {
      if (!raf) raf = requestAnimationFrame(measure);
    };
    const sizes = new ResizeObserver(later);
    sizes.observe(el);
    const content = new MutationObserver(() => {
      [...el.children].forEach((c) => sizes.observe(c));
      later();
    });
    content.observe(el, { childList: true, subtree: true });
    [...el.children].forEach((c) => sizes.observe(c));
    el.addEventListener("scroll", later, { passive: true });
    later();
    return () => {
      cancelAnimationFrame(raf);
      sizes.disconnect();
      content.disconnect();
      el.removeEventListener("scroll", later);
    };
  }, [get, axis]);
  return more;
}

/** A section's row in the sf6 layout, with an arrow on each side that has more games. The arrows
 *  are for the mouse and the touch screen (the focus already goes from card to card). */
export function CardRow({ children }: { children: ReactNode }) {
  const ref = useRef<HTMLDivElement>(null);
  const [get] = useState(() => () => ref.current);
  const more = useMore(get, "x");
  const slide = (way: number) => ref.current?.scrollBy({ left: way * ref.current.clientWidth * 0.8, behavior: "smooth" });
  return (
    <div className="sf-rowbox">
      <div ref={ref} className="sf-row">{children}</div>
      {more.before && (
        <button type="button" tabIndex={-1} aria-hidden onClick={() => slide(-1)} className="sf-arrow sf-arrow-left">
          <ChevronLeft />
        </button>
      )}
      {more.after && (
        <button type="button" tabIndex={-1} aria-hidden onClick={() => slide(1)} className="sf-arrow sf-arrow-right">
          <ChevronRight />
        </button>
      )}
    </div>
  );
}

const page = () => document.querySelector<HTMLElement>("main");

/** More sections above or below: an arrow at that edge of the page. */
export function PageArrows() {
  const more = useMore(page, "y");
  const slide = (way: number) => page()?.scrollBy({ top: way * (page()?.clientHeight ?? 0) * 0.6, behavior: "smooth" });
  return (
    <>
      {more.before && (
        <button type="button" tabIndex={-1} aria-hidden onClick={() => slide(-1)} className="sf-arrow sf-arrow-up">
          <ChevronUp />
        </button>
      )}
      {more.after && (
        <button type="button" tabIndex={-1} aria-hidden onClick={() => slide(1)} className="sf-arrow sf-arrow-down">
          <ChevronDown />
        </button>
      )}
    </>
  );
}
