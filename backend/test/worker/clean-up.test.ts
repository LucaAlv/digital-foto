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

describe("The daily clean-up with several Frames", () => {
  const sued = (method: string, path: string, body?: FormData) =>
    SELF.fetch(`https://frame.test${path}`, { method, headers: { authorization: "Bearer other-family-password" }, body });
  async function sendTo(to: typeof family): Promise<number> {
    const form = new FormData();
    form.set("from", "Luca");
    form.set("landscape", new Blob([new Uint8Array(192_000)]));
    form.set("portrait", new Blob([new Uint8Array(192_000)]));
    form.set("original", new Blob([new Uint8Array([0xff])]));
    return (await (await to("POST", "/api/photos", form)).json<{ id: number }>()).id;
  }
  const albumOf = async (of: typeof family) => (await of("GET", "/api/photos")).json<{ photos: { id: number }[] }>();
  // Each Frame has a deleted Photo whose 30 days are over, one in use, and
  // Crops an upload left behind.
  async function storeInBoth() {
    for (const [of, frame] of [[family, "nord"], [sued, "sued"]] as const) {
      const gone = await sendTo(of);
      await sendTo(of);
      await of("DELETE", `/api/photos/${gone}`);
      await env.PHOTOS.put(`frames/${frame}/photos/0000000099/landscape`, "left behind");
    }
  }
  const leftBehind = async (frame: string) => (await env.PHOTOS.head(`frames/${frame}/photos/0000000099/landscape`)) !== null;

  it("cleans up every Frame and keeps the Photos in use in each", async () => {
    await storeInBoth();
    await cleanUpAfter(31);

    for (const [of, frame] of [[family, "nord"], [sued, "sued"]] as const) {
      expect(await leftBehind(frame)).toBe(false);
      expect((await of("POST", "/api/photos/1/restore")).status).toBe(404);
      expect((await albumOf(of)).photos.map((photo) => photo.id)).toEqual([2]);
      expect((await of("GET", "/api/photos/2/landscape")).status).toBe(200);
    }
  });

  it("still cleans up the other Frames when one fails, and then fails itself", async () => {
    await storeInBoth();
    const failingForNord = new Proxy(env.PHOTOS, {
      get: (bucket, name) => (...args: any[]) => {
        if (name === "list" && args[0]?.prefix?.startsWith("frames/nord/")) throw new Error("list: Internal error (10001)");
        return (bucket as any)[name](...args);
      },
    });
    vi.spyOn(console, "error").mockImplementation(() => {});
    const later = createScheduledController({ scheduledTime: new Date(Date.now() + 31 * DAY) });

    await expect(worker.scheduled(later, { ...env, PHOTOS: failingForNord } as Env)).rejects.toThrow("nord");

    expect(await leftBehind("sued")).toBe(false);
    expect(await leftBehind("nord")).toBe(true);
    vi.restoreAllMocks();
  });
});
