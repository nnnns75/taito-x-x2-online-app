import { useState } from "react";
import { useTranslation } from "react-i18next";
import { Row, Section, SelectRow } from "@/components/common";
import type { GameSettings } from "@/lib";

/** The picture effects the players read from X2VID_* (0-100), kept as lines of the game's environment. */
const SLIDERS = [
  { key: "CURVE", label: "curve", base: 0 },
  { key: "SCAN", label: "scan", base: 0 },
  { key: "MASK", label: "mask", base: 0 },
  { key: "VIGN", label: "vignette", base: 0 },
  { key: "BLOOM", label: "bloom", base: 0 },
  { key: "SHARP", label: "sharp", base: 0 },
  { key: "BRIGHT", label: "bright", base: 50 },
  { key: "SAT", label: "saturation", base: 50 },
  { key: "SIDE", label: "side", base: 0 },
] as const;

type Key = (typeof SLIDERS)[number]["key"] | "SCALE" | "ASPECT";
type Values = Partial<Record<Key, number>>;

const PRESETS: { id: "none" | "light" | "arcade" | "tv" | "pixels"; values: Values }[] = [
  { id: "none", values: {} },
  { id: "light", values: { SCAN: 30, MASK: 15, VIGN: 20, BLOOM: 15 } },
  { id: "arcade", values: { CURVE: 35, SCAN: 55, MASK: 30, VIGN: 40, BLOOM: 30, SHARP: 40, BRIGHT: 58, SAT: 58 } },
  { id: "tv", values: { CURVE: 70, SCAN: 60, MASK: 40, VIGN: 60, BLOOM: 45, BRIGHT: 60, SAT: 45 } },
  { id: "pixels", values: { SHARP: 70 } },
];

/** What the script games' emulators can reproduce; recompiled games take everything. */
const SUPPORTED: Record<string, Key[]> = {
  "neo-": ["CURVE", "SCAN", "MASK", "BLOOM", "SIDE", "SCALE", "ASPECT"],
  "hng-": ["SCAN", "SHARP", "SCALE", "ASPECT"],
};

const read = (env: string, key: Key, base: number) => {
  const m = env.match(new RegExp(`^\\s*X2VID_${key}\\s*=\\s*(\\d+)`, "m"));
  return m ? Math.min(100, Number(m[1])) : base;
};

/** `env` with the lines of `values` replaced; a value at its default has no line. */
const write = (env: string, values: Values) => {
  const keys = Object.keys(values);
  const kept = env.split("\n").filter((l) => l.trim() && !keys.some((k) => l.trim().startsWith(`X2VID_${k}=`)));
  const added = Object.entries(values)
    .filter(([k, v]) => v !== (SLIDERS.find((s) => s.key === k)?.base ?? 0))
    .map(([k, v]) => `X2VID_${k}=${v}`);
  return [...kept, ...added].join("\n");
};

export function VideoEffects({ game, s, set, native = false }: { game: string; s: GameSettings; set: (patch: Partial<GameSettings>) => void; native?: boolean }) {
  const { t } = useTranslation();
  // a slider being dragged: saved when it is released
  const [drag, setDrag] = useState<Values>({});
  const only = native ? SUPPORTED[game.slice(0, 4)] : undefined;
  if (native && !only) return null;
  const has = (key: Key) => !only || only.includes(key);
  const sliders = SLIDERS.filter((x) => has(x.key));
  const value = (key: Key, base = 0) => drag[key] ?? read(s.env, key, base);
  const save = (values: Values) => {
    setDrag({});
    set({ env: write(s.env, values) });
  };
  const release = () => {
    if (Object.keys(drag).length) save(drag);
  };
  const preset = PRESETS.find((p) => sliders.every((x) => x.key === "SIDE" || value(x.key, x.base) === (p.values[x.key] ?? x.base)))?.id ?? "custom";
  const choose = (id: string) => {
    const p = PRESETS.find((x) => x.id === id);
    if (p) save(Object.fromEntries(sliders.map((x) => [x.key, p.values[x.key] ?? x.base])));
  };
  return (
    <Section title={t("game.video.title")} description={t("game.video.text")}>
      <SelectRow
        title={t("game.video.preset")}
        value={preset}
        options={[...PRESETS.map((p) => ({ value: p.id as string, label: t(`game.video.presets.${p.id}`) })), { value: "custom", label: t("game.video.presets.custom") }]}
        onChange={choose}
      />
      {sliders.map((x) => (
        <Row key={x.key} title={t(`game.video.${x.label}`)}>
          <input
            type="range"
            min={0}
            max={100}
            step={5}
            className="w-48 accent-primary"
            aria-label={t(`game.video.${x.label}`)}
            value={value(x.key, x.base)}
            onChange={(e) => setDrag({ [x.key]: Number(e.target.value) })}
            onPointerUp={release}
            onKeyUp={release}
            onBlur={release}
          />
          <span className="w-8 text-right text-xs text-muted-foreground">{value(x.key, x.base)}</span>
        </Row>
      ))}
      <SelectRow
        title={t("game.video.aspect")}
        value={value("ASPECT")}
        options={[
          { value: 0, label: t("game.video.aspectOriginal") },
          { value: 1, label: "4:3" },
          { value: 2, label: "16:9" },
          { value: 3, label: t("game.video.aspectStretch") },
        ]}
        onChange={(ASPECT) => save({ ASPECT })}
      />
      <SelectRow
        title={t("game.video.scaling")}
        value={value("SCALE")}
        options={[
          { value: 0, label: t("game.video.scalingFit") },
          { value: 1, label: t("game.video.scalingInteger") },
        ]}
        onChange={(SCALE) => save({ SCALE })}
      />
    </Section>
  );
}
