// Turns a picked file into upright pixels small enough for a phone to hold.
// Browser-only (canvas), so it is checked by hand on real phones rather than
// in the node tests.

// The working copy's longest side. Plenty for an 800 × 480 Crop zoomed in up
// to MAX_ZOOM (crop-box.js), and far below iOS's canvas limit, which a 48 MP
// iPhone Photo would exceed.
const WORKING_SIDE = 2000;

/**
 * Decodes with the browser, which also applies the EXIF rotation; if the
 * browser can't (HEIC outside Safari), with libheif instead.
 * @param {File} file
 * @returns {Promise<ImageData>} at most WORKING_SIDE on its longest side
 * @throws when neither can read the file
 */
export async function decodePhoto(file) {
  const source = await decodeNatively(file).catch(() => decodeHeic(file));
  const { width, height } = fit(source.width, source.height);
  const canvas = document.createElement("canvas");
  canvas.width = width;
  canvas.height = height;
  const context = /** @type {CanvasRenderingContext2D} */ (canvas.getContext("2d", { willReadFrequently: true }));
  context.imageSmoothingQuality = "high";
  context.drawImage(source, 0, 0, width, height);
  if ("close" in source) source.close();
  const pixels = context.getImageData(0, 0, width, height);
  // iOS holds a canvas's memory until it is shrunk; a batch makes many.
  canvas.width = canvas.height = 0;
  return pixels;
}

/** @param {File} file @returns {Promise<HTMLImageElement>} */
async function decodeNatively(file) {
  const url = URL.createObjectURL(file);
  try {
    const img = new Image();
    img.src = url;
    await img.decode();
    return img;
  } finally {
    URL.revokeObjectURL(url);
  }
}

/** @param {File} file @returns {Promise<ImageBitmap>} */
async function decodeHeic(file) {
  const { heicTo, isHeic } = await import("../vendor/heic-to/heic-to.js");
  if (!(await isHeic(file))) throw new Error(`Can't read ${file.name}`);
  return heicTo({ blob: file, type: "bitmap" });
}

/** @param {number} width @param {number} height */
function fit(width, height) {
  const scale = Math.min(1, WORKING_SIDE / Math.max(width, height));
  return { width: Math.round(width * scale), height: Math.round(height * scale) };
}
