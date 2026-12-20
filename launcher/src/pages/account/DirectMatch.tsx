import { useState } from "react";
import { Cable, Copy, Eye, Globe, Play, Trash2, UserPlus } from "lucide-react";
import { useTranslation } from "react-i18next";
import { Row, Section, SwitchRow } from "@/components/common";
import { Button, Input, Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui";
import { useAppState } from "@/hooks";
import { api, errorText } from "@/lib";
import { useFriends, useLobby } from "@/stores";

/** Kept between visits: the last host, port, delay, side and game */
const KEY = "x2.direct";
/** the friend list's "none" (a value no name has) */
const NONE = "\u0000none";
type Saved = { mode: "host" | "join" | "watch"; ip: string; port: string; delay: string; game: string; friend?: string; upnp?: boolean };
const load = (): Saved => {
  try {
    return { mode: "host", ip: "", port: "7200", delay: "2", game: "", ...JSON.parse(localStorage.getItem(KEY) ?? "{}") };
  } catch {
    return { mode: "host", ip: "", port: "7200", delay: "2", game: "" };
  }
};

/** Experimental: a match straight between two machines, without the lobby server (it is down, or
 *  friends would rather play among themselves). One hosts (player 1, UDP port open), the other joins
 *  with the host's address; x2-player's netplay (X2NET_*) does the rest. No rank is counted. A third
 *  machine can watch the host's match (spectator, X2NET_MODE=watch) with the same address. */
export function DirectMatch() {
  const { t } = useTranslation();
  const { data } = useAppState();
  const pseudo = useLobby((s) => s.me?.pseudo);
  const [s, setS] = useState<Saved>(load);
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const { friends, put, remove } = useFriends();
  const [adding, setAdding] = useState<{ name: string; ip: string } | null>(null);
  const [pub, setPub] = useState<{ ip: string; shared: boolean } | null | "none" | "busy">(null);
  const findIp = async () => {
    setPub("busy");
    try {
      setPub((await api.publicIp()) ?? "none");
    } catch {
      setPub("none");
    }
  };
  const friend = friends.find((f) => f.name === s.friend);
  const games = (data?.games ?? []).filter((g) => g.supported && g.found && (!g.info?.script || g.id.startsWith("neo-") || g.id.startsWith("hng-")) && g.library.state === "ready");
  const game = games.some((g) => g.id === s.game) ? s.game : games[0]?.id ?? "";
  const set = (p: Partial<Saved>) =>
    setS((o) => {
      const n = { ...o, ...p };
      try {
        localStorage.setItem(KEY, JSON.stringify(n));
      } catch {
        /* not kept */
      }
      return n;
    });
  const port = /^\d{1,5}$/.test(s.port) ? s.port : "7200";
  const ready = !!game && !data?.running && (s.mode === "host" || s.ip.trim().length > 0);
  const start = async () => {
    setError(null);
    setBusy(true);
    const host = s.ip.trim();
    // "ip:port" as typed; an IPv6 address in brackets; else the port above
    const peer = /^[^:]+:\d+$/.test(host) || host.startsWith("[") ? host : host.includes(":") ? `[${host}]:${port}` : `${host}:${port}`;
    const title = games.find((g) => g.id === game)?.title ?? game; // for the replay's description
    if (s.mode === "watch") {
      // a spectator only receives (from its own free port): no port to open, no delay
      try {
        await api.launchMatch(game, { X2NET_MODE: "watch", X2NET_PEER: peer, X2NET_NAME: pseudo ?? "Player", X2RP_TITLE: title, ...(friend ? { X2RP_P1_NAME: friend.name } : {}) });
      } catch (e) {
        setError(errorText(e));
      } finally {
        setBusy(false);
      }
      return;
    }
    const env: Record<string, string> = {
      X2NET_MODE: s.mode,
      X2NET_PORT: port,
      X2NET_DELAY: /^\d{1,2}$/.test(s.delay) ? s.delay : "2",
      X2NET_NAME: pseudo ?? "Player",
      X2RP_TITLE: title,
    };
    // the launcher opens the port on the router (UPnP / NAT-PMP) for the match
    if (s.upnp !== false) env.X2NET_UPNP = "1";
    if (s.mode === "join") env.X2NET_PEER = peer;
    try {
      await api.launchMatch(game, env);
    } catch (e) {
      setError(errorText(e));
    } finally {
      setBusy(false);
    }
  };
  const items = games.map((g) => ({ value: g.id, label: g.title }));
  const modes = [
    { value: "host", label: t("direct.host") },
    { value: "join", label: t("direct.join") },
    { value: "watch", label: t("direct.watch") },
  ];
  return (
    <Section title={t("direct.title")} description={t("direct.description")}>
      {games.length === 0 ? (
        <p className="px-5 pb-4 pt-1 text-sm text-muted-foreground">{t("direct.noGame")}</p>
      ) : (
        <div className="divide-y divide-border/60">
          <Row title={t("direct.game")}>
            <Select value={game} items={items} onValueChange={(v) => v !== null && set({ game: v as string })}>
              <SelectTrigger size="sm" className="min-w-56 bg-secondary"><SelectValue /></SelectTrigger>
              <SelectContent>{items.map((i) => <SelectItem key={i.value} value={i.value}>{i.label}</SelectItem>)}</SelectContent>
            </Select>
          </Row>
          <Row title={t("direct.friend")} description={friend ? (friend.ip ? t("direct.friendIp", { ip: friend.ip }) : t("direct.friendNoIp")) : t("direct.friendHint")}>
            <div className="flex flex-wrap items-center gap-2">
              {friends.length > 0 && (
                <Select
                  value={friend?.name ?? NONE}
                  items={[{ value: NONE, label: t("direct.noFriend") }, ...friends.map((f) => ({ value: f.name, label: f.ip ? `${f.name} (${f.ip})` : f.name }))]}
                  onValueChange={(v) => {
                    const f = friends.find((x) => x.name === v);
                    set(f ? { friend: f.name, ip: f.ip || s.ip, mode: s.mode } : { friend: undefined });
                  }}
                >
                  <SelectTrigger size="sm" className="min-w-48 bg-secondary"><SelectValue /></SelectTrigger>
                  <SelectContent>
                    <SelectItem value={NONE}>{t("direct.noFriend")}</SelectItem>
                    {friends.map((f) => <SelectItem key={f.name} value={f.name}>{f.ip ? `${f.name} (${f.ip})` : f.name}</SelectItem>)}
                  </SelectContent>
                </Select>
              )}
              {friend && (
                <Button variant="ghost" size="icon-sm" title={t("direct.removeFriend")} aria-label={t("direct.removeFriend")} onClick={() => { remove(friend.name); set({ friend: undefined }); }}>
                  <Trash2 />
                </Button>
              )}
              <Button variant="secondary" size="sm" onClick={() => setAdding(adding ? null : { name: "", ip: "" })}><UserPlus /> {t("direct.addFriend")}</Button>
            </div>
          </Row>
          {adding && (
            <Row title={t("direct.newFriend")}>
              <div className="flex flex-wrap items-center gap-2">
                <Input className="w-40" placeholder={t("direct.friendName")} value={adding.name} onChange={(e) => setAdding({ ...adding, name: e.target.value })} />
                <Input className="w-44" placeholder="192.168.1.20" value={adding.ip} onChange={(e) => setAdding({ ...adding, ip: e.target.value })} />
                <Button
                  size="sm"
                  disabled={!adding.name.trim()}
                  onClick={() => {
                    put(adding.name, adding.ip);
                    set({ friend: adding.name.trim(), ip: adding.ip.trim() || s.ip });
                    setAdding(null);
                  }}
                >
                  {t("direct.save")}
                </Button>
              </div>
            </Row>
          )}
          <Row title={t("direct.side")} description={s.mode === "host" ? t("direct.hostHint", { port }) : s.mode === "watch" ? t("direct.watchHint") : t("direct.joinHint")}>
            <Select value={s.mode} items={modes} onValueChange={(v) => v !== null && set({ mode: v as Saved["mode"] })}>
              <SelectTrigger size="sm" className="min-w-44 bg-secondary"><SelectValue /></SelectTrigger>
              <SelectContent>{modes.map((i) => <SelectItem key={i.value} value={i.value}>{i.label}</SelectItem>)}</SelectContent>
            </Select>
          </Row>
          {s.mode !== "watch" && <SwitchRow title={t("direct.upnp")} description={t("direct.upnpHint")} checked={s.upnp !== false} onChange={(v) => set({ upnp: v })} />}
          {s.mode === "host" && (
            <Row
              title={t("direct.publicIp")}
              description={
                pub === "none" ? t("direct.publicIpNone") : pub && typeof pub === "object" ? (pub.shared ? t("direct.publicIpShared") : t("direct.publicIpHint")) : t("direct.publicIpAsk")
              }
            >
              <div className="flex items-center gap-2">
                {pub && typeof pub === "object" && (
                  <>
                    <span className="font-mono text-sm">{pub.ip}</span>
                    <Button variant="ghost" size="icon-sm" title={t("direct.copy")} aria-label={t("direct.copy")} onClick={() => void navigator.clipboard?.writeText(pub.ip)}>
                      <Copy />
                    </Button>
                  </>
                )}
                <Button variant="secondary" size="sm" disabled={pub === "busy"} onClick={() => void findIp()}>
                  <Globe /> {t("direct.findIp")}
                </Button>
              </div>
            </Row>
          )}
          {s.mode !== "host" && (
            <Row title={s.mode === "watch" ? t("direct.watchAddress") : t("direct.address")}>
              <Input
                className="w-56"
                placeholder="192.168.1.20"
                value={s.ip}
                onChange={(e) => {
                  set({ ip: e.target.value });
                  if (friend) put(friend.name, e.target.value);
                }}
              />
            </Row>
          )}
          <Row title={s.mode === "watch" ? t("direct.watchPort") : t("direct.port")} description={s.mode === "watch" ? undefined : t("direct.delayHint")}>
            <div className="flex items-center gap-2">
              <Input className="w-24" inputMode="numeric" value={s.port} onChange={(e) => set({ port: e.target.value })} aria-label={t("direct.port")} />
              {s.mode !== "watch" && (
                <Input className="w-16" inputMode="numeric" value={s.delay} onChange={(e) => set({ delay: e.target.value })} aria-label={t("direct.delay")} title={t("direct.delay")} />
              )}
            </div>
          </Row>
          <Row title={<span className="inline-flex items-center gap-2"><Cable className="size-4" />{t("direct.start")}</span>} description={error ?? undefined}>
            <Button disabled={!ready || busy} onClick={() => void start()}>
              {s.mode === "watch" ? <Eye /> : <Play />} {s.mode === "host" ? t("direct.hostButton") : s.mode === "watch" ? t("direct.watchButton") : t("direct.joinButton")}
            </Button>
          </Row>
        </div>
      )}
    </Section>
  );
}
