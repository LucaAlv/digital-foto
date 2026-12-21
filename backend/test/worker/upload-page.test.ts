import { SELF } from "cloudflare:test";
import { describe, expect, it } from "vitest";
import { deletePhoto, loadAlbum, loadCrop, restorePhoto } from "../../public/js/album.js";
import { newUploadKey, sendAll, sizeWarning } from "../../public/js/send.js";
import {
  CHECK_CHOICES,
  FROM_CHOICES,
  loadSettings,
  saveSettings,
  SLIDESHOW_CHOICES,
  TO_CHOICES,
} from "../../public/js/settings.js";

// The Upload Page's own sending code, talking to the real Worker: catches the
// page and the API drifting apart.

const BASE = "https://frame.test";
const CROP_BYTES = 192_000;

const toWorker = (url: string, init: RequestInit) => SELF.fetch(new URL(url, BASE), init);

function readyPhoto(fill: number, caption?: string) {
  return {
    key: newUploadKey(),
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

describe("Managing from the Upload Page", () => {
  it("lists, deletes and restores what was sent", async () => {
    const password = "test-family-password";
    await sendAll([readyPhoto(0x11, "Snow")], { from: "Luca", password, caption: "", fetch: toWorker });

    expect(await deletePhoto(1, password, toWorker)).toEqual({ status: "ok" });
    expect(await loadAlbum(password, toWorker)).toMatchObject({ status: "ok", photos: [], trash: [{ id: 1, caption: "Snow" }] });
    expect(await restorePhoto(1, password, toWorker)).toEqual({ status: "ok" });
    expect(await loadAlbum(password, toWorker)).toMatchObject({ status: "ok", photos: [{ id: 1 }], trash: [] });
    expect(await loadCrop({ id: 1, version: "a" }, password, toWorker)).toEqual({ status: "ok", bytes: new Uint8Array(CROP_BYTES).fill(0x11) });
  });
});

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
      { id: 1, from: "Oma Liesel", caption: "Christmas at home", version: expect.any(String) },
      { id: 2, from: "Oma Liesel", caption: "Tim's first snow", version: expect.any(String) },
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

  it("doesn't store a Photo twice when the reply got lost and it is sent again", async () => {
    const photo = readyPhoto(0x11);
    const options = { from: "Luca", password: "test-family-password", caption: "" };
    const losingTheReply = async (url: string, init: RequestInit) => {
      await (await toWorker(url, init)).arrayBuffer();
      throw new TypeError("Load failed");
    };

    const first = await sendAll([photo], { ...options, fetch: losingTheReply });
    expect(first.outcomes).toEqual([{ status: "failed", reason: "Keine Verbindung" }]);
    const second = await sendAll([photo], { ...options, fetch: toWorker });

    expect(second.outcomes).toEqual([{ status: "sent", id: 1 }]);
    expect(await photosOnTheFrame()).toHaveLength(1);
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

describe("Settings from the Upload Page", () => {
  const password = "test-family-password";
  const defaults = { slideshowEveryMinutes: 180, checkEveryMinutes: 15, quietHours: { from: "22:00", to: "07:00" } };

  it("are saved, and loaded again", async () => {
    const settings = { slideshowEveryMinutes: 0, checkEveryMinutes: 240, quietHours: { from: "00:00", to: "12:00" } };

    expect(await loadSettings(password, toWorker)).toEqual({ status: "ok", settings: defaults });
    expect(await saveSettings(settings, password, toWorker)).toEqual({ status: "ok" });
    expect(await loadSettings(password, toWorker)).toEqual({ status: "ok", settings });
  });

  it("are refused with a reason the page can show", async () => {
    const refused = { ...defaults, checkEveryMinutes: 1 };
    expect(await saveSettings(refused, password, toWorker)).toEqual({ status: "failed", reason: "Abgelehnt. Sag Luca Bescheid" });

    // The Worker's own reason stays English, for developers: refused for this, and nothing else.
    const raw = await toWorker("/api/settings", {
      method: "PUT",
      headers: { authorization: `Bearer ${password}`, "content-type": "application/json" },
      body: JSON.stringify(refused),
    });
    expect(raw.status).toBe(400);
    expect(await raw.text()).toContain("checkEveryMinutes");
  });

  it("stay as they were with a wrong password", async () => {
    expect(await saveSettings({ ...defaults, checkEveryMinutes: 30 }, "wrong", toWorker)).toEqual({ status: "wrong password" });
    expect(await loadSettings("wrong", toWorker)).toEqual({ status: "wrong password" });
    expect(await loadSettings(password, toWorker)).toEqual({ status: "ok", settings: defaults });
  });

  // The lists and the Worker's limits are written apart; this keeps them together.
  it.each([
    ["Slideshow", SLIDESHOW_CHOICES, (value: number) => ({ ...defaults, slideshowEveryMinutes: value })],
    ["Check for New Photos", CHECK_CHOICES, (value: number) => ({ ...defaults, checkEveryMinutes: value })],
    ["Quiet hours from", FROM_CHOICES, (value: string) => ({ ...defaults, quietHours: { ...defaults.quietHours, from: value } })],
    ["Quiet hours to", TO_CHOICES, (value: string) => ({ ...defaults, quietHours: { ...defaults.quietHours, to: value } })],
  ] as const)("accept every choice of %s", async (_name, choices, settingsWith) => {
    for (const { value } of choices) {
      const settings = (settingsWith as (value: number | string) => typeof defaults)(value);
      expect(await saveSettings(settings, password, toWorker), String(value)).toEqual({ status: "ok" });
      expect(await loadSettings(password, toWorker), String(value)).toEqual({ status: "ok", settings });
    }
  });
});
