import { useState } from "react";
import { useTranslation } from "react-i18next";
import { SelectRow } from "@/components/common";
import { setComfort, storedComfort, type Comfort } from "@/lib/comfort";

export function ComfortRow() {
  const { t } = useTranslation();
  const [mode, setMode] = useState(storedComfort);
  return (
    <SelectRow
      title={t("about.comfort")}
      description={t("about.comfortText")}
      value={mode}
      options={(["auto", "on", "off"] as const).map((v) => ({ value: v as string, label: t(`about.comfortModes.${v}`) }))}
      onChange={(v) => {
        setMode(v as Comfort);
        setComfort(v as Comfort);
      }}
    />
  );
}
