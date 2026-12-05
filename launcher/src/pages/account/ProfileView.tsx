import { useRef, useState } from "react";
import { useTranslation } from "react-i18next";
import { Section } from "@/components/common";
import { Avatar, RankEmblem } from "@/components/lobby";
import { Ping } from "@/components/lobby/PlayersPanel";
import { Button, Input } from "@/components/ui";
import { useAppState } from "@/hooks";
import type { Profile } from "@/lib/lobby/protocol";
import { RANK_NAMES, rankLevel, rankNeed } from "@/lib/lobby/ranks";
import { useLobby } from "@/stores";

const pct = (w: number, l: number) => (w + l ? `${Math.round((100 * w) / (w + l))}\u00a0%` : "—");

/** A player's profile: avatar, best rank, rank and results per game, last matches. `own`: editable. */
export function ProfileView({ profile, own }: { profile: Profile; own: boolean }) {
  const { t } = useTranslation();
  const { data } = useAppState();
  const { setAvatar, setPassword, logout, error } = useLobby();
  const ping = useLobby((s) => s.ping);
  const file = useRef<HTMLInputElement>(null);
  const [pw, setPw] = useState({ open: false, old: "", neu: "" });
  const title = (id: string) => data?.catalog.find((g) => g.id === id)?.title ?? data?.games.find((g) => g.id === id)?.title ?? id;
  const best = profile.best;
  return (
    <>
      <Section>
        <div className="flex flex-wrap items-center gap-5 px-5 py-4">
          <button
            type="button"
            disabled={!own}
            className="group relative rounded-xl outline-none focus-visible:ring-2 focus-visible:ring-ring disabled:cursor-default"
            title={own ? t("account.changeAvatar") : undefined}
            onClick={() => file.current?.click()}
          >
            <Avatar pseudo={profile.pseudo} hash={profile.avatarHash} size={96} />
            {own && <span className="absolute inset-x-0 bottom-0 rounded-b-lg bg-black/60 py-0.5 text-[10px] text-white opacity-0 transition-opacity group-hover:opacity-100">{t("account.changeAvatar")}</span>}
          </button>
          <input
            ref={file}
            type="file"
            accept="image/png,image/jpeg,image/webp"
            className="hidden"
            onChange={(e) => {
              const f = e.target.files?.[0];
              if (f) void setAvatar(f);
              e.target.value = "";
            }}
          />
          <div className="min-w-0 flex-1">
            <div className="font-display text-2xl font-bold">{profile.pseudo}</div>
            <div className="mt-1 whitespace-nowrap text-sm text-muted-foreground">
              {t("account.total", { wins: profile.total.wins, losses: profile.total.losses, pct: pct(profile.total.wins, profile.total.losses) })}
            </div>
            {own && ping != null && (
              <div className="mt-0.5 text-sm text-muted-foreground">
                {t("lobby.ping")} <Ping ms={ping} />
              </div>
            )}
            {own && error && <p className="mt-1 text-xs text-destructive">{error}</p>}
          </div>
          <div className="flex flex-col items-center gap-1">
            <RankEmblem rank={best?.rank ?? 0} width={160} />
            <span className="text-xs text-muted-foreground">{best ? t("account.bestOn", { game: title(best.game) }) : RANK_NAMES[0]}</span>
          </div>
        </div>
      </Section>

      <Section title={t("account.perGame")}>
        {profile.stats.length === 0 ? (
          <p className="px-5 pb-4 pt-1 text-sm text-muted-foreground">{t("account.noMatches")}</p>
        ) : (
          <div className="overflow-x-auto px-3 pb-3">
            <table className="w-full text-sm">
              <thead className="text-left text-xs uppercase tracking-wider text-muted-foreground">
                <tr>
                  <th className="px-2 py-2 font-medium">{t("account.game")}</th>
                  <th className="px-2 py-2 font-medium">{t("account.rank")}</th>
                  <th className="px-2 py-2 font-medium">{t("account.points")}</th>
                  <th className="px-2 py-2 text-right font-medium">{t("account.wins")}</th>
                  <th className="px-2 py-2 text-right font-medium">{t("account.losses")}</th>
                  <th className="px-2 py-2 text-right font-medium">%</th>
                </tr>
              </thead>
              <tbody>
                {profile.stats.map((s) => (
                  <tr key={s.game} className="border-t border-border/60">
                    <td className="px-2 py-2 font-medium">{title(s.game)}</td>
                    <td className="px-2 py-2">
                      <div className="flex items-center gap-2">
                        <RankEmblem rank={s.rank} width={88} />
                        <div className="whitespace-nowrap leading-tight">
                          <div>{RANK_NAMES[s.rank]}</div>
                          {rankLevel(s.rank).toLowerCase() !== RANK_NAMES[s.rank].toLowerCase() && <div className="text-xs text-muted-foreground">{rankLevel(s.rank)}</div>}
                        </div>
                      </div>
                    </td>
                    <td className="px-2 py-2">
                      <div className="h-1.5 w-28 overflow-hidden rounded-full bg-muted">
                        <div className="h-full bg-cyan" style={{ width: `${Math.min(100, (100 * s.pts) / rankNeed(s.rank))}%` }} />
                      </div>
                      <div className="mt-1 text-xs text-muted-foreground">{s.pts} / {rankNeed(s.rank)}</div>
                    </td>
                    <td className="px-2 py-2 text-right tabular-nums text-lime">{s.wins}</td>
                    <td className="px-2 py-2 text-right tabular-nums text-pink">{s.losses}</td>
                    <td className="whitespace-nowrap px-2 py-2 text-right tabular-nums">{pct(s.wins, s.losses)}</td>
                  </tr>
                ))}
                <tr className="border-t border-border font-medium">
                  <td className="px-2 py-2" colSpan={3}>{t("account.totalRow")}</td>
                  <td className="px-2 py-2 text-right tabular-nums">{profile.total.wins}</td>
                  <td className="px-2 py-2 text-right tabular-nums">{profile.total.losses}</td>
                  <td className="whitespace-nowrap px-2 py-2 text-right tabular-nums">{pct(profile.total.wins, profile.total.losses)}</td>
                </tr>
              </tbody>
            </table>
          </div>
        )}
      </Section>

      {profile.recent.length > 0 && (
        <Section title={t("account.recent")}>
          <ul className="px-5 pb-3">
            {profile.recent.map((r) => (
              <li key={`${r.match}-${r.at}`} className="flex items-center justify-between gap-3 border-t border-border/60 py-2 text-sm first:border-t-0">
                <span className={r.won ? "font-medium text-lime" : "font-medium text-pink"}>{r.won ? t("account.won") : t("account.lost")}</span>
                <span className="min-w-0 flex-1 truncate">{t("account.against", { pseudo: r.opponent, game: title(r.game) })}</span>
                <span className="text-xs text-muted-foreground">{new Date(r.at).toLocaleString()}</span>
              </li>
            ))}
          </ul>
        </Section>
      )}

      {own && (
        <Section>
          <div className="flex flex-wrap items-center gap-2 px-5 py-3">
            {pw.open ? (
              <form
                className="flex flex-wrap items-center gap-2"
                onSubmit={(e) => {
                  e.preventDefault();
                  setPassword(pw.old, pw.neu);
                  setPw({ open: false, old: "", neu: "" });
                }}
              >
                <Input type="password" placeholder={t("account.oldPassword")} value={pw.old} onChange={(e) => setPw({ ...pw, old: e.target.value })} className="w-44" />
                <Input type="password" placeholder={t("account.newPassword")} value={pw.neu} onChange={(e) => setPw({ ...pw, neu: e.target.value })} className="w-44" />
                <Button type="submit" disabled={pw.neu.length < 8}>{t("account.save")}</Button>
              </form>
            ) : (
              <Button variant="outline" onClick={() => setPw({ ...pw, open: true })}>{t("account.changePassword")}</Button>
            )}
            <Button variant="ghost" className="ml-auto" onClick={logout}>{t("account.logout")}</Button>
          </div>
        </Section>
      )}
    </>
  );
}
