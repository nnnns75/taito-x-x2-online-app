import { useEffect } from "react";
import { FolderPlus, FolderSearch, Gamepad2, MessagesSquare, RefreshCw, ShieldCheck } from "lucide-react";
import { Trans, useTranslation } from "react-i18next";
import { Empty, PageHeader, Row, Section, SectionHeading } from "@/components/common";
import { Button } from "@/components/ui";
import { useAction, useAddGame, useAppState, usePlayerCounts, useScanFolder } from "@/hooks";
import { api, cn, openUrl, queryClient } from "@/lib";
import { byTitle, genreSections, type SectionKey } from "@/lib/genres";
import { CardRow, PageArrows } from "@/pages/library/Arrows";
import { GameCard } from "@/pages/library/GameCard";
import { useFavorites, useUi } from "@/stores";

const refresh = () => queryClient.invalidateQueries({ queryKey: ["state"] });
/** the Refresh button: the library and the art (ES-DE media added since shows up) */
const refreshAll = () => {
  void refresh();
  void queryClient.resetQueries({ queryKey: ["art"] });
};

/** The project's Discord server (a permanent invite) */
const DISCORD = "https://discord.gg/bEQYMsEe9A";

export function LibraryPage() {
  const { t } = useTranslation();
  const { data } = useAppState();
  const menuHidden = useUi((s) => s.menuHidden);
  const sf6 = useUi((s) => s.layout) === "sf6";
  const addGame = useAddGame();
  const scanFolder = useScanFolder();
  const allow = useAction(api.allowAllFiles);
  const onAndroid = !!data?.android;
  const favorites = useFavorites((s) => s.ids);
  const counts = usePlayerCounts();
  // Android: back from the permission screen, a game or a file manager, the folder may have changed
  useEffect(() => {
    if (!onAndroid) return;
    const back = () => document.visibilityState === "visible" && void refresh();
    document.addEventListener("visibilitychange", back);
    return () => document.removeEventListener("visibilitychange", back);
  }, [onAndroid]);
  if (!data) return null;
  const android = data.android;
  const discord = (
    <Button variant="secondary" onClick={() => openUrl(DISCORD)} title={t("library.discordHint")}>
      <MessagesSquare /> Discord
    </Button>
  );
  return (
    <>
      <PageHeader
        kicker={t("library.kicker")}
        title={t("library.title")}
        description={android ? t("library.android.description", { path: android.roms }) : t("library.description")}
        actions={
          android ? (
            <>
              {discord}
              <Button variant="secondary" onClick={refreshAll}><RefreshCw /> {t("library.android.refresh")}</Button>
            </>
          ) : (
            <>
              {discord}
              <Button variant="secondary" onClick={scanFolder} title={t("library.scanHint")}><FolderSearch /> {t("library.scan")}</Button>
              <Button onClick={addGame}><FolderPlus /> {t("library.add")}</Button>
            </>
          )
        }
      />
      {android && !android.all_files && (
        <Section>
          <Row title={t("library.android.allowTitle")} description={t("library.android.allowText")}>
            <Button onClick={() => allow.mutate(undefined)}><ShieldCheck /> {t("library.android.allow")}</Button>
          </Row>
        </Section>
      )}
      {data.games.length === 0 ? (
        <Empty icon={<Gamepad2 />} title={t("library.emptyTitle")}>
          {android ? (
            <Trans i18nKey="library.android.emptyText" values={{ path: android.roms }} components={{ code: <code className="text-foreground" /> }} />
          ) : (
            <>
              <Trans i18nKey="library.emptyText" components={{ code: <code className="text-foreground" /> }} />
              <div className="mt-5 flex flex-wrap justify-center gap-2">
                <Button variant="secondary" onClick={scanFolder}><FolderSearch /> {t("library.scan")}</Button>
                <Button onClick={addGame}><FolderPlus /> {t("library.add")}</Button>
              </div>
            </>
          )}
        </Empty>
      ) : (
        [
          // the games most played on the lobby right now, then the favourites, then by genre
          {
            key: "popular" as SectionKey,
            games: data.games
              .filter((g) => (counts.get(g.id)?.others ?? 0) > 0) // someone else to play with
              .sort((a, b) => (counts.get(b.id)?.online ?? 0) - (counts.get(a.id)?.online ?? 0)),
          },
          { key: "favorites" as SectionKey, games: byTitle(favorites.map((id) => data.games.find((g) => g.id === id)).filter((g) => !!g)) },
          ...genreSections(data.games),
        ]
          .filter((s) => s.games.length > 0)
          .map((s) => (
            <section key={s.key}>
              <SectionHeading>{t(`library.sections.${s.key}`)}</SectionHeading>
              {sf6 ? (
                <CardRow>{s.games.map((g) => <GameCard key={g.id} game={g} />)}</CardRow>
              ) : (
                <div className={cn("grid gap-4 sm:grid-cols-2", menuHidden && "lg:grid-cols-3")}>{s.games.map((g) => <GameCard key={g.id} game={g} />)}</div>
              )}
            </section>
          ))
      )}
      {sf6 && <PageArrows />}
    </>
  );
}
