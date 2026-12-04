import { useTranslation } from "react-i18next";
import { Avatar } from "@/components/lobby/Avatar";
import { RANK_NAMES } from "@/lib/lobby/ranks";
import { useLobby, useUi } from "@/stores";

/** Bottom right: "X is online" (5 s, 3 at most), round results, refusals. A click opens the profile. */
export function PresenceToasts() {
  const { t } = useTranslation();
  const toasts = useLobby((s) => s.toasts);
  const { openProfile, dismiss } = useLobby();
  const go = useUi((s) => s.go);
  if (!toasts.length) return null;
  return (
    <div className="pointer-events-none fixed bottom-4 right-4 z-50 flex w-80 flex-col gap-2">
      {toasts.map((tt) => {
        const text =
          tt.kind === "online" ? t("lobby.isOnline")
          : tt.kind === "declined" ? t("lobby.declined")
          : tt.kind === "round" && tt.round ? t(tt.round.promoted ? "lobby.promoted" : tt.round.demoted ? "lobby.demoted" : tt.round.delta >= 0 ? "lobby.roundWon" : "lobby.roundLost", { delta: Math.abs(tt.round.delta), rank: RANK_NAMES[tt.round.rank] })
          : tt.text === "challengeExpired" ? t("lobby.challengeExpired")
          : tt.text === "roundDisputed" ? t("lobby.roundDisputed")
          : tt.text === "passwordChanged" ? t("lobby.passwordChanged")
          : (tt.text ?? "");
        return (
          <button
            key={tt.id}
            type="button"
            className="pointer-events-auto flex items-center gap-3 rounded-xl border border-border bg-card/95 px-3 py-2.5 text-left shadow-lg backdrop-blur animate-in fade-in slide-in-from-right-4"
            onClick={() => {
              dismiss(tt.id);
              if (tt.pseudo) {
                openProfile(tt.pseudo);
                go("account");
              }
            }}
          >
            {tt.pseudo && <Avatar pseudo={tt.pseudo} hash={tt.avatarHash} size={36} status={tt.kind === "online" ? "online" : undefined} />}
            <span className="min-w-0 text-sm">
              {tt.pseudo && <span className="font-semibold">{tt.pseudo} </span>}
              <span className="text-muted-foreground">{text}</span>
            </span>
          </button>
        );
      })}
    </div>
  );
}
