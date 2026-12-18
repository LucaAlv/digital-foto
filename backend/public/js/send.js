// "Send all": the Upload Page's batch, one POST /api/photos per Photo
// (docs/api.md), one after another so the Frame gets them in the order picked.

/**
 * @typedef {object} ReadyPhoto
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
 * @param {ReadyPhoto} photo
 * @param {{ from: string, password: string, caption: string }} options
 * @param {Fetch} send
 * @returns {Promise<Outcome | "wrong password">}
 */
async function sendOne(photo, options, send) {
  const form = new FormData();
  form.set("from", options.from);
  form.set("caption", photo.caption ?? options.caption);
  form.set("landscape", new Blob([photo.landscape]));
  form.set("portrait", new Blob([photo.portrait]));
  form.set("original", photo.original);
  // The connection can drop while the reply is still arriving, too.
  try {
    const res = await send("/api/photos", {
      method: "POST",
      headers: { authorization: `Bearer ${options.password}` },
      body: form,
    });
    if (res.status === 401) return "wrong password";
    if (!res.ok) return { status: "failed", reason: await res.text() };
    const { id } = await res.json();
    return { status: "sent", id };
  } catch {
    return { status: "failed", reason: "No connection" };
  }
}

/**
 * Whether the Worker takes this family password, asked when it is typed in so
 * a mistake shows up before any Photo is picked. Frame Status is the cheapest
 * request behind the password. A Worker that doesn't answer in time counts as
 * no connection, so the page never waits forever. (Uploads get no such limit:
 * a large original on a slow phone connection may rightly take minutes.)
 * @param {string} password
 * @param {Fetch} [send]
 * @param {{ timeoutMs?: number }} [options]
 * @returns {Promise<"right" | "wrong" | "no connection">}
 */
export async function checkPassword(password, send = fetch, { timeoutMs = 15_000 } = {}) {
  try {
    const res = await send("/api/frame-status", {
      method: "GET",
      headers: { authorization: `Bearer ${password}` },
      signal: AbortSignal.timeout(timeoutMs),
    });
    if (res.status === 401) return "wrong";
    return res.ok ? "right" : "no connection";
  } catch {
    return "no connection";
  }
}
