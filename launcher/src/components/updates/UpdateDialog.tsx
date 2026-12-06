import { useEffect, useState } from "react";
import { useTranslation } from "react-i18next";
import { Download, ExternalLink } from "lucide-react";
import Markdown from "react-markdown";
import { useMutation } from "@tanstack/react-query";
import { Button, Dialog, DialogClose, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui";
import { useOpenRelease } from "@/hooks";
import { api, listen, type ReleaseInfo, type UpdateProgress } from "@/lib";

// Release notes are text: no raw HTML, remote images or links that open inside the launcher.
const ELEMENTS = ["p", "h1", "h2", "h3", "h4", "h5", "h6", "ul", "ol", "li", "strong", "em", "code", "pre", "blockquote", "hr", "br"];

type Props = { release: ReleaseInfo; open: boolean; onOpenChange: (open: boolean) => void };

const mb = (n?: number) => ((n ?? 0) / (1024 * 1024)).toFixed(0);

/** A release's notes; « Installer et redémarrer » (the launcher downloads and installs it), or its page. */
export function UpdateDialog({ release, open, onOpenChange }: Props) {
  const { t } = useTranslation();
  const openRelease = useOpenRelease();
  const [step, setStep] = useState<UpdateProgress | null>(null);
  const install = useMutation({ mutationFn: () => api.installUpdate(release.tag), onError: () => setStep(null) });
  useEffect(() => {
    let off: (() => void) | undefined;
    void listen<UpdateProgress>("update-progress", setStep).then((f) => (off = f));
    return () => off?.();
  }, []);
  const busy = install.isPending;
  const canInstall = release.newer && release.installable;
  const status = !step ? t("updates.preparing")
    : step.step === "download" ? t("updates.downloading", { done: mb(step.done), total: mb(step.total), pct: step.total ? Math.floor(((step.done ?? 0) * 100) / step.total) : 0 })
    : t(`updates.${step.step === "unpack" ? "unpacking" : step.step === "install" ? "installing" : "restarting"}`);
  return (
    <Dialog open={open} onOpenChange={(o) => !busy && onOpenChange(o)}>
      <DialogContent className="sm:max-w-xl">
        <DialogHeader className="pr-8">
          <DialogTitle>{t("updates.available", { version: release.version })}</DialogTitle>
          <DialogDescription>{t(canInstall ? "updates.installHint" : "updates.downloadHint")}</DialogDescription>
        </DialogHeader>
        <section aria-label={t("updates.notes")} tabIndex={0}
          className="max-h-[50vh] overflow-y-auto break-words text-sm leading-relaxed [&_p]:my-3 [&_h1]:my-3 [&_h1]:text-lg [&_h2]:my-3 [&_h2]:text-base [&_h3]:my-3 [&_h3]:font-semibold [&_ul]:my-3 [&_ul]:list-disc [&_ul]:pl-5 [&_ol]:my-3 [&_ol]:list-decimal [&_ol]:pl-5 [&_li]:my-1 [&_pre]:overflow-x-auto [&_pre]:rounded [&_pre]:bg-muted [&_pre]:p-3 [&_code]:font-mono [&_blockquote]:border-l-2 [&_blockquote]:pl-3">
          {release.notes.trim()
            ? <Markdown skipHtml allowedElements={ELEMENTS} unwrapDisallowed>{release.notes}</Markdown>
            : <p className="text-muted-foreground">{t("updates.noNotes")}</p>}
        </section>
        {busy && (
          <div role="status" className="space-y-2 text-sm">
            <div>{status}</div>
            {step?.step === "download" && step.total ? (
              <div className="h-2 overflow-hidden rounded bg-muted">
                <div className="h-full bg-primary transition-[width]" style={{ width: `${Math.min(100, ((step.done ?? 0) * 100) / step.total)}%` }} />
              </div>
            ) : null}
          </div>
        )}
        {install.isError && <p role="alert" className="text-sm text-destructive">{t("updates.installFailed", { error: String(install.error) })}</p>}
        <DialogFooter>
          <DialogClose disabled={busy} render={<Button variant="outline" />}>{t("updates.close")}</DialogClose>
          <Button variant={canInstall ? "outline" : "default"} disabled={openRelease.isPending || busy} onClick={() => openRelease.mutate(release.tag)}>
            <ExternalLink />{t("updates.viewRelease")}
          </Button>
          {canInstall && (
            <Button disabled={busy} onClick={() => { setStep(null); install.mutate(); }}>
              <Download />{t("updates.install")}
            </Button>
          )}
        </DialogFooter>
      </DialogContent>
    </Dialog>
  );
}
