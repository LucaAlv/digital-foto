// Makes test charts to tune the palette on the real panel, as Crops for the Frame
// and as PNGs to compare them with on a screen. How todo 21 chose the current one
// is in SPECS.md. For another panel, read its inks from a photo of the inks chart
// and change VARIANTS.
//
//   node tools/palette_chart/make_charts.mjs [photo]    # writes data/palette_chart/
//   node tools/palette_chart/send_charts.mjs    # puts them on the Frame
//
// inks:    the six plain inks. White, black, red above; yellow, green, blue below.
// compare: the same colours four times, side by side. The bars at the top number
//          the columns, in the order of VARIANTS: 1 as the Upload Page does it,
//          2 to 4 the same inks with another mixing gamma.
//          From the top: a grey ramp, grey steps, skin tones, sky and water,
//          greenery, warm colours, all hues.
// photo:   the middle of the given photo in the same four versions: 1 and 2
//          above, 3 and 4 below. Any format macOS reads, HEIC too.
import { execFileSync } from "node:child_process";
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { deflateSync, crc32 } from "node:zlib";
import { PALETTE, prepareCrop } from "../../backend/public/js/prepare.js";

const WIDTH = 800;
const HEIGHT = 480;
const VISIBLE = HEIGHT - 56; // the Caption Strip covers the rest
const MARGIN = 56; // where the Caption Strip goes in portrait
const COLUMN = (WIDTH - MARGIN) / 4;
const OUT = new URL("../../data/palette_chart/", import.meta.url);

const CODES = { white: 0x0, green: 0x2, red: 0x6, yellow: 0xb, blue: 0xd, black: 0xf };

const VARIANTS = [
  {},
  { palette: PALETTE, mixingGamma: 1.3 },
  { palette: PALETTE, mixingGamma: 1.6 },
  { palette: PALETTE, mixingGamma: 2.2 },
];

const WHITE = [255, 255, 255];
const BLACK = [0, 0, 0];

// One column of the compare chart: rows of equally wide patches, or a ramp
// given as a function of 0 … 1.
const ROWS = [
  (t) => Array(3).fill(Math.round(255 * t)),
  [40, 80, 128, 188, 225].map((v) => [v, v, v]),
  [[255, 219, 194], [234, 190, 160], [224, 172, 140], [160, 110, 80], [90, 58, 42]],
  [[200, 225, 245], [135, 190, 235], [70, 130, 200], [60, 110, 130], [25, 45, 95]],
  [[190, 205, 130], [120, 160, 70], [75, 120, 50], [60, 85, 55], [35, 55, 30]],
  [[250, 225, 150], [245, 170, 70], [225, 110, 50], [190, 45, 50], [235, 150, 170]],
  (t) => hue(t),
];

function hue(t) {
  const channel = (shift) => {
    const h = (t * 6 + shift) % 6;
    return Math.round(255 * Math.min(1, Math.max(0, Math.abs(h - 3) - 1)));
  };
  return [channel(0), channel(4), channel(2)];
}

const columnAt = (x) => Math.max(0, Math.floor((x - MARGIN) / COLUMN));

function compareAt(x, y) {
  if (x < MARGIN) return WHITE;
  const column = columnAt(x);
  const inColumn = ((x - MARGIN) % COLUMN) - 6;
  const width = COLUMN - 12;
  const top = 28;
  if (inColumn < 0 || inColumn >= width || y >= VISIBLE) return WHITE;
  if (y < top) {
    const isBar = y >= 6 && y < 20 && inColumn % 16 < 8 && Math.floor(inColumn / 16) <= column;
    return isBar ? BLACK : WHITE;
  }
  const rowHeight = (VISIBLE - top) / ROWS.length;
  const row = ROWS[Math.floor((y - top) / rowHeight)];
  if (typeof row === "function") return row(inColumn / (width - 1));
  return row[Math.floor((inColumn * row.length) / width)];
}

function inkAt(x, y) {
  const rows = [["white", "black", "red"], ["yellow", "green", "blue"]];
  return rows[y < VISIBLE / 2 ? 0 : 1][Math.min(2, Math.floor((x * 3) / WIDTH))];
}

function image(colourAt) {
  const data = new Uint8ClampedArray(WIDTH * HEIGHT * 4);
  for (let y = 0; y < HEIGHT; y++) {
    for (let x = 0; x < WIDTH; x++) data.set([...colourAt(x, y), 255], (y * WIDTH + x) * 4);
  }
  return { width: WIDTH, height: HEIGHT, data };
}

function inksCrop() {
  const bytes = new Uint8Array((WIDTH * HEIGHT) / 2);
  for (let i = 0; i < bytes.length; i++) {
    const [x, y] = [(i % 400) * 2, Math.floor(i / 400)];
    bytes[i] = (CODES[inkAt(x, y)] << 4) | CODES[inkAt(x + 1, y)];
  }
  return bytes;
}

// Dithers the whole chart once per variant and keeps that variant's part.
function inVariants(chart, variantAt) {
  const box = { x: 0, y: 0, width: WIDTH, height: HEIGHT };
  const dithered = VARIANTS.map((options) => prepareCrop(chart, box, "landscape", options));
  return dithered[0].map((_, i) => dithered[variantAt((i % 400) * 2, Math.floor(i / 400))][i]);
}

const HALF = { width: (WIDTH - MARGIN) / 2, height: VISIBLE / 2 };
const quarterAt = (x, y) => (x < MARGIN + HALF.width ? 0 : 1) + (y < HALF.height ? 0 : 2);

// The middle of the photo, four times, with a white gap between.
function photoChart(path) {
  const photo = readPhoto(path);
  const [width, height] = [HALF.width - 8, HALF.height - 8];
  const scale = Math.min(photo.width / width, photo.height / height);
  const left = (photo.width - width * scale) / 2;
  const top = (photo.height - height * scale) / 2;
  return image((x, y) => {
    const [px, py] = [(x - MARGIN) % HALF.width, y % HALF.height];
    if (x < MARGIN || y >= VISIBLE || px >= width || py >= height) return WHITE;
    return photo.average(left + px * scale, top + py * scale, scale);
  });
}

// macOS decodes it; a BMP is simple enough to read here.
function readPhoto(path) {
  const folder = mkdtempSync(join(tmpdir(), "palette-chart-"));
  let bmp;
  try {
    execFileSync("sips", ["-s", "format", "bmp", "-Z", "1600", path, "--out", join(folder, "photo.bmp")], { stdio: "ignore" });
    bmp = readFileSync(join(folder, "photo.bmp"));
  } finally {
    rmSync(folder, { recursive: true });
  }
  const start = bmp.readUInt32LE(10);
  const width = bmp.readInt32LE(18);
  const signedHeight = bmp.readInt32LE(22); // negative: rows from the top
  const height = Math.abs(signedHeight);
  const step = bmp.readUInt16LE(28) / 8;
  if (step !== 3 && step !== 4) throw new Error(`Can't read ${path}`);
  const rowBytes = Math.ceil((width * step) / 4) * 4;
  const average = (x, y, size) => {
    const sum = [0, 0, 0];
    let n = 0;
    for (let py = Math.floor(y); py < Math.min(height, Math.max(y + size, Math.floor(y) + 1)); py++) {
      const row = start + (signedHeight < 0 ? py : height - 1 - py) * rowBytes;
      for (let px = Math.floor(x); px < Math.min(width, Math.max(x + size, Math.floor(x) + 1)); px++) {
        for (let c = 0; c < 3; c++) sum[c] += bmp[row + px * step + 2 - c]; // blue comes first
        n++;
      }
    }
    return sum.map((v) => Math.round(v / n));
  };
  return { width, height, average };
}

function png({ width, height, data }) {
  const chunk = (type, body) => {
    const out = Buffer.alloc(body.length + 12);
    out.writeUInt32BE(body.length, 0);
    out.write(type, 4, "latin1");
    Buffer.from(body).copy(out, 8);
    out.writeUInt32BE(crc32(out.subarray(4, -4)), out.length - 4);
    return out;
  };
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header.set([8, 6], 8); // 8 bits per channel, RGBA
  const rows = Buffer.alloc(height * (width * 4 + 1)); // each row starts with filter 0
  for (let y = 0; y < height; y++) {
    rows.set(data.subarray(y * width * 4, (y + 1) * width * 4), y * (width * 4 + 1) + 1);
  }
  const signature = Buffer.from("89504e470d0a1a0a", "hex");
  return Buffer.concat([signature, chunk("IHDR", header), chunk("IDAT", deflateSync(rows)), chunk("IEND", [])]);
}

const IDEAL = { white: WHITE, black: BLACK, red: [255, 0, 0], yellow: [255, 255, 0], green: [0, 255, 0], blue: [0, 0, 255] };
const inks = image((x, y) => IDEAL[inkAt(x, y)]);
const compare = image(compareAt);
mkdirSync(OUT, { recursive: true });
const charts = [["inks", inks, inksCrop()], ["compare", compare, inVariants(compare, columnAt)]];
if (process.argv[2]) {
  const photo = photoChart(process.argv[2]);
  charts.push(["photo", photo, inVariants(photo, quarterAt)]);
}
for (const [name, chart, bytes] of charts) {
  writeFileSync(new URL(`${name}.bin`, OUT), bytes);
  writeFileSync(new URL(`${name}.png`, OUT), png(chart));
}
console.log(`Wrote ${charts.map(([name]) => name).join(", ")} (.bin for the Frame, .png for a screen) to data/palette_chart/`);
