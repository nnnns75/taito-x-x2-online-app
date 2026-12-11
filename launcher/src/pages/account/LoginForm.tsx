import { useRef, useState } from "react";
import { flushSync } from "react-dom";
import { sweepFrom, sweepPage } from "@/components/liquid-glass/glass-sweep";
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
  const signIn = useRef<HTMLButtonElement>(null);
  const create = useRef<HTMLButtonElement>(null);
  /** Sends the login (or the new account) and turns the page to the profile behind a sweep
   *  (liquid-glass) once the server answers; a refusal lets the page go and the error shows. */
  const submit = (button: HTMLButtonElement | null, send: () => void) => {
    useLobby.setState({ veil: true });
    send();
    const work = answer();
    const played = button && sweepPage({ ...sweepFrom(button), work, change: () => flushSync(() => useLobby.setState({ veil: false })) });
    if (!played) useLobby.setState({ veil: false });
    else work.catch(() => useLobby.setState({ veil: false }));
  };
  return (
    <Section title={t("account.login")} description={t("account.loginText")}>
      <form
        className="flex flex-col gap-3 px-5 pb-4 pt-2 sm:max-w-sm"
        onSubmit={(e) => {
          e.preventDefault();
          if (ready) submit(signIn.current, () => login(pseudo.trim(), password));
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
          <Button ref={signIn} type="submit" disabled={!ready}>{t("account.signIn")}</Button>
          <Button ref={create} type="button" variant="outline" disabled={!ready} onClick={() => submit(create.current, () => register(pseudo.trim(), password))}>
            {t("account.create")}
          </Button>
        </div>
        <p className="text-xs text-muted-foreground">{t("account.rules")}</p>
      </form>
    </Section>
  );
}

/** Settles with the server's answer to a login: resolves on the profile, fails on an error, a
 *  lost connection or 10 s of silence. */
function answer(): Promise<void> {
  return new Promise((resolve, reject) => {
    const done = (ok: boolean) => {
      stop();
      clearTimeout(timer);
      if (ok) resolve();
      else reject(new Error("login"));
    };
    const stop = useLobby.subscribe((s) => {
      if (s.me) done(true);
      else if (s.error || s.conn !== "online") done(false);
    });
    const timer = setTimeout(() => done(false), 10000);
  });
}
