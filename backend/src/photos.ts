// Photos live in R2 as three objects under photos/<id>/: the two ready-to-draw
// Crops and the original. The name and Caption sit on the original as custom
// metadata, so one list call returns every Photo with its details.

// Same as crop_format::kBytes in the firmware: 800 × 480 pixels, 4 bits each.
export const CROP_BYTES = 192_000;

export type Orientation = "landscape" | "portrait";

export interface PhotoInfo {
  id: number;
  from: string;
  caption: string;
}

export interface NewPhoto {
  from: string;
  caption: string;
  landscape: ArrayBuffer;
  portrait: ArrayBuffer;
  original: Blob | ArrayBuffer;
  originalType: string;
}

const COUNTER_KEY = "next-photo-id";

function photoKey(id: number, part: Orientation | "original") {
  // Zero-padded so R2's lexical order is also upload order.
  return `photos/${String(id).padStart(10, "0")}/${part}`;
}

export interface Pacing {
  wait: (ms: number) => Promise<void>;
}
const realTime: Pacing = { wait: (ms) => new Promise((resolve) => setTimeout(resolve, ms)) };

// R2 takes about one write per second to the same key and throws above that,
// which a quick batch can reach. A few waits cover it; more means R2 is down.
const COUNTER_TRIES = 5;

// Hands out 1, 2, 3, … even when two Family Members send at the same moment:
// the counter only advances if nobody else advanced it since we read it.
// The Frame stores ids as uint32 and treats a higher id as a newer Photo.
async function takeNextId(bucket: R2Bucket, pacing: Pacing): Promise<number> {
  for (let tries = 1; ; ) {
    const current = await bucket.get(COUNTER_KEY);
    const id = current ? Number(await current.text()) : 1;
    let written;
    try {
      written = await bucket.put(COUNTER_KEY, String(id + 1), {
        onlyIf: current ? { etagMatches: current.etag } : { etagDoesNotMatch: "*" },
      });
    } catch (error) {
      if (tries >= COUNTER_TRIES) throw error;
      await pacing.wait(1000 * tries++);
      continue;
    }
    if (written) return id;
  }
}

export async function addPhoto(
  bucket: R2Bucket,
  photo: NewPhoto,
  pacing: Pacing = realTime,
): Promise<number> {
  const id = await takeNextId(bucket, pacing);
  await bucket.put(photoKey(id, "landscape"), photo.landscape);
  await bucket.put(photoKey(id, "portrait"), photo.portrait);
  // The original goes last: it carries the details, so a Photo only appears
  // in the list once both Crops are stored.
  await bucket.put(photoKey(id, "original"), photo.original, {
    httpMetadata: { contentType: photo.originalType },
    customMetadata: { from: photo.from, caption: photo.caption },
  });
  return id;
}

// Every Photo, oldest first.
export async function listPhotos(bucket: R2Bucket): Promise<PhotoInfo[]> {
  const photos: PhotoInfo[] = [];
  let cursor: string | undefined;
  do {
    const page = await bucket.list({ prefix: "photos/", cursor, include: ["customMetadata"] });
    for (const obj of page.objects) {
      const match = /^photos\/(\d+)\/original$/.exec(obj.key);
      if (!match) continue;
      photos.push({
        id: Number(match[1]),
        from: obj.customMetadata?.from ?? "",
        caption: obj.customMetadata?.caption ?? "",
      });
    }
    cursor = page.truncated ? page.cursor : undefined;
  } while (cursor);
  return photos.sort((a, b) => a.id - b.id);
}

export async function getCrop(
  bucket: R2Bucket,
  id: number,
  orientation: Orientation,
): Promise<ReadableStream | null> {
  const obj = await bucket.get(photoKey(id, orientation));
  return obj?.body ?? null;
}
