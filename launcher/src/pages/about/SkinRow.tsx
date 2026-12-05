import { useTranslation } from "react-i18next";
import { SelectRow } from "@/components/common";
import { useUi } from "@/stores";
import type { Skin } from "@/stores/ui";

/** The launcher's look: Taito Station (white and red) or the arcade at night. */
export function SkinRow() {
  const { t } = useTranslation();
  const { skin, setSkin } = useUi();
  return (
    <SelectRow
      title={t("about.skin")}
      value={skin}
      options={[
        { value: "taito", label: t("about.skinTaito") },
        { value: "night", label: t("about.skinNight") },
      ]}
      onChange={(v) => setSkin(v as Skin)}
    />
  );
}
