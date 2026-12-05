import { create } from "zustand";

/** Friends for direct IP matches: a name (a lobby pseudo or any) and their IP address, kept on
 *  this computer. */
export interface Friend { name: string; ip: string }
const KEY = "x2.friends";
const stored = (): Friend[] => {
  try {
    const v = JSON.parse(localStorage.getItem(KEY) ?? "[]");
    return Array.isArray(v) ? v.filter((f) => f && typeof f.name === "string").map((f) => ({ name: f.name, ip: typeof f.ip === "string" ? f.ip : "" })) : [];
  } catch {
    return [];
  }
};
const save = (friends: Friend[]) => {
  try {
    localStorage.setItem(KEY, JSON.stringify(friends));
  } catch {
    /* kept for this session only */
  }
  return { friends };
};

interface Friends {
  friends: Friend[];
  /** adds a friend, or changes the IP of the one with that name (an empty IP keeps the known one) */
  put: (name: string, ip?: string) => void;
  remove: (name: string) => void;
}

export const useFriends = create<Friends>((set) => ({
  friends: stored(),
  put: (name, ip = "") =>
    set((s) => {
      const n = name.trim();
      if (!n) return s;
      const known = s.friends.find((f) => f.name === n);
      return save(known ? s.friends.map((f) => (f.name === n ? { name: n, ip: ip.trim() || f.ip } : f)) : [...s.friends, { name: n, ip: ip.trim() }]);
    }),
  remove: (name) => set((s) => save(s.friends.filter((f) => f.name !== name))),
}));
