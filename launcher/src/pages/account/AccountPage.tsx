import { useTranslation } from "react-i18next";
import { PageHeader, Section } from "@/components/common";
import { LiveMatches, PlayersPanel } from "@/components/lobby";
import { Button } from "@/components/ui";
import { CastSetting } from "@/pages/account/CastSetting";
import { DirectMatch } from "@/pages/account/DirectMatch";
import { LoginForm } from "@/pages/account/LoginForm";
import { OutRunRooms } from "@/pages/account/OutRunRooms";
import { ProfileView } from "@/pages/account/ProfileView";
import { useLobby } from "@/stores";

/** Known reasons (lobby store) shown translated; anything else is the error's own text. */
const REASONS = ["tailnetMissing", "tailnetStarting", "tailnetError", "lobbyUnreachable"] as const;
type Reason = (typeof REASONS)[number];
const known = (r: string): r is Reason => (REASONS as readonly string[]).includes(r);

/** The online page: the account (log in, avatar, ranks and results per game) and the players online. */
export function AccountPage() {
  const { t } = useTranslation();
  const { conn, reason, me: profile, veil, viewing, profiles, openProfile, reconnect } = useLobby();
  // While the sign-in sweep plays, the page stays the login form until the sweep turns it.
  const me = veil ? null : profile;
  const other = viewing && viewing !== profile?.pseudo ? profiles[viewing] : null;
  const status = conn === "online" ? t("account.connected") : conn === "connecting" ? t("account.connecting") : known(reason) ? t(`account.${reason}`) : reason;
  return (
    <>
      <PageHeader
        kicker={t("nav.online")}
        title={other ? other.pseudo : me ? me.pseudo : t("account.title")}
        description={
          <span className="inline-flex items-center gap-2">
            <span className={conn === "online" ? "block size-2 rounded-full bg-lime" : conn === "connecting" ? "block size-2 animate-pulse rounded-full bg-amber" : "block size-2 rounded-full bg-pink"} />
            {status}
          </span>
        }
        actions={
          other ? (
            <Button variant="outline" onClick={() => openProfile(null)}>{t("account.back")}</Button>
          ) : conn === "offline" && reason && !known(reason) ? (
            <Button variant="outline" onClick={reconnect}>{t("account.reconnect")}</Button>
          ) : undefined
        }
      />
      {me && !other && <OutRunRooms />}
      {me && !other && <LiveMatches />}
      {me && !other && <PlayersPanel />}
      <div>
        <div className="min-w-0">
          {other ? (
            <ProfileView profile={other} own={false} />
          ) : me ? (
            <ProfileView profile={me} own />
          ) : conn === "online" ? (
            <LoginForm />
          ) : (
            <Section title={t("account.offline")} description={t("account.offlineText")}>
              <div className="px-5 pb-4" />
            </Section>
          )}
        </div>
      </div>
      {me && !other && <CastSetting />}
      {!other && <DirectMatch />}
    </>
  );
}
