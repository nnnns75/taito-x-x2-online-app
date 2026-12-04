import { useState } from "react";
import { useTranslation } from "react-i18next";
import { Section } from "@/components/common";
import { Button, Input, Label } from "@/components/ui";
import { useLobby } from "@/stores";

/** Log in or create the account (pseudo and password). */
export function LoginForm() {
  const { t } = useTranslation();
  const { login, register, error, conn } = useLobby();
  const [pseudo, setPseudo] = useState("");
  const [password, setPassword] = useState("");
  const ready = conn === "online" && pseudo.length >= 3 && password.length >= 8;
  return (
    <Section title={t("account.login")} description={t("account.loginText")}>
      <form
        className="flex flex-col gap-3 px-5 pb-4 pt-2 sm:max-w-sm"
        onSubmit={(e) => {
          e.preventDefault();
          if (ready) login(pseudo.trim(), password);
        }}
      >
        <div className="flex flex-col gap-1.5">
          <Label htmlFor="x2-pseudo">{t("account.pseudo")}</Label>
          <Input id="x2-pseudo" value={pseudo} maxLength={16} autoComplete="username" onChange={(e) => setPseudo(e.target.value)} />
        </div>
        <div className="flex flex-col gap-1.5">
          <Label htmlFor="x2-password">{t("account.password")}</Label>
          <Input id="x2-password" type="password" value={password} maxLength={100} autoComplete="current-password" onChange={(e) => setPassword(e.target.value)} />
        </div>
        {error && <p className="text-xs text-destructive">{error}</p>}
        <div className="flex flex-wrap gap-2 pt-1">
          <Button type="submit" disabled={!ready}>{t("account.signIn")}</Button>
          <Button type="button" variant="outline" disabled={!ready} onClick={() => register(pseudo.trim(), password)}>
            {t("account.create")}
          </Button>
        </div>
        <p className="text-xs text-muted-foreground">{t("account.rules")}</p>
      </form>
    </Section>
  );
}
