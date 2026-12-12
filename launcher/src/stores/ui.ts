import { create } from "zustand";

/** The launcher's look: "night" (the arcade at night) or "taito" (Taito Station). */
export type Skin = "night" | "taito";
const SKIN_KEY = "x2.skin";
export const storedSkin = (): Skin => {
  try {
    return localStorage.getItem(SKIN_KEY) === "night" ? "night" : "taito";
  } catch {
    return "taito";
  }
};
/** An arcade cabinet's theme (the About page's "Theme" line, localStorage x2-theme): in the sf6
 *  layout it goes over the night colours, the Taito Station look standing aside. */
const cabinetTheme = () => {
  try {
    return !!localStorage.getItem("x2-theme");
  } catch {
    return false;
  }
};
const shownSkin = (layout: Layout, skin: Skin): Skin => (layout === "sf6" && cabinetTheme() ? "night" : skin);
/** <html data-skin> drives the CSS (index.css) */
export const applySkin = (skin: Skin) => {
  document.documentElement.dataset.skin = shownSkin(storedLayout(), skin);
};

/** The menu's layout: "classic" (the sidebar) or "sf6" (tabs across the top, a fighting game's
 *  main menu: beta). <html data-layout> drives the CSS. */
export type Layout = "classic" | "sf6";
const LAYOUT_KEY = "x2.layout";
export const storedLayout = (): Layout => {
  try {
    return localStorage.getItem(LAYOUT_KEY) === "sf6" ? "sf6" : "classic";
  } catch {
    return "classic";
  }
};
export const applyLayout = (layout: Layout) => {
  document.documentElement.dataset.layout = layout;
  document.documentElement.dataset.skin = shownSkin(layout, storedSkin());
};
// the theme chosen or changed (the injected theme module says so)
if (typeof document !== "undefined") document.addEventListener("x2theme", () => applySkin(storedSkin()));

export type Page = "account" | "library" | "replays" | "game" | "export" | "tools" | "log" | "about";

interface Ui {
  page: Page;
  gameId: string | null;
  /** full-screen mode: the sidebar hidden, a button by the logo brings it back (remembered) */
  menuHidden: boolean;
  /** in full-screen mode, the sidebar shown over the page for a moment (a controller opened it) */
  menuPeek: boolean;
  go: (page: Page, gameId?: string) => void;
  setMenuHidden: (hidden: boolean) => void;
  setMenuPeek: (peek: boolean) => void;
  skin: Skin;
  setSkin: (skin: Skin) => void;
  layout: Layout;
  setLayout: (layout: Layout) => void;
  /** the game whose art fills the background (sf6 layout): the card last focused or hovered */
  hero: string | null;
  setHero: (id: string | null) => void;
}

// "#tools", "#game:kof13": open on that page (screenshots of the browser preview)
const [hashPage, hashGame] = (typeof location !== "undefined" ? location.hash.slice(1) : "").split(":");
const PAGES: Page[] = ["account", "library", "replays", "game", "export", "tools", "log", "about"];
const MENU_KEY = "x2.menuHidden";
const stored = (() => {
  try {
    return localStorage.getItem(MENU_KEY) === "1";
  } catch {
    return false;
  }
})();

/** The page shown and the game it is about. */
export const useUi = create<Ui>((set) => ({
  page: PAGES.includes(hashPage as Page) ? (hashPage as Page) : "library",
  gameId: hashGame ?? null,
  menuHidden: stored,
  menuPeek: false,
  go: (page, gameId) => set((s) => ({ page, gameId: gameId ?? s.gameId })),
  setMenuHidden: (menuHidden) => {
    try {
      localStorage.setItem(MENU_KEY, menuHidden ? "1" : "0");
    } catch {
      /* a convenience: not kept without storage */
    }
    set({ menuHidden, menuPeek: false });
  },
  setMenuPeek: (menuPeek) => set({ menuPeek }),
  skin: storedSkin(),
  setSkin: (skin) => {
    try {
      localStorage.setItem(SKIN_KEY, skin);
    } catch {
      /* kept for this session only */
    }
    applySkin(skin);
    set({ skin });
  },
  layout: storedLayout(),
  setLayout: (layout) => {
    try {
      localStorage.setItem(LAYOUT_KEY, layout);
    } catch {
      /* kept for this session only */
    }
    applyLayout(layout);
    set({ layout });
  },
  hero: null,
  setHero: (hero) => set({ hero }),
}));
