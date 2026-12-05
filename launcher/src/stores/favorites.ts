import { create } from "zustand";

/** The player's favourite games (ids), kept on this computer. */
const KEY = "x2.favorites";
const stored = (): string[] => {
  try {
    const v = JSON.parse(localStorage.getItem(KEY) ?? "[]");
    return Array.isArray(v) ? v.filter((x) => typeof x === "string") : [];
  } catch {
    return [];
  }
};

interface Favorites {
  ids: string[];
  toggle: (id: string) => void;
}

export const useFavorites = create<Favorites>((set) => ({
  ids: stored(),
  toggle: (id) =>
    set((s) => {
      const ids = s.ids.includes(id) ? s.ids.filter((x) => x !== id) : [...s.ids, id];
      try {
        localStorage.setItem(KEY, JSON.stringify(ids));
      } catch {
        /* kept for this session only */
      }
      return { ids };
    }),
}));
