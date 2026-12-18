import { describe, expect, it } from "vitest";
import { decodeHeic, DecoderUnavailable } from "../../public/js/heic.js";

const file = new File([new Uint8Array([1, 2, 3])], "IMG_1.heic", { type: "image/heic" });
const bitmap = { width: 4, height: 3 } as ImageBitmap;

// Stands in for the vendored heic-to module.
function decoder(overrides: { isHeic?: () => Promise<boolean>; heicTo?: () => Promise<ImageBitmap> } = {}) {
  return { isHeic: async () => true, heicTo: async () => bitmap, ...overrides };
}
const never = () => new Promise<never>(() => {});
const errorOf = (attempt: Promise<unknown>) => attempt.then(() => null, (error: unknown) => error);

describe("Decoding a HEIC the browser can't read", () => {
  it("returns the decoder's picture", async () => {
    expect(await decodeHeic(file, { load: async () => decoder() })).toBe(bitmap);
  });

  it("refuses a file that isn't HEIC either", async () => {
    const error = await errorOf(decodeHeic(file, { load: async () => decoder({ isHeic: async () => false }) }));
    expect(error).toBeInstanceOf(Error);
    expect(error).not.toBeInstanceOf(DecoderUnavailable);
  });

  it("tells a decoder that didn't load from a broken Photo, and loads it afresh next time", async () => {
    const attempts: number[] = [];
    const load = async (attempt: number) => {
      attempts.push(attempt);
      if (attempts.length === 1) throw new TypeError("Failed to fetch dynamically imported module");
      return decoder();
    };

    expect(await errorOf(decodeHeic(file, { load }))).toBeInstanceOf(DecoderUnavailable);
    expect(await decodeHeic(file, { load })).toBe(bitmap);
    // A browser may remember a failed import, so the next one needs a new address.
    expect(attempts[1]).not.toBe(attempts[0]);
  });

  it("gives up on a decoder that never finishes loading, as unavailable", async () => {
    expect(await errorOf(decodeHeic(file, { load: never, loadMs: 20 }))).toBeInstanceOf(DecoderUnavailable);
  });

  it("gives up on a Photo that never finishes decoding, as unreadable", async () => {
    const error = await errorOf(decodeHeic(file, { load: async () => decoder({ heicTo: never }), decodeMs: 20 }));
    expect(error).toBeInstanceOf(Error);
    expect(error).not.toBeInstanceOf(DecoderUnavailable);
  });
});
