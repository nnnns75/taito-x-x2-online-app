import { Star } from "lucide-react";
import { useTranslation } from "react-i18next";
import { cn } from "@/lib";
import { useFavorites } from "@/stores";

/** The star that puts a game in (or takes it out of) the favourites. */
export function FavoriteButton({ id, className, tabIndex }: { id: string; className?: string; tabIndex?: number }) {
  const { t } = useTranslation();
  const on = useFavorites((s) => s.ids.includes(id));
  const toggle = useFavorites((s) => s.toggle);
  const label = on ? t("library.unfavorite") : t("library.favorite");
  return (
    <button
      type="button"
      tabIndex={tabIndex}
      title={label}
      aria-label={label}
      aria-pressed={on}
      onClick={(e) => {
        e.stopPropagation();
        toggle(id);
      }}
      className={cn("pointer-events-auto rounded-full p-1 transition-colors hover:bg-white/15", on ? "text-amber" : "text-white/70 hover:text-white", className)}
    >
      <Star className={cn("size-4", on && "fill-current")} />
    </button>
  );
}
