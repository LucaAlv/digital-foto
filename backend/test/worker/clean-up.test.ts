import { createScheduledController, env, SELF } from "cloudflare:test";
import { afterEach, describe, expect, it, vi } from "vitest";
import worker from "../../src/index";

// The daily clean-up, run as Cloudflare would, at a chosen time.

const DAY = 24 * 60 * 60 * 1000;
const KEY = "0123456789abcdef0123456789abcdef";

async function cleanUpAfter(days: number) {
  await worker.scheduled(createScheduledController({ scheduledTime: new Date(Date.now() + days * DAY) }), env);
}

function family(method: string, path: string, body?: FormData) {
  return SELF.fetch(`https://frame.test${path}`, {
    method,
    headers: { authorization: "Bearer test-family-password" },
    body,
  });
}

async function send(): Promise<number> {
  const form = new FormData();
  form.set("key", KEY);
  form.set("from", "Luca");
  form.set("landscape", new Blob([new Uint8Array(192_000)]));
  form.set("portrait", new Blob([new Uint8Array(192_000)]));
  form.set("original", new Blob([new Uint8Array([0xff])]));
  return (await (await family("POST", "/api/photos", form)).json<{ id: number }>()).id;
}

afterEach(() => {
  vi.useRealTimers();
});

const storedKeys = async () => (await env.PHOTOS.list()).objects.map((object) => object.key);

describe("The daily clean-up", () => {
  it("keeps a deleted Photo for 30 days, then removes every trace of it", async () => {
    const id = await send();
    await family("DELETE", `/api/photos/${id}`);

    await cleanUpAfter(29);
    expect((await family("POST", `/api/photos/${id}/restore`)).status).toBe(204);
    await family("DELETE", `/api/photos/${id}`);

    await cleanUpAfter(31);
    expect((await family("POST", `/api/photos/${id}/restore`)).status).toBe(404);
    // Only the counter is left: ids are never handed out twice.
    expect(await storedKeys()).toEqual(["frames/nord/next-photo-id"]);
  });

  it("never touches a Photo that wasn't deleted", async () => {
    const id = await send();
    await cleanUpAfter(1000);
    expect((await family("GET", `/api/photos/${id}/landscape`)).status).toBe(200);
    expect((await family("GET", `/api/photos/${id}/portrait`)).status).toBe(200);
    expect(await (await family("GET", "/api/photos")).json()).toMatchObject({ photos: [{ id }] });
  });

  it("removes the Crops of an upload that failed partway, once it can't still be running", async () => {
    // Only R2 failing halfway leaves this behind, so it is put there directly.
    await env.PHOTOS.put("frames/nord/photos/0000000007/landscape", "Crop");
    await env.PHOTOS.put("frames/nord/photos/0000000007/portrait", "Crop");

    await cleanUpAfter(0);
    expect(await storedKeys()).toHaveLength(2);
    await cleanUpAfter(2);
    expect(await storedKeys()).toEqual([]);
  });

  it("removes the Crops that sending the Photo again replaced", async () => {
    const id = await send();
    const before = await storedKeys();
    await send();

    await cleanUpAfter(2);
    expect(await storedKeys()).toHaveLength(before.length);
    expect((await family("GET", `/api/photos/${id}/landscape`)).status).toBe(200);
    expect((await family("GET", `/api/photos/${id}/portrait`)).status).toBe(200);
  });

  it("keeps the Crops of a Photo stored before Crops had names of their own", async () => {
    for (const part of ["landscape", "portrait", "original"]) await env.PHOTOS.put(`frames/nord/photos/0000000007/${part}`, part);
    await cleanUpAfter(2);
    expect(await (await family("GET", "/api/photos/7/landscape")).text()).toBe("landscape");
    expect(await (await family("GET", "/api/photos/7/portrait")).text()).toBe("portrait");
  });

  it("gets through more than R2 deletes in one go", async () => {
    await Promise.all(Array.from({ length: 1001 }, (_, i) => env.PHOTOS.put(`frames/nord/uploads/old-upload-key-${i}`, "1")));
    await cleanUpAfter(31);
    expect(await storedKeys()).toEqual([]);
  });
});

// The clean-up works from a list it made a moment earlier, so whatever it may
// remove must already be out of reach for a restore or a retry.
describe("A Photo whose 30 days are over, before the clean-up ran", () => {
  async function thirtyDaysAfterDeleting() {
    const id = await send();
    await family("DELETE", `/api/photos/${id}`);
    vi.useFakeTimers({ toFake: ["Date"], now: Date.now() + 30 * DAY + 60_000 });
    return id;
  }

  it("is gone from the trash and can't be restored", async () => {
    const id = await thirtyDaysAfterDeleting();
    expect((await family("POST", `/api/photos/${id}/restore`)).status).toBe(404);
    expect(await (await family("GET", "/api/photos")).json()).toEqual({ photos: [], trash: [] });
  });

  it("is stored as a new Photo when it is sent again, which the clean-up leaves alone", async () => {
    const id = await thirtyDaysAfterDeleting();
    const again = await send();
    expect(again).toBeGreaterThan(id);
    await cleanUpAfter(0);
    expect(await (await family("GET", "/api/photos")).json()).toMatchObject({ photos: [{ id: again }], trash: [] });
    expect((await family("GET", `/api/photos/${again}/landscape`)).status).toBe(200);
  });
});
