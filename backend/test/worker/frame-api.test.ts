import { SELF } from "cloudflare:test";
import { describe, expect, it } from "vitest";

const BASE = "https://frame.test";

function checkIn(body: unknown, key = "test-frame-key") {
  return SELF.fetch(`${BASE}/api/frame/check-in`, {
    method: "POST",
    headers: { authorization: `Bearer ${key}`, "content-type": "application/json" },
    body: JSON.stringify(body),
  });
}

const CROP_BYTES = 192_000;

function crop(fill: number) {
  return new Blob([new Uint8Array(CROP_BYTES).fill(fill)]);
}

function sendPhoto(
  fields: { from: string; caption?: string; landscape?: Blob; portrait?: Blob; original?: Blob },
  password = "test-family-password",
) {
  const form = new FormData();
  form.set("from", fields.from);
  if (fields.caption !== undefined) form.set("caption", fields.caption);
  form.set("landscape", fields.landscape ?? crop(0x11));
  form.set("portrait", fields.portrait ?? crop(0x22));
  form.set("original", fields.original ?? new Blob([new Uint8Array([0xff, 0xd8, 0xff])], { type: "image/jpeg" }));
  return SELF.fetch(`${BASE}/api/photos`, {
    method: "POST",
    headers: { authorization: `Bearer ${password}` },
    body: form,
  });
}

describe("Frame check-in", () => {
  it("is refused without the Frame's secret key", async () => {
    const res = await checkIn({ power: "mains", showing: null }, "wrong-key");
    expect(res.status).toBe(401);
  });

  it("returns no Photos, the schedule values and the time when nothing was sent yet", async () => {
    const res = await checkIn({ power: "mains", showing: null });
    expect(res.status).toBe(200);
    const body = await res.json<any>();
    expect(body.photos).toEqual([]);
    // PRODUCT.md, "Schedule". 0 means paused.
    expect(body.schedule).toEqual({
      mains: { checkEveryMinutes: 15, slideshowEveryMinutes: 180 },
      battery: { checkEveryMinutes: 120, slideshowEveryMinutes: 0 },
      quietHours: { from: "22:00", to: "07:00" },
      timezone: "CET-1CEST,M3.5.0,M10.5.0/3",
    });
    expect(Math.abs(body.time - Date.now() / 1000)).toBeLessThan(60);
  });

  it("lists a Photo a Family Member sent, with their name and Caption", async () => {
    const sent = await sendPhoto({ from: "Luca", caption: "Christmas at home" });
    expect(sent.status).toBe(201);
    const { id } = await sent.json<any>();

    const body = await (await checkIn({ power: "mains", showing: null })).json<any>();
    expect(body.photos).toEqual([{ id, from: "Luca", caption: "Christmas at home", version: expect.any(String) }]);
  });
});

describe("Frame check-in, several Photos", () => {
  it("lists them oldest first, each newer one with a higher id", async () => {
    for (const from of ["Anna", "Ben", "Clara"]) {
      expect((await sendPhoto({ from })).status).toBe(201);
    }
    const body = await (await checkIn({ power: "mains", showing: null })).json<any>();
    expect(body.photos.map((p: any) => p.from)).toEqual(["Anna", "Ben", "Clara"]);
    const ids = body.photos.map((p: any) => p.id);
    expect(ids[0]).toBeLessThan(ids[1]);
    expect(ids[1]).toBeLessThan(ids[2]);
  });
});

function getCrop(id: number, orientation: string, key = "test-frame-key") {
  return SELF.fetch(`${BASE}/api/frame/photos/${id}/${orientation}`, {
    headers: { authorization: `Bearer ${key}` },
  });
}

describe("Frame Crop download", () => {
  it("returns the exact ready-to-draw bytes sent for each Orientation", async () => {
    const sent = await sendPhoto({ from: "Luca", landscape: crop(0x0b), portrait: crop(0xd0) });
    const { id } = await sent.json<any>();

    for (const [orientation, fill] of [["landscape", 0x0b], ["portrait", 0xd0]] as const) {
      const res = await getCrop(id, orientation);
      expect(res.status).toBe(200);
      expect(res.headers.get("content-type")).toBe("application/octet-stream");
      const bytes = new Uint8Array(await res.arrayBuffer());
      expect(bytes.byteLength).toBe(192_000);
      expect(bytes.every((b) => b === fill)).toBe(true);
    }
  });

  it("is refused without the Frame's secret key", async () => {
    const { id } = await (await sendPhoto({ from: "Luca" })).json<any>();
    expect((await getCrop(id, "landscape", "wrong-key")).status).toBe(401);
  });
});

describe("Sending a Photo", () => {
  it("is refused without the family password", async () => {
    const res = await sendPhoto({ from: "Luca" }, "wrong-password");
    expect(res.status).toBe(401);
  });

  it("is refused when a Crop is not exactly 192,000 bytes, and nothing is stored", async () => {
    const short = new Blob([new Uint8Array(191_999)]);
    expect((await sendPhoto({ from: "Luca", landscape: short })).status).toBe(400);
    expect((await sendPhoto({ from: "Luca", portrait: short })).status).toBe(400);

    const body = await (await checkIn({ power: "mains", showing: null })).json<any>();
    expect(body.photos).toEqual([]);
  });

  it("gives Photos sent at the same moment each their own id", async () => {
    const replies = await Promise.all(
      Array.from({ length: 5 }, (_, i) => sendPhoto({ from: `Member ${i}` })),
    );
    const ids = await Promise.all(replies.map(async (res) => (await res.json<any>()).id));

    expect([...ids].sort()).toEqual([1, 2, 3, 4, 5]);
    const body = await (await checkIn({ power: "mains", showing: null })).json<any>();
    expect(body.photos.map((p: any) => p.id)).toEqual([1, 2, 3, 4, 5]);
  });

  it("is refused with a reason when the body isn't a form", async () => {
    const res = await SELF.fetch(`${BASE}/api/photos`, {
      method: "POST",
      headers: { authorization: "Bearer test-family-password", "content-type": "application/json" },
      body: "{}",
    });
    expect(res.status).toBe(400);
    expect(await res.text()).not.toBe("");
  });

  it("is refused without the Family Member's name", async () => {
    expect((await sendPhoto({ from: "   " })).status).toBe(400);
  });

  it("is refused when the original is over 10 MB, and nothing is stored", async () => {
    const huge = new Blob([new Uint8Array(10 * 1024 * 1024 + 1)], { type: "image/jpeg" });
    expect((await sendPhoto({ from: "Luca", original: huge })).status).toBe(400);

    const res = await sendPhoto({ from: "Luca" });
    expect(await res.json()).toEqual({ id: 1 });
  });

  it("is refused by its length alone when far too large, without being read into memory", async () => {
    const res = await SELF.fetch(`${BASE}/api/photos`, {
      method: "POST",
      headers: { authorization: "Bearer test-family-password", "content-type": "multipart/form-data; boundary=x" },
      body: new Uint8Array(11 * 1024 * 1024), // not a form, which only reading it would show
    });
    expect(res.status).toBe(400);
    expect(await res.text()).toBe("original must be at most 10 MB");
  });

  it("is refused when the name is over 40 characters or the Caption over 100, and nothing is stored", async () => {
    expect((await sendPhoto({ from: "L".repeat(41) })).status).toBe(400);
    expect((await sendPhoto({ from: "Luca", caption: "c".repeat(101) })).status).toBe(400);

    const res = await sendPhoto({ from: "L".repeat(40), caption: "c".repeat(100) });
    expect(res.status).toBe(201);
    expect(await res.json()).toEqual({ id: 1 });
  });

  it("stores the name and Caption without surrounding spaces", async () => {
    await sendPhoto({ from: " Luca ", caption: "  Christmas at home \n" });
    const body = await (await checkIn({ power: "mains", showing: null })).json<any>();
    expect(body.photos[0]).toMatchObject({ from: "Luca", caption: "Christmas at home" });
  });
});

function getFrameStatus(password = "test-family-password") {
  return SELF.fetch(`${BASE}/api/frame-status`, {
    headers: { authorization: `Bearer ${password}` },
  });
}

describe("Frame Status", () => {
  it("is unknown before the Frame first checks in", async () => {
    const res = await getFrameStatus();
    expect(res.status).toBe(200);
    expect(await res.json()).toEqual({ frame: { id: "nord", name: "Oma & Opa Nord" }, status: null });
  });

  it("is what the Frame reported at its last check-in, with the time", async () => {
    await checkIn({ power: "mains", showing: null });
    await checkIn({ power: "battery", showing: 7 });

    const { status } = await (await getFrameStatus()).json<any>();
    expect(status).toMatchObject({ power: "battery", showing: 7 });
    expect(Math.abs(status.lastCheckIn - Date.now() / 1000)).toBeLessThan(60);
  });

  it("is refused without the family password", async () => {
    expect((await getFrameStatus("wrong-password")).status).toBe(401);
  });

  it("keeps the last good report when a check-in sends nonsense", async () => {
    await checkIn({ power: "mains", showing: 3 });
    for (const bad of [{ power: "solar", showing: 3 }, { power: "mains", showing: "3" }, {}, "x"]) {
      expect((await checkIn(bad)).status).toBe(400);
    }
    const { status } = await (await getFrameStatus()).json<any>();
    expect(status).toMatchObject({ power: "mains", showing: 3 });
  });
});

describe("Guessing the family password", () => {
  const tryPassword = (password: string, ip: string) =>
    SELF.fetch(`${BASE}/api/frame-status`, {
      headers: { authorization: `Bearer ${password}`, "cf-connecting-ip": ip },
    });

  it("is stopped after 100 tries a minute from one address, even once the guess is right", async () => {
    // Minutes are counted by the clock, so up to 200 tries fit around a full one.
    let tries = 0;
    while (tries <= 200 && (await tryPassword(`guess-${tries}`, "203.0.113.7")).status === 401) tries++;
    expect(tries).toBeGreaterThanOrEqual(100);
    expect(tries).toBeLessThanOrEqual(200);

    expect((await tryPassword("test-family-password", "203.0.113.7")).status).toBe(429);
    expect((await tryPassword("test-family-password", "203.0.113.8")).status).toBe(200);
  });
});
