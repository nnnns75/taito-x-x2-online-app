import { useTranslation } from "react-i18next";
import { SelectRow } from "@/components/common";
import { useUi } from "@/stores";
import type { Layout } from "@/stores/ui";

/** The menu's layout: the sidebar, or tabs across the top like a fighting game's menu (beta). */
export function LayoutRow() {
  const { t } = useTranslation();
  const { layout, setLayout } = useUi();
  return (
    <SelectRow
      title={t("about.layout")}
      value={layout}
      options={[
        { value: "classic", label: t("about.layoutClassic") },
        { value: "sf6", label: t("about.layoutSf6") },
      ]}
      onChange={(v) => setLayout(v as Layout)}
    />
  );
}
