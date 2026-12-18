// HEIC the browser can't read itself, decoded with the vendored heic-to. That
// is a 3.2 MB download, so it is loaded only when the first such Photo needs it.

/**
 * @typedef {object} Decoder what is used of heic-to
 * @property {(file: File) => Promise<boolean>} isHeic
 * @property {(args: { blob: Blob, type: "bitmap" }) => Promise<ImageBitmap>} heicTo
 */

/** The decoder didn't load: the connection's fault, not the Photo's. */
export class DecoderUnavailable extends Error {}

// Phones can kill the decoding worker for its memory without any error, and a
// download can stall; neither may hold up the rest of the batch forever.
const TOO_LONG_MS = 120_000;

let failedLoads = 0;

/**
 * @param {File} file
 * @param {{ load?: (failedLoads: number) => Promise<Decoder>, loadMs?: number, decodeMs?: number }} [options]
 * @returns {Promise<ImageBitmap>}
 * @throws {DecoderUnavailable} when trying again later may work
 */
export async function decodeHeic(file, { load = loadHeicTo, loadMs = TOO_LONG_MS, decodeMs = TOO_LONG_MS } = {}) {
  const decoder = await within(loadMs, load(failedLoads)).catch((cause) => {
    failedLoads++;
    throw new DecoderUnavailable("The HEIC decoder didn't load", { cause });
  });
  return within(decodeMs, decode(decoder, file));
}

/** @param {Decoder} decoder @param {File} file */
async function decode({ isHeic, heicTo }, file) {
  if (!(await isHeic(file))) throw new Error(`Can't read ${file.name}`);
  return heicTo({ blob: file, type: "bitmap" });
}

// Some browsers remember a failed import, so each new try uses a new address.
/** @param {number} failedLoads @returns {Promise<Decoder>} */
function loadHeicTo(failedLoads) {
  if (failedLoads === 0) return import("../vendor/heic-to/heic-to.js");
  return import(/* @vite-ignore */ `../vendor/heic-to/heic-to.js?retry=${failedLoads}`);
}

/** @template T @param {number} ms @param {Promise<T>} work @returns {Promise<T>} */
function within(ms, work) {
  /** @type {ReturnType<typeof setTimeout>} */
  let timer;
  /** @type {Promise<never>} */
  const late = new Promise((_, reject) => {
    timer = setTimeout(() => reject(new Error("Took too long")), ms);
  });
  return Promise.race([work, late]).finally(() => clearTimeout(timer));
}
