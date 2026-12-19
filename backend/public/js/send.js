// "Send all": the Upload Page's batch, one POST /api/photos per Photo
// (docs/api.md), one after another so the Frame gets them in the order picked.

/**
 * @typedef {object} ReadyPhoto
 * @property {string} key from newUploadKey, the same one for every try
 * @property {Uint8Array<ArrayBuffer>} landscape ready-to-draw Crop from prepareCrop
 * @property {Uint8Array<ArrayBuffer>} portrait ready-to-draw Crop from prepareCrop
 * @property {File} original the Photo as the phone handed it over
 * @property {string} [caption] this Photo's own Caption; left out, it gets the batch's
 *
 * @typedef {{ status: "sent", id: number }
 *   | { status: "failed", reason: string }
 *   | { status: "waiting" }} Outcome
 *
 * @typedef {(url: string, init: RequestInit) => Promise<Response>} Fetch
 * @typedef {(index: number, status: Outcome | { status: "sending" }) => void} OnProgress
 */

const MB = 1024 * 1024;
// The largest original the Worker takes (src/index.ts).
const MAX_ORIGINAL_MB = 10;

/**
 * What to tell the Family Member about a Photo the Worker would refuse for
 * its size, so they know before preparing and sending it.
 * @param {File} original
 * @returns {string | null} null when the size is fine
 */
export function sizeWarning(original) {
  if (original.size <= MAX_ORIGINAL_MB * MB) return null;
  const size = Math.ceil((original.size / MB) * 10) / 10; // up, so never "10 MB"
  return `This Photo is ${size} MB, and the limit is ${MAX_ORIGINAL_MB} MB. Remove it and choose a smaller one.`;
}

/**
 * Names a picked Photo for the Worker. When a reply gets lost, nobody here
 * knows whether the Photo arrived; sent again with the same key, it is stored
 * once. (Not crypto.randomUUID, which iOS 15.0 doesn't have.)
 * @returns {string} 32 hex digits
 */
export function newUploadKey() {
  return [...crypto.getRandomValues(new Uint8Array(16))].map((byte) => byte.toString(16).padStart(2, "0")).join("");
}

/**
 * @param {ReadyPhoto[]} photos
 * @param {{ from: string, password: string, caption: string, fetch?: Fetch, onProgress?: OnProgress }} options
 * @returns {Promise<{ outcomes: Outcome[], wrongPassword: boolean }>}
 */
export async function sendAll(photos, options) {
  const send = options.fetch ?? fetch;
  const progress = options.onProgress ?? (() => {});
  /** @type {Outcome[]} */
  const outcomes = photos.map(() => ({ status: "waiting" }));
  for (const [i, photo] of photos.entries()) {
    progress(i, { status: "sending" });
    const outcome = await sendOne(photo, options, send);
    // The rest would be refused too; they wait for the password to be entered again.
    if (outcome === "wrong password") {
      progress(i, outcomes[i]);
      return { outcomes, wrongPassword: true };
    }
    outcomes[i] = outcome;
    progress(i, outcome);
  }
  return { outcomes, wrongPassword: false };
}

/**
 * What a Family Member can expect once their Photos are sent: they are stored,
 * but the Frame has yet to fetch them. It draws one New Photo per check, and one
 * at each Slideshow change in between (wake_up.cpp), in the order they reached
 * the Worker, whoever sent them. During quiet hours it does neither (schedule.cpp).
 * @param {number} sent
 */
export function whatHappensNext(sent) {
  if (sent === 0) return "";
  if (sent === 1) {
    return "At its next check, or once quiet hours end, the Frame fetches the Photo you sent. If other New Photos are already waiting, they are shown first, usually one per check.";
  }
  return (
    "At its next check, or once quiet hours end, the Frame starts fetching the Photos you sent. It shows New Photos one at a time, usually one per check, oldest first. " +
    "If someone else is sending too, their Photos may appear in between."
  );
}

/**
 * @param {ReadyPhoto} photo
 * @param {{ from: string, password: string, caption: string }} options
 * @param {Fetch} send
 * @returns {Promise<Outcome | "wrong password">}
 */
async function sendOne(photo, options, send) {
  const form = new FormData();
  form.set("key", photo.key);
  form.set("from", options.from);
  form.set("caption", photo.caption ?? options.caption);
  form.set("landscape", new Blob([photo.landscape]));
  form.set("portrait", new Blob([photo.portrait]));
  form.set("original", photo.original);
  // The connection can drop while the reply is still arriving, too.
  try {
    const res = await send("/api/photos", {
      method: "POST",
      headers: { authorization: bearer(options.password) },
      body: form,
    });
    if (res.status === 401) return "wrong password";
    if (!res.ok) return { status: "failed", reason: await reasonFor(res) };
    const { id } = await res.json();
    return { status: "sent", id };
  } catch {
    return { status: "failed", reason: "No connection" };
  }
}

// Only a 400 carries the Worker's own short reason. Anything else may be one of
// Cloudflare's HTML error pages, which would fill the Photo's card.
/** @param {Response} res @returns {Promise<string>} */
export async function reasonFor(res) {
  if (res.status === 413) return "The Photo is too large";
  if (res.status === 429) return "Too many tries. Wait a minute";
  return (res.status === 400 && (await res.text())) || "Something went wrong";
}

// Percent-encoded (docs/api.md): a header can't carry "€" or an emoji, and
// drops spaces at its ends.
/** @param {string} password */
export const bearer = (password) => `Bearer ${encodeURIComponent(password)}`;

/**
 * Whether the Worker takes this family password, asked when it is typed in so
 * a mistake shows up before any Photo is picked. Frame Status is the cheapest
 * request behind the password. A Worker that doesn't answer in time counts as
 * no connection, so the page never waits forever. (Uploads get no such limit:
 * a large original on a slow phone connection may rightly take minutes.)
 * @param {string} password
 * @param {Fetch} [send]
 * @param {{ timeoutMs?: number }} [options]
 * @returns {Promise<"right" | "wrong" | "too many tries" | "no connection">}
 */
export async function checkPassword(password, send = fetch, { timeoutMs = 15_000 } = {}) {
  // Not AbortSignal.timeout, which iOS 15 doesn't have.
  const giveUp = new AbortController();
  const timer = setTimeout(() => giveUp.abort(), timeoutMs);
  try {
    const res = await send("/api/frame-status", {
      method: "GET",
      headers: { authorization: bearer(password) },
      signal: giveUp.signal,
    });
    if (res.status === 401) return "wrong";
    if (res.status === 429) return "too many tries";
    return res.ok ? "right" : "no connection";
  } catch {
    return "no connection";
  } finally {
    clearTimeout(timer);
  }
}
