/** Avatars: any picture the player picks, cropped to a centred square in the launcher. */
export const AVATAR_MAX = 48 * 1024;
export const TOO_BIG = "Image trop lourde (48 Ko maximum)";
export const BAD_IMAGE = "Image invalide (PNG, WebP ou JPEG)";

async function bitmap(src: Blob | string): Promise<ImageBitmap> {
  const blob = typeof src === "string" ? await (await fetch(src)).blob() : src;
  try {
    return await createImageBitmap(blob);
  } catch {
    throw new Error(BAD_IMAGE);
  }
}

function square(img: ImageBitmap, size: number): HTMLCanvasElement {
  const c = document.createElement("canvas");
  c.width = c.height = size;
  const side = Math.min(img.width, img.height);
  const ctx = c.getContext("2d")!;
  ctx.imageSmoothingQuality = "high";
  ctx.drawImage(img, (img.width - side) / 2, (img.height - side) / 2, side, side, 0, 0, size, size);
  return c;
}

const bytes = (dataUrl: string) => Math.floor(((dataUrl.length - dataUrl.indexOf(",") - 1) * 3) / 4);

/** 128 px WebP (or JPEG where WebP can't be written), refused over 48 KB. */
export async function toAvatarDataUrl(file: Blob): Promise<string> {
  if (file.size > 20 * 1024 * 1024) throw new Error(TOO_BIG);
  const c = square(await bitmap(file), 128);
  for (const [type, q] of [["image/webp", 0.85], ["image/jpeg", 0.85], ["image/jpeg", 0.6]] as const) {
    const url = c.toDataURL(type, q);
    if (url.startsWith(`data:${type}`) && bytes(url) <= AVATAR_MAX) return url;
  }
  throw new Error(TOO_BIG);
}

/** 64 × 64 RGBA for the in-game banner. */
export async function toRgba64(dataUrl: string): Promise<number[]> {
  const c = square(await bitmap(dataUrl), 64);
  return Array.from(c.getContext("2d")!.getImageData(0, 0, 64, 64).data);
}
