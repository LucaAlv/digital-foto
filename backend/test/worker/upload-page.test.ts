import { SELF } from "cloudflare:test";
import { describe, expect, it } from "vitest";
import { sendAll, sizeWarning } from "../../public/js/send.js";

// The Upload Page's own sending code, talking to the real Worker: catches the
// page and the API drifting apart.

const BASE = "https://frame.test";
const CROP_BYTES = 192_000;

const toWorker = (url: string, init: RequestInit) => SELF.fetch(new URL(url, BASE), init);

function readyPhoto(fill: number, caption?: string) {
  return {
    landscape: new Uint8Array(CROP_BYTES).fill(fill),
    portrait: new Uint8Array(CROP_BYTES).fill(fill + 1),
    original: new File([new Uint8Array([0xff, 0xd8, fill])], `IMG_${fill}.jpg`, { type: "image/jpeg" }),
    ...(caption === undefined ? {} : { caption }),
  };
}

async function photosOnTheFrame() {
  const res = await SELF.fetch(`${BASE}/api/frame/check-in`, {
    method: "POST",
    headers: { authorization: "Bearer test-frame-key", "content-type": "application/json" },
    body: JSON.stringify({ power: "mains", showing: null }),
  });
  return ((await res.json()) as { photos: unknown[] }).photos;
}

describe("Sending from the Upload Page", () => {
  it("reaches the Frame with the name, Captions and Crops, in the order picked", async () => {
    const result = await sendAll([readyPhoto(0x11), readyPhoto(0x33, "Tim's first snow")], {
      from: "Oma Liesel",
      password: "test-family-password",
      caption: "Christmas at home",
      fetch: toWorker,
    });

    expect(result).toEqual({
      outcomes: [
        { status: "sent", id: 1 },
        { status: "sent", id: 2 },
      ],
      wrongPassword: false,
    });
    expect(await photosOnTheFrame()).toEqual([
      { id: 1, from: "Oma Liesel", caption: "Christmas at home" },
      { id: 2, from: "Oma Liesel", caption: "Tim's first snow" },
    ]);
    const portrait = await SELF.fetch(`${BASE}/api/frame/photos/2/portrait`, {
      headers: { authorization: "Bearer test-frame-key" },
    });
    expect(new Uint8Array(await portrait.arrayBuffer())).toEqual(new Uint8Array(CROP_BYTES).fill(0x34));
  });

  it("warns about exactly the originals the Worker refuses", async () => {
    const limit = 10 * 1024 * 1024;
    const photos = [limit, limit + 1].map((bytes) => ({
      ...readyPhoto(0x11),
      original: new File([new Uint8Array(bytes)], "IMG_1.jpg"),
    }));

    const { outcomes } = await sendAll(photos, {
      from: "Luca",
      password: "test-family-password",
      caption: "",
      fetch: toWorker,
    });

    expect(outcomes.map((outcome) => outcome.status)).toEqual(["sent", "failed"]);
    expect(photos.map((photo) => sizeWarning(photo.original) !== null)).toEqual([false, true]);
  });

  it("stores nothing with a wrong password", async () => {
    const result = await sendAll([readyPhoto(0x11)], {
      from: "Luca",
      password: "wrong",
      caption: "",
      fetch: toWorker,
    });

    expect(result.wrongPassword).toBe(true);
    expect(await photosOnTheFrame()).toEqual([]);
  });
});
