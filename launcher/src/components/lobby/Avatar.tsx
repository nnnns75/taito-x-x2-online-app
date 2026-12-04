import { useLobby } from "@/stores";
import { cn } from "@/lib";

/** A player's avatar (or their initial), with an optional presence light. */
export function Avatar({ pseudo, hash, size = 40, status, className }: { pseudo: string; hash: string | null | undefined; size?: number; status?: "online" | "match"; className?: string }) {
  const url = useLobby((s) => (hash ? s.avatars[hash] : undefined)) ?? useLobby.getState().avatarOf(hash, pseudo);
  return (
    <span className={cn("relative inline-block shrink-0", className)} style={{ width: size, height: size }}>
      {url ? (
        <img src={url} alt="" className="size-full rounded-lg object-cover" />
      ) : (
        <span className="flex size-full items-center justify-center rounded-lg bg-muted font-display font-bold text-muted-foreground" style={{ fontSize: size * 0.45 }}>
          {pseudo.slice(0, 1).toUpperCase()}
        </span>
      )}
      {status && (
        <span className={cn("absolute -bottom-0.5 -right-0.5 block size-3 rounded-full ring-2 ring-background", status === "online" ? "bg-lime" : "bg-amber")} />
      )}
    </span>
  );
}
