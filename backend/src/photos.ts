// Photos live in R2 as three objects under photos/<id>/: the two ready-to-draw
// Crops and the original. The name and Caption sit on the original as custom
// metadata, so one list call returns every Photo with its details.
//
// Every try at an upload stores its Crops under a name of its own, and the
// original says which Crops are the Photo's. So writing the original switches
// the whole Photo at once, and a try that fails before that changes nothing.

// Same as crop_format::kBytes in the firmware: 800 × 480 pixels, 4 bits each.
export const CROP_BYTES = 192_000;

export type Orientation = "landscape" | "portrait";

export interface PhotoInfo {
  id: number;
  from: string;
  caption: string;
}

export interface NewPhoto {
  key?: string; // the upload key: the same one again means the same Photo again
  from: string;
  caption: string;
  landscape: ArrayBuffer;
  portrait: ArrayBuffer;
  original: Blob | ArrayBuffer;
  originalType: string;
}

const COUNTER_KEY = "next-photo-id";

const DAY = 24 * 60 * 60 * 1000;
const TRASH_DAYS = 30; // the Upload Page counts down the same days (album.js)
const olderThan = (days: number, now: number) => (obj: R2Object) => now - obj.uploaded.getTime() > days * DAY;
// What the clean-up may remove at any moment: nothing may use it any more, or
// it could be removed just after a restore or a retry brought it back.
const isExpired = (obj: R2Object) => olderThan(TRASH_DAYS, Date.now())(obj);

// Zero-padded so R2's lexical order is also upload order.
const folder = (id: number) => `photos/${String(id).padStart(10, "0")}`;
const originalKey = (id: number) => `${folder(id)}/original`;
const ORIENTATIONS = ["landscape", "portrait"] as const;

// Photos from before Crops had a name have them right in their folder.
const cropsOf = (original: R2Object) => original.customMetadata?.crops ?? "";
const cropKey = (id: number, crops: string, orientation: Orientation) =>
  [folder(id), crops, orientation].filter(Boolean).join("/");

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

// The id for an upload. A reply can get lost and an upload can fail partway,
// so the id is remembered under the upload key before anything is stored: a
// retry writes over the first try instead of adding a second Photo.
async function idForUpload(bucket: R2Bucket, key: string | undefined, pacing: Pacing): Promise<number> {
  if (key === undefined) return takeNextId(bucket, pacing);
  const uploadKey = `uploads/${key}`;
  const known = await bucket.get(uploadKey);
  if (known && !isExpired(known)) return Number(await known.text());
  const id = await takeNextId(bucket, pacing);
  const written = await bucket.put(uploadKey, String(id), {
    onlyIf: known ? { etagMatches: known.etag } : { etagDoesNotMatch: "*" },
  });
  if (written) return id;
  // The other try got there first; ids may have gaps, so ours is just skipped.
  const other = await bucket.get(uploadKey);
  return other ? Number(await other.text()) : id;
}

export async function addPhoto(
  bucket: R2Bucket,
  photo: NewPhoto,
  pacing: Pacing = realTime,
): Promise<number> {
  const id = await idForUpload(bucket, photo.key, pacing);
  const crops = crypto.randomUUID();
  for (const orientation of ORIENTATIONS) await bucket.put(cropKey(id, crops, orientation), photo[orientation]);
  // The original goes last: it carries the details, so a Photo only appears
  // in the list once both Crops are stored.
  await bucket.put(originalKey(id), photo.original, {
    httpMetadata: { contentType: photo.originalType },
    customMetadata: { from: photo.from, caption: photo.caption, crops },
  });
  // Sending a Photo again after it was deleted means it is wanted after all.
  if (photo.key !== undefined) await bucket.delete(trashKey(id));
  return id;
}

async function listAll(bucket: R2Bucket, prefix: string): Promise<R2Object[]> {
  const objects: R2Object[] = [];
  let cursor: string | undefined;
  do {
    const page = await bucket.list({ prefix, cursor, include: ["customMetadata"] });
    objects.push(...page.objects);
    cursor = page.truncated ? page.cursor : undefined;
  } while (cursor);
  return objects;
}

const unixSeconds = (date: Date) => Math.floor(date.getTime() / 1000);

// A deleted Photo stays where it is and gets an empty marker, trash/<id>:
// R2 can't move objects, and one write can't fail halfway.
const TRASH = "trash/";
const trashKey = (id: number) => TRASH + String(id).padStart(10, "0");

export interface AlbumPhoto extends PhotoInfo {
  sent: number; // Unix seconds
  version: string; // another one whenever the Crops may have changed
}
export interface TrashedPhoto extends AlbumPhoto {
  deleted: number; // Unix seconds
}

// Every Photo with its details, and those in the trash; both oldest first.
export async function loadAlbum(bucket: R2Bucket): Promise<{ photos: AlbumPhoto[]; trash: TrashedPhoto[] }> {
  const [objects, markers] = await Promise.all([listAll(bucket, "photos/"), listAll(bucket, TRASH)]);
  const deletedAt = new Map(markers.map((marker) => [marker.key, marker]));
  const photos: AlbumPhoto[] = [];
  const trash: TrashedPhoto[] = [];
  for (const obj of objects) {
    const match = /^photos\/(\d+)\/original$/.exec(obj.key);
    if (!match) continue;
    const photo = {
      id: Number(match[1]),
      from: obj.customMetadata?.from ?? "",
      caption: obj.customMetadata?.caption ?? "",
      sent: unixSeconds(obj.uploaded),
      version: cropsOf(obj),
    };
    const deleted = deletedAt.get(trashKey(photo.id));
    if (deleted === undefined) photos.push(photo);
    else if (!isExpired(deleted)) trash.push({ ...photo, deleted: unixSeconds(deleted.uploaded) });
  }
  const oldestFirst = (a: PhotoInfo, b: PhotoInfo) => a.id - b.id;
  return { photos: photos.sort(oldestFirst), trash: trash.sort(oldestFirst) };
}

// Every Photo the Frame may show, oldest first.
export async function listPhotos(bucket: R2Bucket): Promise<Omit<AlbumPhoto, "sent">[]> {
  const { photos } = await loadAlbum(bucket);
  return photos.map(({ id, from, caption, version }) => ({ id, from, caption, version }));
}

const exists = async (bucket: R2Bucket, id: number) => (await bucket.head(originalKey(id))) !== null;

// Both return false when there is no such Photo, or no longer. Doing either twice is fine;
// a second delete keeps the first one's date.
export async function deletePhoto(bucket: R2Bucket, id: number): Promise<boolean> {
  if (!(await exists(bucket, id))) return false;
  await bucket.put(trashKey(id), "", { onlyIf: { etagDoesNotMatch: "*" } });
  return true;
}

export async function restorePhoto(bucket: R2Bucket, id: number): Promise<boolean> {
  const marker = await bucket.head(trashKey(id));
  if ((marker && isExpired(marker)) || !(await exists(bucket, id))) return false;
  await bucket.delete(trashKey(id));
  return true;
}

export async function getCrop(
  bucket: R2Bucket,
  id: number,
  orientation: Orientation,
): Promise<ReadableStream | null> {
  const original = await bucket.head(originalKey(id));
  if (!original) return null;
  const obj = await bucket.get(cropKey(id, cropsOf(original), orientation));
  return obj?.body ?? null;
}

const DELETE_AT_ONCE = 1000; // R2's limit for one call

async function deleteAll(bucket: R2Bucket, keys: string[]): Promise<void> {
  for (let i = 0; i < keys.length; i += DELETE_AT_ONCE) await bucket.delete(keys.slice(i, i + DELETE_AT_ONCE));
}

// Run once a day. Removes Photos that have been in the trash for 30 days, the
// Crops that no original names (an upload that failed partway, or Crops that a
// retry replaced), and upload keys too old to be retried.
export async function cleanUp(bucket: R2Bucket, now: number): Promise<void> {
  const [objects, markers, uploads] = await Promise.all([
    listAll(bucket, "photos/"),
    listAll(bucket, TRASH),
    listAll(bucket, "uploads/"),
  ]);
  const expired = markers.filter(olderThan(TRASH_DAYS, now)).map((marker) => marker.key);
  const expiredIds = new Set(expired.map((key) => key.slice(TRASH.length)));

  const inUse = new Set<string>();
  for (const obj of objects) {
    const id = Number(obj.key.split("/")[1]);
    if (obj.key !== originalKey(id)) continue;
    inUse.add(obj.key);
    for (const orientation of ORIENTATIONS) inUse.add(cropKey(id, cropsOf(obj), orientation));
  }
  // A day, so an upload still running is left alone.
  const isLeftOver = olderThan(1, now);
  const doomed = objects.filter((obj) => expiredIds.has(obj.key.split("/")[1]) || (!inUse.has(obj.key) && isLeftOver(obj)));
  await deleteAll(bucket, doomed.map((obj) => obj.key));
  // Only now: without its marker, a Photo that is still there would come back.
  await deleteAll(bucket, expired);
  await deleteAll(bucket, uploads.filter(olderThan(TRASH_DAYS, now)).map((upload) => upload.key));
}
