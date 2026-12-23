// All Photos, the trash and the Frame Status: what the Upload Page asks the
// Worker (docs/api.md), and how it words the answers.

import { bearer, reasonFor } from "./send.js";

/**
 * @typedef {{ id: number, from: string, caption: string, sent: number, version: string }} Photo times are Unix seconds
 * @typedef {Photo & { deleted: number }} TrashedPhoto
 * @typedef {{ power: "mains" | "battery", showing: number | null, lastCheckIn: number }} FrameStatus
 *
 * @typedef {{ status: "wrong password" } | { status: "failed", reason: string }} Refusal
 * @typedef {import("./send.js").Fetch} Fetch
 */

/**
 * @param {string} method @param {string} path @param {string} password @param {Fetch} send @param {AbortSignal} [signal]
 * @returns {Promise<{ status: "ok", res: Response } | Refusal>}
 */
async function ask(method, path, password, send, signal) {
  const res = await send(path, { method, headers: { authorization: bearer(password) }, signal });
  if (res.ok) return { status: "ok", res };
  if (res.status === 401) return { status: "wrong password" };
  if (res.status === 404) return { status: "failed", reason: "Dieses Foto ist nicht mehr da" };
  return { status: "failed", reason: reasonFor(res) };
}

// The connection can drop before the answer or in the middle of it.
/** @template T @param {() => Promise<T>} request @returns {Promise<T | Refusal>} */
async function orNoConnection(request) {
  try {
    return await request();
  } catch {
    return { status: "failed", reason: "Keine Verbindung" };
  }
}

/**
 * Everything All Photos shows; both lists newest first. `frame` is what the
 * Frame reported, `of` which Frame it is.
 * @param {string} password @param {Fetch} [send]
 * @returns {Promise<{ status: "ok", photos: Photo[], trash: TrashedPhoto[], frame: FrameStatus | null, of: import("./identity.js").FrameName } | Refusal>}
 */
export function loadAlbum(password, send = fetch) {
  return orNoConnection(async () => {
    const [album, frame] = await Promise.all([
      ask("GET", "/api/photos", password, send),
      ask("GET", "/api/frame-status", password, send),
    ]);
    if (album.status !== "ok") return album;
    if (frame.status !== "ok") return frame;
    const { photos, trash } = await album.res.json();
    const { frame: of, status } = await frame.res.json();
    return { status: /** @type {const} */ ("ok"), photos, trash, frame: status, of };
  });
}

/**
 * The landscape Crop, as the Frame draws it (previewCrop turns it into pixels).
 * The version is there for the phone's cache: other Crops, another address.
 * @param {Pick<Photo, "id" | "version">} photo @param {string} password @param {Fetch} [send]
 * @returns {Promise<{ status: "ok", bytes: Uint8Array } | Refusal>}
 */
export function loadCrop({ id, version }, password, send = fetch) {
  return orNoConnection(async () => {
    const answer = await ask("GET", `/api/photos/${id}/landscape?v=${encodeURIComponent(version)}`, password, send);
    if (answer.status !== "ok") return answer;
    return { status: /** @type {const} */ ("ok"), bytes: new Uint8Array(await answer.res.arrayBuffer()) };
  });
}

/**
 * Loads each preview once, and again when the Photo has other Crops.
 * @param {(photo: Photo) => Promise<{ status: "ok", bytes: Uint8Array } | Refusal>} load
 * @param {(id: number, preview: { status: "loading" } | { status: "ok", bytes: Uint8Array } | Refusal) => void} onChange
 */
export function previewLoader(load, onChange) {
  /** The Photos whose preview is there, loading or failed, by id. @type {Map<number, Photo>} */
  const asked = new Map();

  /** @param {Photo} photo */
  async function show(photo) {
    if (asked.get(photo.id)?.version === photo.version) return;
    asked.set(photo.id, photo);
    onChange(photo.id, { status: "loading" });
    const answer = await load(photo);
    if (asked.get(photo.id) !== photo) return; // a newer version is on its way
    // The page asks for the new password; after that, the next show tries again.
    if (answer.status === "wrong password") asked.delete(photo.id);
    onChange(photo.id, answer);
  }

  return {
    show,
    /** After a failure. @param {number} id */
    async retry(id) {
      const photo = asked.get(id);
      asked.delete(id);
      if (photo) await show(photo);
    },
  };
}

/**
 * A Worker that doesn't answer in time counts as no connection (as in
 * checkPassword): no other Frame can be shown until the answer is there.
 * @param {string} method @param {string} path @param {string} password @param {Fetch} send @param {{ timeoutMs?: number }} [options]
 * @returns {Promise<{ status: "ok" } | Refusal>}
 */
async function change(method, path, password, send, { timeoutMs = 15_000 } = {}) {
  const giveUp = new AbortController();
  const timer = setTimeout(() => giveUp.abort(), timeoutMs);
  const answer = await orNoConnection(() => ask(method, path, password, send, giveUp.signal));
  clearTimeout(timer);
  return answer.status === "ok" ? { status: "ok" } : answer;
}

/** Moves the Photo to the trash. @param {number} id @param {string} password @param {Fetch} [send] @param {{ timeoutMs?: number }} [options] */
export const deletePhoto = (id, password, send = fetch, options) => change("DELETE", `/api/photos/${id}`, password, send, options);

/** Takes the Photo out of the trash. @param {number} id @param {string} password @param {Fetch} [send] @param {{ timeoutMs?: number }} [options] */
export const restorePhoto = (id, password, send = fetch, options) =>
  change("POST", `/api/photos/${id}/restore`, password, send, options);

/**
 * Once a Photo is deleted or restored. A Photo sent to two Frames is two Photos,
 * so on a phone with several it says which one it was.
 * @param {"delete" | "restore"} action @param {string} [name] the Frame's, when the phone knows several
 */
export function changedText(action, name) {
  if (action === "delete") {
    return `${name ? `Nur auf „${name}“ gelöscht` : "Gelöscht"}. Unter „Zuletzt gelöscht“ kannst du es 30 Tage lang wiederherstellen.`;
  }
  return `${name ? `Auf „${name}“ wiederhergestellt` : "Wiederhergestellt"}. Es ist wieder unter „Alle Fotos“ und kommt wieder in die Diashow.`;
}

/**
 * "Der Rahmen hat sich vor 12 Min. gemeldet · am Stromnetz · zeigt: Weihnachten zu Hause"
 * @param {FrameStatus | null} frame
 * @param {{ photos: Photo[], trash: Photo[] }} album where the Photo it shows is looked up
 * @param {number} now Unix seconds
 * @param {string | null} [name] the Frame's, once the phone knows it
 */
export function frameStatusLine(frame, album, now, name) {
  const who = name ? `Der Rahmen „${name}“` : "Der Rahmen";
  if (!frame) return `${who} hat sich noch nicht gemeldet`;
  const parts = [
    `${who} hat sich ${ago(now - frame.lastCheckIn)} gemeldet`,
    frame.power === "mains" ? "am Stromnetz" : "mit Akku",
  ];
  // A deleted Photo stays on the Frame until its next redraw.
  const photo = [...album.photos, ...album.trash].find(({ id }) => id === frame.showing);
  // Sent after the last check-in, it can't be on the Frame yet: a Frame used for
  // testing may still report another Photo with this id.
  if (photo && photo.sent <= frame.lastCheckIn) parts.push(`zeigt: ${photo.caption || `ein Foto von ${photo.from}`}`);
  return parts.join(" · ");
}

/** @param {number} seconds */
function ago(seconds) {
  const minutes = Math.floor(seconds / 60);
  const hours = Math.floor(minutes / 60);
  const days = Math.floor(hours / 24);
  if (minutes < 1) return "gerade eben";
  if (hours < 1) return `vor ${minutes} Min.`;
  if (days < 1) return `vor ${hours} ${hours === 1 ? "Stunde" : "Stunden"}`;
  return `vor ${days} ${days === 1 ? "Tag" : "Tagen"}`;
}

const TRASH_DAYS = 30; // the Worker's clean-up (src/photos.ts)

/** @param {{ deleted: number }} photo @param {number} now Unix seconds */
export function trashLine(photo, now) {
  const age = Math.max(0, now - photo.deleted); // the phone's clock may be behind
  const days = Math.ceil(TRASH_DAYS - age / 86_400);
  return days < 1 ? "heute endgültig gelöscht" : `in ${days} ${days === 1 ? "Tag" : "Tagen"} endgültig gelöscht`;
}

/** The day on this phone: "24. Dez. 2026". @param {number} seconds Unix seconds */
export function sentOn(seconds) {
  return new Date(seconds * 1000).toLocaleDateString("de-DE", { day: "numeric", month: "short", year: "numeric" });
}

/**
 * What a screen reader says for a card's button. The date is always in it,
 * because one shared Caption gives many cards the same words.
 * @param {Pick<Photo, "from" | "caption">} photo
 * @param {string} sentOnText what sentOn gave for it
 * @param {"delete" | "restore"} action
 */
export function changeLabel(photo, sentOnText, action) {
  const name = photo.caption ? `„${photo.caption}“` : `Foto von ${photo.from}`;
  return `${name} vom ${sentOnText} ${action === "delete" ? "löschen" : "wiederherstellen"}`;
}
