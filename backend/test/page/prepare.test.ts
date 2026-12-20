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

// Colour codes and how the inks look, both from SPECS.md.
const PANEL_COLOURS: [string, RGB, number][] = [
  ["white", WHITE, 0x0],
  ["green", [37, 139, 94], 0x2],
  ["red", [222, 0, 0], 0x6],
  ["yellow", [255, 253, 0], 0xb],
  ["blue", [0, 92, 212], 0xd],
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
    const RED: RGB = [222, 0, 0];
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
    ["dark grey", [40, 40, 40]],
    ["dark purple", [60, 30, 50]],
  ] as [string, RGB][])(
    "dithers %s into a mix of inks that looks like it on the panel",
    (_, rgb) => {
      const photo = image(800, 480, () => rgb);
      const bytes = prepareCrop(photo, whole(photo), "landscape");

      const rgbOf = new Map(PANEL_COLOURS.map(([, colour, code]) => [code, colour]));
      const sum = [0, 0, 0];
      const used = new Set<number>();
      for (const byte of bytes) {
        for (const code of [byte >> 4, byte & 0x0f]) {
          used.add(code);
          rgbOf.get(code)!.forEach((v, c) => (sum[c] += (v / 255) ** 1.9));
        }
      }
      // On our panel, dots mix with a gamma of 1.9 (SPECS.md).
      const mean = sum.map((v) => 255 * (v / (800 * 480)) ** (1 / 1.9));
      mean.forEach((v, c) => expect(Math.abs(v - rgb[c])).toBeLessThan(6));
      expect(used.size).toBeGreaterThan(1);
    },
  );

  // How rows of a Crop look: the dots averaged as they mix on our panel (SPECS.md).
  const looksLike = (bytes: Uint8Array, from = 0, to = 480) => {
    const rgbOf = new Map(PANEL_COLOURS.map(([, colour, code]) => [code, colour]));
    const sum = [0, 0, 0];
    for (const byte of bytes.subarray(from * 400, to * 400)) {
      for (const code of [byte >> 4, byte & 0x0f]) {
        rgbOf.get(code)!.forEach((v, c) => (sum[c] += (v / 255) ** 1.9));
      }
    }
    return sum.map((v) => 255 * (v / (800 * (to - from))) ** (1 / 1.9));
  };

  it("keeps sunlit grass from going dull", () => {
    const GRASS: RGB = [100, 120, 40];
    const photo = image(800, 480, () => GRASS);
    const seen = looksLike(prepareCrop(photo, whole(photo), "landscape"));
    seen.forEach((v, c) => expect(Math.abs(v - GRASS[c])).toBeLessThan(10));
  });

  it("gets a dark area right again some way below a vivid one", () => {
    const GREEN: RGB = [0, 180, 60];
    const DARK: RGB = [40, 40, 40];
    const photo = image(800, 480, (_, y) => (y < 240 ? GREEN : DARK));
    const bytes = prepareCrop(photo, whole(photo), "landscape");
    // Right below the edge it is too dark and green: the price of good grass.
    const seen = looksLike(bytes, 240 + 64, 240 + 80);
    seen.forEach((v, c) => expect(Math.abs(v - DARK[c])).toBeLessThan(6));
  });

  // No mix of the inks gives these, but red is far closer than bare white.
  it.each([
    ["magenta", [255, 0, 255]],
    ["deep pink", [255, 20, 147]],
  ] as [string, RGB][])("keeps %s strong instead of letting it go pale", (_, rgb) => {
    const photo = image(800, 480, () => rgb);
    const bytes = prepareCrop(photo, whole(photo), "landscape");
    let white = 0;
    for (const byte of bytes) white += Number(byte >> 4 === 0x0) + Number((byte & 0x0f) === 0x0);
    expect(white / (800 * 480)).toBeLessThan(0.05);
  });

  // Worked by hand: (128 / 255) ** gamma. At 2.2 that is the grey's share of
  // white's light, at 1 its share of white's sRGB number.
  it.each([
    [1, 0.502],
    [1.6, 0.332],
    [2.2, 0.22],
  ])("with mixing gamma %f, gives mid-grey %f white dots", (mixingGamma, share) => {
    const grey = 128;
    const photo = image(800, 480, () => [grey, grey, grey]);
    const palette = [
      { rgb: WHITE, code: 0x0 },
      { rgb: BLACK, code: 0xf },
    ];
    const bytes = prepareCrop(photo, whole(photo), "landscape", { palette, mixingGamma });
    let white = 0;
    for (const byte of bytes) white += Number(byte >> 4 === 0x0) + Number((byte & 0x0f) === 0x0);
    expect(white / (800 * 480)).toBeCloseTo(share, 2);
  });

  it("shrinks fine detail to the brightness it has on the panel", () => {
    // Half black, half white: half the dots must be white, as the stripes are.
    const photo = image(1600, 960, (x) => (x % 2 === 0 ? BLACK : WHITE));
    const palette = [
      { rgb: WHITE, code: 0x0 },
      { rgb: BLACK, code: 0xf },
    ];
    const bytes = prepareCrop(photo, whole(photo), "landscape", { palette });
    let white = 0;
    for (const byte of bytes) white += Number(byte >> 4 === 0x0) + Number((byte & 0x0f) === 0x0);
    expect(white / (800 * 480)).toBeCloseTo(0.5, 2);
  });

  it("draws with the palette it is given", () => {
    // By the usual palette, this dull green would be mixed from several colours.
    const dullGreen: RGB = [71, 106, 86];
    const photo = image(800, 480, () => dullGreen);
    const palette = [
      { rgb: WHITE, code: 0x0 },
      { rgb: dullGreen, code: 0x2 },
      { rgb: BLACK, code: 0xf },
    ];
    for (const mixingGamma of [1, 1.6]) {
      const bytes = prepareCrop(photo, whole(photo), "landscape", { palette, mixingGamma });
      expect(bytes.every((b) => b === 0x22)).toBe(true);
    }
  });
});

describe("previewCrop", () => {
  it.each([
    ["landscape", 800, 480],
    ["portrait", 480, 800],
  ] as const)("shows a %s Crop the way the Photo was, when it already used the inks", (orientation, w, h) => {
    const [, red] = PANEL_COLOURS[2];
    const [, blue] = PANEL_COLOURS[4];
    // Different in every quadrant's direction, so a wrong turn or mirror shows.
    const photo = image(w, h, (x, y) => (x < w / 4 && y < h / 3 ? red : y > h / 2 ? BLACK : blue));
    const preview = previewCrop(prepareCrop(photo, whole(photo), orientation), orientation);
    expect(preview.width).toBe(w);
    expect(preview.height).toBe(h);
    // Near an edge the two sides blend, so look inside each area.
    for (const [x, y] of [[0.1, 0.1], [0.9, 0.1], [0.1, 0.45], [0.9, 0.9]]) {
      const at = (Math.round(y * h) * w + Math.round(x * w)) * 4;
      expect([...preview.data.subarray(at, at + 4)]).toEqual([...photo.data.subarray(at, at + 4)]);
    }
  });

  // The browser shrinks the preview by averaging sRGB numbers. Bare dots would
  // come out far darker there than on the panel.
  it.each([90, 128, 200])("still looks like grey %i after the browser has shrunk it", (grey) => {
    const photo = image(800, 480, () => [grey, grey, grey]);
    const { data } = previewCrop(prepareCrop(photo, whole(photo), "landscape"), "landscape");
    for (const channel of [0, 1, 2]) {
      let sum = 0;
      for (let i = channel; i < data.length; i += 4) sum += data[i];
      expect(Math.abs(sum / (800 * 480) - grey)).toBeLessThan(6);
    }
  });
});
