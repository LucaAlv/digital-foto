import { SELF } from "cloudflare:test";
import { describe, expect, it } from "vitest";

const BASE = "https://frame.test";
const CROP_BYTES = 192_000;
const FAMILY = "Bearer test-family-password";
const KEY = "0123456789abcdef0123456789abcdef";

function photoForm(fields: { from?: string; caption?: string; key?: string; fill?: number } = {}) {
  const form = new FormData();
  form.set("from", fields.from ?? "Luca");
  form.set("caption", fields.caption ?? "");
  if (fields.key !== undefined) form.set("key", fields.key);
  form.set("landscape", new Blob([new Uint8Array(CROP_BYTES).fill(fields.fill ?? 0x22)]));
  form.set("portrait", new Blob([new Uint8Array(CROP_BYTES).fill(0x66)]));
  form.set("original", new Blob([new Uint8Array([0xff, 0xd8, 0xff])], { type: "image/jpeg" }));
  return form;
}

function family(method: string, path: string, body?: FormData, authorization = FAMILY) {
  return SELF.fetch(BASE + path, { method, headers: { authorization }, body });
}

async function send(fields?: Parameters<typeof photoForm>[0]): Promise<number> {
  const res = await family("POST", "/api/photos", photoForm(fields));
  expect(res.status).toBe(201);
  return (await res.json<{ id: number }>()).id;
}

async function photosOnTheFrame() {
  const res = await SELF.fetch(`${BASE}/api/frame/check-in`, {
    method: "POST",
    headers: { authorization: "Bearer test-frame-key" },
    body: JSON.stringify({ power: "mains", showing: null }),
  });
  return (await res.json<{ photos: { id: number; from: string; caption: string; version: string }[] }>()).photos;
}

describe("Sending a Photo again with the same upload key", () => {
  it("stores it once, as it was sent last", async () => {
    const first = await send({ key: KEY, caption: "Chrismas" });
    const again = await send({ key: KEY, caption: "Christmas" });

    expect(again).toBe(first);
    expect(await photosOnTheFrame()).toEqual([{ id: first, from: "Luca", caption: "Christmas", version: expect.any(String) }]);
  });

  it("stores it once when both tries arrive at the same moment", async () => {
    const ids = await Promise.all([send({ key: KEY }), send({ key: KEY })]);

    expect(ids[0]).toBe(ids[1]);
    expect(await photosOnTheFrame()).toHaveLength(1);
  });

  it("keeps Photos with different keys, or none, apart", async () => {
    await send({ key: KEY });
    await send({ key: KEY.replace("0", "f") });
    await send();
    await send();
    expect(await photosOnTheFrame()).toHaveLength(4);
  });

  it("refuses a key that isn't one", async () => {
    for (const key of ["", "short", "../../frame-status.json-and-more", "x".repeat(65)]) {
      expect((await family("POST", "/api/photos", photoForm({ key }))).status).toBe(400);
    }
    expect(await photosOnTheFrame()).toEqual([]);
  });
});

async function album() {
  const res = await family("GET", "/api/photos");
  expect(res.status).toBe(200);
  return res.json<{ photos: any[]; trash: any[] }>();
}

describe("All Photos", () => {
  it("lists every Photo, newest first, with when it was sent", async () => {
    await send({ from: "Anna", caption: "Christmas at home" });
    await send({ from: "Ben" });

    const { photos, trash } = await album();
    expect(photos).toEqual([
      { id: 2, from: "Ben", caption: "", sent: expect.any(Number), version: expect.any(String) },
      { id: 1, from: "Anna", caption: "Christmas at home", sent: expect.any(Number), version: expect.any(String) },
    ]);
    expect(Math.abs(photos[0].sent - Date.now() / 1000)).toBeLessThan(60);
    expect(trash).toEqual([]);
  });

  it("gives a Photo another version when it is sent again, so no old preview is kept", async () => {
    await send({ key: KEY, fill: 0x11 });
    const { version } = (await album()).photos[0];
    expect((await album()).photos[0].version).toBe(version);
    await send({ key: KEY, fill: 0x22 });
    expect((await album()).photos[0].version).not.toBe(version);
  });

  it("tells the Frame the same version, so it downloads replaced Crops again", async () => {
    await send({ key: KEY, fill: 0x11 });
    const [before] = await photosOnTheFrame();
    expect(before.version).toBe((await album()).photos[0].version);

    await send({ key: KEY, fill: 0x22 });
    const [after] = await photosOnTheFrame();
    expect(after.id).toBe(before.id);
    expect(after.version).not.toBe(before.version);
  });

  it("shows a Photo as the Frame draws it", async () => {
    const id = await send({ fill: 0xdb });
    const res = await family("GET", `/api/photos/${id}/landscape`);
    expect(res.status).toBe(200);
    expect(new Uint8Array(await res.arrayBuffer())).toEqual(new Uint8Array(CROP_BYTES).fill(0xdb));
    expect((await family("GET", "/api/photos/99/landscape")).status).toBe(404);
  });
});

describe("Deleting a Photo", () => {
  it("takes it off the Frame and puts it in the trash", async () => {
    const kept = await send({ from: "Anna" });
    const gone = await send({ from: "Ben", caption: "Oops" });

    expect((await family("DELETE", `/api/photos/${gone}`)).status).toBe(204);

    expect((await photosOnTheFrame()).map((photo) => photo.id)).toEqual([kept]);
    const { photos, trash } = await album();
    expect(photos.map((photo) => photo.id)).toEqual([kept]);
    expect(trash).toEqual([
      { id: gone, from: "Ben", caption: "Oops", sent: expect.any(Number), version: expect.any(String), deleted: expect.any(Number) },
    ]);
    expect(Math.abs(trash[0].deleted - Date.now() / 1000)).toBeLessThan(60);
  });

  it("can be undone", async () => {
    const id = await send({ caption: "Back again" });
    await family("DELETE", `/api/photos/${id}`);

    expect((await family("POST", `/api/photos/${id}/restore`)).status).toBe(204);

    expect(await photosOnTheFrame()).toEqual([{ id, from: "Luca", caption: "Back again", version: expect.any(String) }]);
    expect((await album()).trash).toEqual([]);
  });

  it("is fine when two Family Members do it, or undo it, both", async () => {
    const id = await send();
    for (const [method, path] of [["DELETE", ""], ["DELETE", ""], ["POST", "/restore"], ["POST", "/restore"]]) {
      expect((await family(method, `/api/photos/${id}${path}`)).status).toBe(204);
    }
    expect(await photosOnTheFrame()).toHaveLength(1);
  });

  it("is undone by sending the same Photo again", async () => {
    const id = await send({ key: KEY });
    await family("DELETE", `/api/photos/${id}`);
    await send({ key: KEY });
    expect(await photosOnTheFrame()).toHaveLength(1);
  });

  it("says so when there is no such Photo", async () => {
    expect((await family("DELETE", "/api/photos/99")).status).toBe(404);
    expect((await family("POST", "/api/photos/99/restore")).status).toBe(404);
  });
});

describe("Managing Photos without the family password", () => {
  it("is refused, and changes nothing", async () => {
    const id = await send();
    for (const authorization of ["Bearer wrong", "Bearer test-frame-key", "Bearer other-frame-key"]) {
      for (const [method, path] of [
        ["GET", "/api/photos"],
        ["GET", `/api/photos/${id}/landscape`],
        ["DELETE", `/api/photos/${id}`],
        ["POST", `/api/photos/${id}/restore`],
      ]) {
        expect((await family(method, path, undefined, authorization)).status).toBe(401);
      }
    }
    expect(await photosOnTheFrame()).toHaveLength(1);
  });
});
