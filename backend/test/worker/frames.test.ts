import { createScheduledController, env, SELF } from "cloudflare:test";
import { describe, expect, it, vi } from "vitest";
import worker from "../../src/index";

// Two Frames in FRAMES (vitest.config.ts). With one Frame's password or key,
// nothing of the other's may be reached.

const BASE = "https://frame.test";
const CROP_BYTES = 192_000;
const UPLOAD_KEY = "0123456789abcdef0123456789abcdef";

const NORD = { id: "nord", name: "Oma & Opa Nord", key: "test-frame-key", password: "test-family-password" };
const SUED = { id: "sued", name: "Oma & Opa Süd", key: "other-frame-key", password: "other-family-password" };
type Frame = typeof NORD;
const BOTH = [
  { own: NORD, other: SUED },
  { own: SUED, other: NORD },
];

function family(frame: Frame, method: string, path: string, body?: BodyInit) {
  return SELF.fetch(BASE + path, { method, headers: { authorization: `Bearer ${frame.password}` }, body });
}

function frameRequest(frame: Frame, method: string, path: string, body?: unknown) {
  return SELF.fetch(BASE + path, {
    method,
    headers: { authorization: `Bearer ${frame.key}` },
    body: body === undefined ? undefined : JSON.stringify(body),
  });
}

async function send(frame: Frame, fields: { fill: number; from?: string; key?: string }): Promise<number> {
  const form = new FormData();
  form.set("from", fields.from ?? "Luca");
  if (fields.key !== undefined) form.set("key", fields.key);
  form.set("landscape", new Blob([new Uint8Array(CROP_BYTES).fill(fields.fill)]));
  form.set("portrait", new Blob([new Uint8Array(CROP_BYTES).fill(fields.fill)]));
  form.set("original", new Blob([new Uint8Array([0xff, 0xd8, 0xff])], { type: "image/jpeg" }));
  const res = await family(frame, "POST", "/api/photos", form);
  expect(res.status).toBe(201);
  return (await res.json<{ id: number }>()).id;
}

const checkIn = async (frame: Frame, showing: number | null = null) => {
  const res = await frameRequest(frame, "POST", "/api/frame/check-in", { power: "mains", showing });
  expect(res.status).toBe(200);
  return res.json<{ photos: { id: number; from: string }[]; schedule: any }>();
};
const album = async (frame: Frame) => {
  const res = await family(frame, "GET", "/api/photos");
  expect(res.status).toBe(200);
  return res.json<{ photos: { id: number; from: string }[]; trash: { id: number }[] }>();
};
const firstByte = async (res: Response) => new Uint8Array(await res.arrayBuffer())[0];

describe.each(BOTH)("With $own.id's password", ({ own, other }) => {
  it("All Photos lists only that Frame's Photos, and the trash only its own", async () => {
    await send(own, { fill: 0x11, from: "Own" });
    const deleted = await send(other, { fill: 0x22, from: "Other" });
    await send(other, { fill: 0x33, from: "Other" });
    await family(other, "DELETE", `/api/photos/${deleted}`);

    expect(await album(own)).toEqual({ photos: [expect.objectContaining({ from: "Own" })], trash: [] });
  });

  it("each Frame's Photo 1 shows that Frame's own Crop", async () => {
    expect(await send(own, { fill: 0x11 })).toBe(1);
    expect(await send(other, { fill: 0x22 })).toBe(1);

    expect(await firstByte(await family(own, "GET", "/api/photos/1/landscape"))).toBe(0x11);
    expect(await firstByte(await family(other, "GET", "/api/photos/1/landscape"))).toBe(0x22);
  });

  it("another Frame's Photo can't be loaded, deleted or restored", async () => {
    await send(other, { fill: 0x22 });
    const trashed = await send(other, { fill: 0x33 });
    await family(other, "DELETE", `/api/photos/${trashed}`);

    for (const orientation of ["landscape", "portrait"]) {
      expect((await family(own, "GET", `/api/photos/1/${orientation}`)).status).toBe(404);
    }
    expect((await family(own, "DELETE", "/api/photos/1")).status).toBe(404);
    expect((await family(own, "POST", `/api/photos/${trashed}/restore`)).status).toBe(404);

    const { photos, trash } = await album(other);
    expect(photos.map((photo) => photo.id)).toEqual([1]);
    expect(trash.map((photo) => photo.id)).toEqual([trashed]);
  });

  it("Settings read and change only that Frame's", async () => {
    const changed = { slideshowEveryMinutes: 60, checkEveryMinutes: 30, quietHours: { from: "21:30", to: "08:00" } };
    expect((await family(other, "PUT", "/api/settings", JSON.stringify(changed))).status).toBe(204);

    const ownSettings = await (await family(own, "GET", "/api/settings")).json();
    expect(ownSettings).toEqual({ slideshowEveryMinutes: 180, checkEveryMinutes: 15, quietHours: { from: "22:00", to: "07:00" } });

    const ownChange = { ...changed, slideshowEveryMinutes: 0 };
    expect((await family(own, "PUT", "/api/settings", JSON.stringify(ownChange))).status).toBe(204);
    expect(await (await family(other, "GET", "/api/settings")).json()).toEqual(changed);
    expect((await checkIn(other)).schedule.mains).toEqual({ checkEveryMinutes: 30, slideshowEveryMinutes: 60 });
    expect((await checkIn(own)).schedule.mains).toEqual({ checkEveryMinutes: 30, slideshowEveryMinutes: 0 });
  });

  it("the Frame Status is that Frame's own, with its id and name", async () => {
    await checkIn(other, 5);

    const before = await (await family(own, "GET", "/api/frame-status")).json();
    expect(before).toEqual({ frame: { id: own.id, name: own.name }, status: null });

    await checkIn(own, 2);
    const ownStatus = await (await family(own, "GET", "/api/frame-status")).json<any>();
    const otherStatus = await (await family(other, "GET", "/api/frame-status")).json<any>();
    expect(ownStatus).toMatchObject({ frame: { id: own.id, name: own.name }, status: { showing: 2 } });
    expect(otherStatus).toMatchObject({ frame: { id: other.id, name: other.name }, status: { showing: 5 } });
  });
});

describe.each(BOTH)("With $own.id's key", ({ own, other }) => {
  it("the check-in lists only that Frame's Photos", async () => {
    await send(own, { fill: 0x11, from: "Own" });
    await send(other, { fill: 0x22, from: "Other" });
    await send(other, { fill: 0x33, from: "Other" });

    expect((await checkIn(own)).photos).toEqual([expect.objectContaining({ id: 1, from: "Own" })]);
  });

  it("a Crop only the other Frame has is not found, and Photo 1 is its own", async () => {
    await send(own, { fill: 0x11 });
    await send(other, { fill: 0x22 });
    await send(other, { fill: 0x33 });

    expect((await frameRequest(own, "GET", "/api/frame/photos/2/landscape")).status).toBe(404);
    expect(await firstByte(await frameRequest(own, "GET", "/api/frame/photos/1/landscape"))).toBe(0x11);
  });
});

describe("A Photo sent to both Frames with the same upload key", () => {
  it("is two Photos, each in its own Frame with its own id", async () => {
    await send(SUED, { fill: 0x44 });
    const nord = await send(NORD, { fill: 0x11, key: UPLOAD_KEY });
    const sued = await send(SUED, { fill: 0x11, key: UPLOAD_KEY });

    expect(nord).toBe(1);
    expect(sued).toBe(2);
    expect((await checkIn(NORD)).photos.map((photo) => photo.id)).toEqual([1]);
    expect((await checkIn(SUED)).photos.map((photo) => photo.id)).toEqual([1, 2]);
  });

  it("is still on the other Frame after it is deleted from one", async () => {
    const nord = await send(NORD, { fill: 0x11, key: UPLOAD_KEY });
    const sued = await send(SUED, { fill: 0x11, key: UPLOAD_KEY });

    expect((await family(NORD, "DELETE", `/api/photos/${nord}`)).status).toBe(204);

    expect((await checkIn(NORD)).photos).toEqual([]);
    expect((await checkIn(SUED)).photos.map((photo) => photo.id)).toEqual([sued]);
  });

  it("sent again to one Frame, leaves the other's as it was", async () => {
    await send(NORD, { fill: 0x11, key: UPLOAD_KEY });
    await send(SUED, { fill: 0x11, key: UPLOAD_KEY, from: "First" });
    await family(SUED, "DELETE", "/api/photos/1");

    await send(NORD, { fill: 0x55, key: UPLOAD_KEY, from: "Again" });

    expect(await firstByte(await family(SUED, "GET", "/api/photos/1/landscape"))).toBe(0x11);
    expect(await album(SUED)).toMatchObject({ photos: [], trash: [{ id: 1, from: "First" }] });
    expect(await album(NORD)).toMatchObject({ photos: [{ id: 1, from: "Again" }], trash: [] });
  });
});

describe.each([NORD, SUED])("A Frame's key and its family password ($id)", (frame) => {
  const familyRoutes = [
    ["POST", "/api/photos"],
    ["GET", "/api/photos"],
    ["GET", "/api/photos/1/landscape"],
    ["DELETE", "/api/photos/1"],
    ["POST", "/api/photos/1/restore"],
    ["GET", "/api/frame-status"],
    ["GET", "/api/settings"],
    ["PUT", "/api/settings"],
  ];
  const frameRoutes = [
    ["POST", "/api/frame/check-in"],
    ["GET", "/api/frame/photos/1/landscape"],
    ["GET", "/api/frame/firmware"],
    ["GET", `/api/frame/firmware/${"a1".repeat(32)}`],
  ];
  const withToken = (token: string, method: string, path: string) =>
    SELF.fetch(BASE + path, { method, headers: { authorization: `Bearer ${token}` } });

  it("no key opens one of its family routes, and no password one of its Frame's routes", async () => {
    await send(frame, { fill: 0x11 });
    for (const { key, password } of [NORD, SUED]) {
      for (const [method, path] of familyRoutes) expect((await withToken(key, method, path)).status).toBe(401);
      for (const [method, path] of frameRoutes) expect((await withToken(password, method, path)).status).toBe(401);
    }
    expect((await checkIn(frame)).photos).toHaveLength(1);
  });

  it("the key reaches the firmware, which is the same for every Frame", async () => {
    const version = "a1".repeat(32);
    await env.PHOTOS.put(`firmware/${version}.bin`, new Uint8Array([0xe9, 1]));
    await env.PHOTOS.put("firmware/current.json", JSON.stringify({ version, size: 2 }));

    expect(await (await frameRequest(frame, "GET", "/api/frame/firmware")).json()).toEqual({ version, size: 2 });
    const res = await frameRequest(frame, "GET", `/api/frame/firmware/${version}`);
    expect([...new Uint8Array(await res.arrayBuffer())]).toEqual([0xe9, 1]);
  });
});

describe("A preview", () => {
  it("is kept by the phone apart for each password, since every Frame has a Photo 1", async () => {
    await send(NORD, { fill: 0x11 });
    const res = await family(NORD, "GET", "/api/photos/1/landscape");
    expect(res.headers.get("vary")?.toLowerCase()).toBe("authorization");
  });
});

// The same two Frames, written out, so one thing at a time can be broken.
const nord = { id: "nord", name: "Oma & Opa Nord", key: "test-frame-key", password: "test-family-password" };
const sued = { id: "sued", name: "Oma & Opa Süd", key: "other-frame-key", password: "other-family-password" };
const unusable: [string, string | undefined][] = [
  ["not set", undefined],
  ["empty", ""],
  ["not JSON", "[{ nope"],
  ["an object, not a list", JSON.stringify(nord)],
  ["an empty list", "[]"],
  ["a list with something that isn't a Frame", JSON.stringify([nord, "sued"])],
  ["an id with a slash", JSON.stringify([nord, { ...sued, id: "a/b" }])],
  ["an empty id", JSON.stringify([nord, { ...sued, id: "" }])],
  ["an id in capitals", JSON.stringify([nord, { ...sued, id: "Sued" }])],
  ["a shared id", JSON.stringify([nord, { ...sued, id: "nord" }])],
  ["two equal keys", JSON.stringify([nord, { ...sued, key: nord.key }])],
  ["two equal passwords", JSON.stringify([nord, { ...sued, password: nord.password }])],
  ["a key equal to another Frame's password", JSON.stringify([nord, { ...sued, key: nord.password }])],
  [
    "a key equal to another Frame's password as it is sent",
    JSON.stringify([{ ...nord, password: "Grüße" }, { ...sued, key: "Gr%C3%BC%C3%9Fe" }]),
  ],
  ["a key equal to its own Frame's password", JSON.stringify([nord, { ...sued, key: sued.password }])],
  ["a password that can't be sent", JSON.stringify([nord, { ...sued, password: "\ud800" }])],
  ["a key with a space", JSON.stringify([nord, { ...sued, key: "other frame key" }])],
  ["a key that isn't ASCII", JSON.stringify([nord, { ...sued, key: "other-frame-kéy" }])],
  ["a password that isn't text", JSON.stringify([nord, { ...sued, password: {} }])],
  ["an empty password", JSON.stringify([nord, { ...sued, password: "" }])],
  ["a key that isn't text", JSON.stringify([nord, { ...sued, key: 123 }])],
  ["an id that isn't text", JSON.stringify([nord, { ...sued, id: 7 }])],
  ["no name", JSON.stringify([nord, { ...sued, name: undefined }])],
  ["a name that is only spaces", JSON.stringify([nord, { ...sued, name: "  " }])],
  ["a name over 40 characters", JSON.stringify([nord, { ...sued, name: "x".repeat(41) }])],
];

describe.each(unusable)("With FRAMES %s", (_name, FRAMES) => {
  const withFrames = { ...env, FRAMES } as Env;
  const request = (path: string, token: string, method = "GET", ip = "203.0.113.9") =>
    new Request(BASE + path, { method, headers: { authorization: `Bearer ${token}`, "cf-connecting-ip": ip } });

  it("lets nobody in, with 503 rather than 401, so no phone forgets its password", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    for (const req of [
      request("/api/photos", nord.password),
      request("/api/settings", nord.password),
      request("/api/frame-status", sued.password),
      request("/api/frame/check-in", nord.key, "POST"),
      request("/api/frame/firmware", sued.key),
    ]) {
      expect((await worker.fetch(req as any, withFrames)).status).toBe(503);
    }
    vi.restoreAllMocks();
  });

  it("deletes nothing in the clean-up, and says it failed", async () => {
    await env.PHOTOS.put("frames/nord/uploads/old-upload-key", "1");
    const muchLater = createScheduledController({ scheduledTime: new Date(Date.now() + 1000 * 24 * 60 * 60 * 1000) });
    await expect(worker.scheduled(muchLater, withFrames)).rejects.toThrow("FRAMES");
    expect((await env.PHOTOS.list()).objects.map((obj) => obj.key)).toEqual(["frames/nord/uploads/old-upload-key"]);
  });
});

describe("An unusable FRAMES", () => {
  it("logs the reason, but no key or password", async () => {
    const log = vi.spyOn(console, "error").mockImplementation(() => {});
    const FRAMES = JSON.stringify([nord, { ...sued, password: nord.password }]);
    const req = new Request(`${BASE}/api/photos`, { headers: { authorization: `Bearer ${sued.key}` } });
    await worker.fetch(req as any, { ...env, FRAMES } as Env);
    const logged = log.mock.calls.flat().map(String).join("\n");
    vi.restoreAllMocks();

    expect(logged).toContain("sued's password is the same as nord's password");
    for (const secret of [nord.key, nord.password, sued.key]) expect(logged).not.toContain(secret);
  });

  it("doesn't count against the limit on tries", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const broken = { ...env, FRAMES: "[]" } as Env;
    const req = () =>
      new Request(`${BASE}/api/frame-status`, {
        headers: { authorization: `Bearer ${nord.password}`, "cf-connecting-ip": "203.0.113.10" },
      });
    // Up to 200 tries fit in the limiter's minute (frame-api.test.ts).
    for (let i = 0; i < 201; i++) expect((await worker.fetch(req() as any, broken)).status).toBe(503);
    vi.restoreAllMocks();
    expect((await worker.fetch(req() as any, env as Env)).status).toBe(200);
  });
});
