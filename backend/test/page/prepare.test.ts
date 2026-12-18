import { describe, expect, it } from "vitest";
import { prepareCrop, previewCrop } from "../../public/js/prepare.js";

type RGB = [number, number, number];

// An RGBA image like the browser's ImageData, filled by a function of (x, y).
function image(width: number, height: number, colourAt: (x: number, y: number) => RGB) {
  const data = new Uint8ClampedArray(width * height * 4);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      data.set([...colourAt(x, y), 255], (y * width + x) * 4);
    }
  }
  return { width, height, data };
}

const whole = (img: { width: number; height: number }) => ({ x: 0, y: 0, width: img.width, height: img.height });

const WHITE: RGB = [255, 255, 255];
const BLACK: RGB = [0, 0, 0];

// Colour codes: SPECS.md. RGB values: Seeed's Spectra 6 dither palette.
const PANEL_COLOURS: [string, RGB, number][] = [
  ["white", WHITE, 0x0],
  ["green", [29, 185, 84], 0x2],
  ["red", [229, 57, 53], 0x6],
  ["yellow", [255, 216, 0], 0xb],
  ["blue", [0, 76, 255], 0xd],
  ["black", BLACK, 0xf],
];

describe("prepareCrop", () => {
  it("turns an all-white landscape Photo into 192,000 bytes of white", () => {
    const photo = image(800, 480, () => WHITE);
    const bytes = prepareCrop(photo, whole(photo), "landscape");
    expect(bytes).toBeInstanceOf(Uint8Array);
    expect(bytes.length).toBe(192_000);
    expect(bytes.every((b) => b === 0x00)).toBe(true);
  });

  it.each(PANEL_COLOURS)("draws a Photo that is all %s with that colour's code", (_, rgb, code) => {
    const photo = image(800, 480, () => rgb);
    const bytes = prepareCrop(photo, whole(photo), "landscape");
    expect(bytes.every((b) => b === ((code << 4) | code))).toBe(true);
  });

  it("packs rows from the top-left, two pixels per byte, the left pixel in the high nibble", () => {
    const blackAt = [[0, 0], [1, 1]];
    const photo = image(800, 480, (x, y) =>
      blackAt.some(([bx, by]) => bx === x && by === y) ? BLACK : WHITE,
    );
    const bytes = prepareCrop(photo, whole(photo), "landscape");
    expect(bytes[0]).toBe(0xf0); // row 0: pixels 0 and 1
    expect(bytes[400]).toBe(0x0f); // row 1 starts 400 bytes in
    expect(bytes.filter((b) => b !== 0).length).toBe(2);
  });

  it("keeps only the crop box, scaled to fill the panel", () => {
    const RED: RGB = [229, 57, 53];
    // A 4:3 Photo; the 5:3 box leaves 120 red rows above and below.
    const photo = image(1600, 1200, (x, y) =>
      y < 120 || y >= 1080 ? RED : x < 800 ? BLACK : WHITE,
    );
    const bytes = prepareCrop(photo, { x: 0, y: 120, width: 1600, height: 960 }, "landscape");
    for (const row of [0, 240, 479]) {
      const rowBytes = bytes.subarray(row * 400, (row + 1) * 400);
      expect(rowBytes.subarray(0, 200).every((b) => b === 0xff)).toBe(true);
      expect(rowBytes.subarray(200).every((b) => b === 0x00)).toBe(true);
    }
  });

  it("turns a portrait Crop clockwise: its top edge runs down the panel's right edge", () => {
    // Portrait (x, y) lands on panel (799 - y, x).
    const blackAt = [[0, 0], [1, 0], [0, 2]];
    const photo = image(480, 800, (x, y) =>
      blackAt.some(([bx, by]) => bx === x && by === y) ? BLACK : WHITE,
    );
    const bytes = prepareCrop(photo, whole(photo), "portrait");
    expect(bytes.length).toBe(192_000);
    expect(bytes[399]).toBe(0x0f); // (0, 0) → panel (799, 0)
    expect(bytes[400 + 399]).toBe(0x0f); // (1, 0) → panel (799, 1)
    expect(bytes[398]).toBe(0x0f); // (0, 2) → panel (797, 0)
    expect(bytes.filter((b) => b !== 0).length).toBe(3);
  });

  it.each([
    ["mid-grey", [128, 128, 128]],
    ["skin tone", [224, 172, 140]],
  ] as [string, RGB][])(
    "dithers %s into a mix of panel colours that averages back to it",
    (_, rgb) => {
      const photo = image(800, 480, () => rgb);
      const bytes = prepareCrop(photo, whole(photo), "landscape");

      const rgbOf = new Map(PANEL_COLOURS.map(([, colour, code]) => [code, colour]));
      const sum = [0, 0, 0];
      const used = new Set<number>();
      for (const byte of bytes) {
        for (const code of [byte >> 4, byte & 0x0f]) {
          used.add(code);
          rgbOf.get(code)!.forEach((v, c) => (sum[c] += v));
        }
      }
      const mean = sum.map((v) => v / (800 * 480));
      mean.forEach((v, c) => expect(Math.abs(v - rgb[c])).toBeLessThan(6));
      expect(used.size).toBeGreaterThan(1);
    },
  );
});

describe("previewCrop", () => {
  it.each([
    ["landscape", 800, 480],
    ["portrait", 480, 800],
  ] as const)("shows a %s Crop exactly as the Photo was, when it already used panel colours", (orientation, w, h) => {
    const [, red] = PANEL_COLOURS[2];
    const [, blue] = PANEL_COLOURS[4];
    // Different in every quadrant's direction, so a wrong turn or mirror shows.
    const photo = image(w, h, (x, y) => (x < w / 4 && y < h / 3 ? red : y % 7 === 0 ? BLACK : blue));
    const preview = previewCrop(prepareCrop(photo, whole(photo), orientation), orientation);
    expect(preview.width).toBe(w);
    expect(preview.height).toBe(h);
    expect(preview.data).toEqual(photo.data);
  });
});
