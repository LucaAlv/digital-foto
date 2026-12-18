// The Caption Strip as the Frame draws it over the bottom of a Crop, for the
// previews: it hides that part of the Photo. The Frame's own version is
// caption_strip.cpp in the firmware; keep the height, margin and text the same.

/** Rows of the Crop the strip covers, in either Orientation. */
export const STRIP_HEIGHT = 56;
const MARGIN = 16;
// The Frame's size. Its font isn't loaded here, so a long text may be cut a
// character or two earlier or later than on the Frame.
const FONT = "bold 34px system-ui, sans-serif";

// What the Frame's font lacks, above all emoji, is left out.
const NOT_DRAWABLE =
  /[^\u0020-\u007e\u00a0-\u017f\u0218-\u021b\u2013\u2014\u2018\u2019\u201a\u201c-\u201e\u2026\u20ac]/g;

/**
 * In German, like everything the Frame writes.
 * @param {string} from @param {string} caption
 */
export function stripText(from, caption) {
  const name = from.replace(NOT_DRAWABLE, "").trim();
  const text = caption.replace(NOT_DRAWABLE, "").trim();
  if (!name) return text;
  return `Von ${name}${text && ` · ${text}`}`;
}

/**
 * Paints the strip over the bottom of a preview the size of the Crop.
 * @param {CanvasRenderingContext2D} context @param {string} from @param {string} caption
 */
export function drawStrip(context, from, caption) {
  const { width, height } = context.canvas;
  const top = height - STRIP_HEIGHT;
  context.fillStyle = "#fff";
  context.fillRect(0, top, width, STRIP_HEIGHT);
  context.fillStyle = "#000";
  context.font = FONT;
  context.textBaseline = "middle";
  context.fillText(fit(context, stripText(from, caption), width - 2 * MARGIN), MARGIN, top + STRIP_HEIGHT / 2);
}

/** The text, ended with "…" if it is too wide. @param {CanvasRenderingContext2D} context @param {string} text @param {number} maxWidth */
function fit(context, text, maxWidth) {
  if (context.measureText(text).width <= maxWidth) return text;
  let end = text.length;
  while (end > 0 && context.measureText(`${text.slice(0, end)}…`).width > maxWidth) end--;
  return `${text.slice(0, end).trimEnd()}…`;
}
