// Turns a Photo into a ready-to-draw Crop for the Frame's 6-colour panel
// (ADR 0002), and back into the preview a Family Member sees.

const WIDTH = 800;
const HEIGHT = 480;
const CROP_BYTES = (WIDTH * HEIGHT) / 2; // 4 bits per pixel

// The panel is always 800 × 480. A portrait Crop is turned clockwise onto it,
// so its top edge runs down the panel's right edge. This depends on how the
// case stands in portrait: if it stands the other way, flip this.
const PORTRAIT_CLOCKWISE = true;

// The panel's six inks: how they look on our panel, where its own white counts
// as 255 and its black as 0, and the code the Frame draws (both SPECS.md).
// To try out others on the panel: tools/palette_chart.
export const PALETTE = [
  { rgb: [255, 255, 255], code: 0x0 }, // white
  { rgb: [37, 139, 94], code: 0x2 }, // green
  { rgb: [222, 0, 0], code: 0x6 }, // red
  { rgb: [255, 253, 0], code: 0xb }, // yellow
  { rgb: [0, 92, 212], code: 0xd }, // blue
  { rgb: [0, 0, 0], code: 0xf }, // black
];

// How dots of different inks mix to the eye: 1 would average their sRGB numbers,
// 2.2 the light they stand for. On our panel it is in between.
const MIXING_GAMMA = 1.9;

/**
 * @typedef {{ width: number, height: number, data: Uint8ClampedArray }} Pixels RGBA, like ImageData
 * @typedef {{ x: number, y: number, width: number, height: number }} CropBox in the Photo's pixels
 * @typedef {"landscape" | "portrait"} Orientation
 * @typedef {{ rgb: number[], code: number }} Ink how a panel colour looks (0 to 255), and its code
 */

/**
 * @param {Pixels} photo
 * @param {CropBox} box
 * @param {Orientation} orientation
 * @param {{ palette?: Ink[], mixingGamma?: number }} [options] only for trying out other
 *   colours on the panel (tools/palette_chart); the Upload Page uses the defaults
 * @returns {Uint8Array<ArrayBuffer>} 192,000 bytes the Frame draws as they are
 */
export function prepareCrop(photo, box, orientation, { palette = PALETTE, mixingGamma = MIXING_GAMMA } = {}) {
  const portrait = orientation === "portrait";
  const levels = mixingLevels(mixingGamma);
  const inks = palette.map(({ rgb, code }) => ({ rgb: rgb.map((v) => levels[v]), code }));
  const [width, height] = portrait ? [HEIGHT, WIDTH] : [WIDTH, HEIGHT];
  const crop = resample(photo, box, width, height, levels);

  // The Crop laid out as the panel sees it.
  const rgb = new Float32Array(WIDTH * HEIGHT * 3);
  for (let y = 0; y < HEIGHT; y++) {
    for (let x = 0; x < WIDTH; x++) {
      const from = (portrait ? portraitIndex(x, y) : y * WIDTH + x) * 3;
      rgb.set(crop.subarray(from, from + 3), (y * WIDTH + x) * 3);
    }
  }

  // Floyd-Steinberg: each pixel takes the nearest panel colour and passes what
  // it got wrong on to the pixels not yet done (right 7/16, below-left 3/16,
  // below 5/16, below-right 1/16). Rows alternate direction so the error
  // doesn't drift into diagonal streaks.
  const bytes = new Uint8Array(CROP_BYTES);
  for (let y = 0; y < HEIGHT; y++) {
    const leftToRight = y % 2 === 0;
    const step = leftToRight ? 1 : -1;
    for (let n = 0; n < WIDTH; n++) {
      const x = leftToRight ? n : WIDTH - 1 - n;
      const i = (y * WIDTH + x) * 3;
      const r = clamp(rgb[i]), g = clamp(rgb[i + 1]), b = clamp(rgb[i + 2]);
      const colour = nearest(inks, r, g, b);
      const error = [r - colour.rgb[0], g - colour.rgb[1], b - colour.rgb[2]];
      spread(rgb, x + step, y, error, 7 / 16);
      spread(rgb, x - step, y + 1, error, 3 / 16);
      spread(rgb, x, y + 1, error, 5 / 16);
      spread(rgb, x + step, y + 1, error, 1 / 16);

      // Rows from the top-left, two pixels per byte, the left one in the high nibble.
      bytes[(y * WIDTH + x) >> 1] |= x % 2 === 0 ? colour.code << 4 : colour.code;
    }
  }
  return bytes;
}

/**
 * How a Crop looks on the Frame from a few steps away, as pixels the browser can
 * draw. The dots are blended here: the browser would average their sRGB numbers
 * when it shrinks the preview, and show it much darker than the panel does.
 * @param {Uint8Array} bytes a Crop from prepareCrop
 * @param {Orientation} orientation
 * @returns {Pixels} 800 × 480 for landscape, 480 × 800 for portrait
 */
export function previewCrop(bytes, orientation) {
  const portrait = orientation === "portrait";
  const width = portrait ? HEIGHT : WIDTH;
  const height = portrait ? WIDTH : HEIGHT;
  const levels = mixingLevels(MIXING_GAMMA);
  // An unknown code is drawn black by the panel driver.
  const inks = Array.from({ length: 16 }, (_, code) => {
    const ink = PALETTE.find((colour) => colour.code === code);
    return ink ? ink.rgb.map((v) => levels[v]) : [0, 0, 0];
  });
  const dots = new Float32Array(width * height * 3);
  for (let y = 0; y < HEIGHT; y++) {
    for (let x = 0; x < WIDTH; x++) {
      const byte = bytes[(y * WIDTH + x) >> 1];
      const code = x % 2 === 0 ? byte >> 4 : byte & 0x0f;
      dots.set(inks[code], (portrait ? portraitIndex(x, y) : y * WIDTH + x) * 3);
    }
  }

  const blended = blend(blend(dots, width, height, 1, 0), width, height, 0, 1);
  const data = new Uint8ClampedArray(width * height * 4);
  for (let i = 0; i < width * height; i++) {
    for (let c = 0; c < 3; c++) data[i * 4 + c] = 255 * (blended[i * 3 + c] / 255) ** (1 / MIXING_GAMMA);
    data[i * 4 + 3] = 255;
  }
  return { width, height, data };
}

// Blends every pixel with its two neighbours on either side, along x or along y.
const WEIGHTS = [1, 4, 6, 4, 1].map((weight) => weight / 16);
/** @param {Float32Array} rgb @param {number} width @param {number} height @param {number} dx @param {number} dy */
function blend(rgb, width, height, dx, dy) {
  const out = new Float32Array(rgb.length);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const to = (y * width + x) * 3;
      for (let n = 0; n < WEIGHTS.length; n++) {
        // At the border the outermost pixel stands in for the missing ones.
        const px = Math.min(width - 1, Math.max(0, x + (n - 2) * dx));
        const py = Math.min(height - 1, Math.max(0, y + (n - 2) * dy));
        const from = (py * width + px) * 3;
        for (let c = 0; c < 3; c++) out[to + c] += rgb[from + c] * WEIGHTS[n];
      }
    }
  }
  return out;
}

// What to average each colour value as, from 0 to 255 again.
/** @param {number} gamma */
const mixingLevels = (gamma) => Float32Array.from({ length: 256 }, (_, v) => 255 * (v / 255) ** gamma);

/** @param {Float32Array} rgb @param {number} x @param {number} y @param {number[]} error @param {number} share */
function spread(rgb, x, y, error, share) {
  if (x < 0 || x >= WIDTH || y >= HEIGHT) return;
  const i = (y * WIDTH + x) * 3;
  rgb[i] += error[0] * share;
  rgb[i + 1] += error[1] * share;
  rgb[i + 2] += error[2] * share;
}

// Keeps the error from piling up where no mix of inks can reach the colour. Below
// 0 it must live on, or dark areas never pay back the green dots in them and turn
// green, and grass goes dull. The price: a vivid area darkens the top of a dark one
// below it. -255 looked better on the panel than -64, which darkens less. Above 255
// it must not live on, or vivid turquoise turns white.
/** @param {number} v */
const clamp = (v) => Math.min(255, Math.max(-255, v));

// Where panel pixel (x, y) comes from in the 480 × 800 portrait Crop.
/** @param {number} x @param {number} y */
function portraitIndex(x, y) {
  const [px, py] = PORTRAIT_CLOCKWISE ? [y, WIDTH - 1 - x] : [HEIGHT - 1 - y, x];
  return py * HEIGHT + px;
}

/**
 * Scales the box to width × height. Each new pixel is the average of the
 * Photo's pixels whose centres fall inside it, or the nearest one when the box
 * is smaller than the result.
 * @param {Pixels} photo @param {CropBox} box @param {number} width @param {number} height
 * @param {Float32Array} levels what to average each colour value as
 * @returns {Float32Array} RGB, 3 values per pixel
 */
function resample(photo, box, width, height, levels) {
  const out = new Float32Array(width * height * 3);
  const sx = box.width / width;
  const sy = box.height / height;
  for (let y = 0; y < height; y++) {
    const [y0, y1] = span(box.y + y * sy, box.y + (y + 1) * sy, photo.height);
    for (let x = 0; x < width; x++) {
      const [x0, x1] = span(box.x + x * sx, box.x + (x + 1) * sx, photo.width);
      let r = 0, g = 0, b = 0;
      for (let py = y0; py < y1; py++) {
        for (let px = x0; px < x1; px++) {
          const i = (py * photo.width + px) * 4;
          r += levels[photo.data[i]];
          g += levels[photo.data[i + 1]];
          b += levels[photo.data[i + 2]];
        }
      }
      const n = (x1 - x0) * (y1 - y0);
      const o = (y * width + x) * 3;
      out[o] = r / n;
      out[o + 1] = g / n;
      out[o + 2] = b / n;
    }
  }
  return out;
}

// The Photo's pixels (start inclusive, end exclusive) whose centres lie in
// [from, to); at least one, and never outside 0 … size.
/** @param {number} from @param {number} to @param {number} size @returns {[number, number]} */
function span(from, to, size) {
  let start = Math.ceil(from - 0.5);
  let end = Math.ceil(to - 0.5);
  if (end <= start) {
    start = Math.floor((from + to) / 2);
    end = start + 1;
  }
  start = Math.min(Math.max(start, 0), size - 1);
  end = Math.min(Math.max(end, start + 1), size);
  return [start, end];
}

/** @param {Ink[]} inks @param {number} r @param {number} g @param {number} b */
function nearest(inks, r, g, b) {
  let best = inks[0];
  let bestDistance = Infinity;
  for (const colour of inks) {
    const dr = r - colour.rgb[0];
    const dg = g - colour.rgb[1];
    const db = b - colour.rgb[2];
    const distance = dr * dr + dg * dg + db * db;
    if (distance < bestDistance) {
      best = colour;
      bestDistance = distance;
    }
  }
  return best;
}
