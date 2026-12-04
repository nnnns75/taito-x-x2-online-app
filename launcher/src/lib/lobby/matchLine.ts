/** A result printed by the game in a lobby match (x2-utf8fix.c / x2-netwin.c):
 *  "[x2-match] <match> <combat n°> win|loss". */
export interface MatchLine {
  match: string;
  round: number;
  won: boolean;
}

const RE = /^\[x2-match\] (\S+) (\d+) (win|loss)$/;

export function parseMatchLine(line: string): MatchLine | null {
  const m = RE.exec(line.trim());
  return m ? { match: m[1], round: Number(m[2]), won: m[3] === "win" } : null;
}
