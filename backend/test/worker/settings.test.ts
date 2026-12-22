import { env, SELF } from "cloudflare:test";
import { describe, expect, it } from "vitest";
import worker from "../../src/index";

const BASE = "https://frame.test";
const FAMILY = "Bearer test-family-password";

const defaults = {
  slideshowEveryMinutes: 180,
  checkEveryMinutes: 15,
  quietHours: { from: "22:00", to: "07:00" },
};
const changed = {
  slideshowEveryMinutes: 60,
  checkEveryMinutes: 30,
  quietHours: { from: "21:30", to: "08:00" },
};

const getSettings = (authorization = FAMILY) => SELF.fetch(`${BASE}/api/settings`, { headers: { authorization } });
const putRaw = (body: string, authorization = FAMILY) =>
  SELF.fetch(`${BASE}/api/settings`, { method: "PUT", headers: { authorization }, body });
const put = (settings: unknown, authorization = FAMILY) => putRaw(JSON.stringify(settings), authorization);

function checkIn() {
  return SELF.fetch(`${BASE}/api/frame/check-in`, {
    method: "POST",
    headers: { authorization: "Bearer test-frame-key" },
    body: JSON.stringify({ power: "mains", showing: null }),
  });
}
const scheduleOnTheFrame = async () => (await (await checkIn()).json<any>()).schedule;

describe("Settings", () => {
  it("are today's schedule until someone saves them", async () => {
    const res = await getSettings();
    expect(res.status).toBe(200);
    expect(await res.json()).toEqual(defaults);
  });

  it("come back as saved, and the next check-in carries them, with battery and timezone unchanged", async () => {
    expect((await put(changed)).status).toBe(204);

    expect(await (await getSettings()).json()).toEqual(changed);
    expect(await scheduleOnTheFrame()).toEqual({
      mains: { checkEveryMinutes: 30, slideshowEveryMinutes: 60 },
      battery: { checkEveryMinutes: 120, slideshowEveryMinutes: 0 },
      quietHours: { from: "21:30", to: "08:00" },
      timezone: "CET-1CEST,M3.5.0,M10.5.0/3",
    });
  });

  it("keep only the known fields", async () => {
    expect((await put({ ...changed, extra: 1, quietHours: { ...changed.quietHours, more: true } })).status).toBe(204);
    expect(await (await getSettings()).json()).toEqual(changed);
    expect((await env.PHOTOS.get("frames/nord/settings.json").then((o) => o!.json())) as unknown).toEqual(changed);
  });

  it.each([
    ["slideshow paused", { slideshowEveryMinutes: 0 }],
    ["slideshow at 30 min", { slideshowEveryMinutes: 30 }],
    ["slideshow at a day", { slideshowEveryMinutes: 1440 }],
    ["check at 5 min", { checkEveryMinutes: 5 }],
    ["check at 4 hours", { checkEveryMinutes: 240 }],
    ["quiet from 18:00", { quietHours: { from: "18:00", to: "07:00" } }],
    ["quiet from 23:59", { quietHours: { from: "23:59", to: "07:00" } }],
    ["quiet from midnight", { quietHours: { from: "00:00", to: "07:00" } }],
    ["quiet to 04:00", { quietHours: { from: "22:00", to: "04:00" } }],
    ["quiet to 12:00", { quietHours: { from: "22:00", to: "12:00" } }],
  ])("accept the edge: %s", async (_name, part) => {
    const settings = { ...defaults, ...part };
    expect((await put(settings)).status).toBe(204);
    expect(await (await getSettings()).json()).toEqual(settings);
  });

  const bad: [string, string, unknown][] = [
    ["slideshowEveryMinutes", "-1", { slideshowEveryMinutes: -1 }],
    ["slideshowEveryMinutes", "1 (below 30)", { slideshowEveryMinutes: 1 }],
    ["slideshowEveryMinutes", "29", { slideshowEveryMinutes: 29 }],
    ["slideshowEveryMinutes", "1441", { slideshowEveryMinutes: 1441 }],
    ["slideshowEveryMinutes", "1.5", { slideshowEveryMinutes: 1.5 }],
    ["slideshowEveryMinutes", '"60"', { slideshowEveryMinutes: "60" }],
    ["slideshowEveryMinutes", "null", { slideshowEveryMinutes: null }],
    ["slideshowEveryMinutes", "missing", { slideshowEveryMinutes: undefined }],
    ["checkEveryMinutes", "0", { checkEveryMinutes: 0 }],
    ["checkEveryMinutes", "4", { checkEveryMinutes: 4 }],
    ["checkEveryMinutes", "241", { checkEveryMinutes: 241 }],
    ["checkEveryMinutes", "1.5", { checkEveryMinutes: 1.5 }],
    ["checkEveryMinutes", '"15"', { checkEveryMinutes: "15" }],
    ["checkEveryMinutes", "null", { checkEveryMinutes: null }],
    ["checkEveryMinutes", "missing", { checkEveryMinutes: undefined }],
    ["quietHours.from", "17:59", { quietHours: { from: "17:59", to: "07:00" } }],
    ["quietHours.from", "01:00", { quietHours: { from: "01:00", to: "07:00" } }],
    ["quietHours.from", "24:00", { quietHours: { from: "24:00", to: "07:00" } }],
    ["quietHours.from", "22:60", { quietHours: { from: "22:60", to: "07:00" } }],
    ["quietHours.from", '"7:00"', { quietHours: { from: "7:00", to: "07:00" } }],
    ["quietHours.from", "a number", { quietHours: { from: 2200, to: "07:00" } }],
    ["quietHours.from", "missing", { quietHours: { to: "07:00" } }],
    ["quietHours.to", "03:59", { quietHours: { from: "22:00", to: "03:59" } }],
    ["quietHours.to", "12:01", { quietHours: { from: "22:00", to: "12:01" } }],
    ["quietHours.to", '"7:00"', { quietHours: { from: "22:00", to: "7:00" } }],
    ["quietHours.to", "24:00", { quietHours: { from: "22:00", to: "24:00" } }],
    ["quietHours.to", "07:60", { quietHours: { from: "22:00", to: "07:60" } }],
    ["quietHours.to", "null", { quietHours: { from: "22:00", to: null } }],
    ["quietHours.to", "missing", { quietHours: { from: "22:00" } }],
    ["quietHours", "missing", { quietHours: undefined }],
    ["quietHours", "null", { quietHours: null }],
    ["quietHours", "a string", { quietHours: "22:00-07:00" }],
  ];

  it.each(bad)("refuse %s = %s, name the setting, and change nothing", async (name, _value, part) => {
    expect((await put(changed)).status).toBe(204);

    const res = await put({ ...changed, ...(part as object) });

    expect(res.status).toBe(400);
    expect(await res.text()).toContain(name);
    expect(await (await getSettings()).json()).toEqual(changed);
    expect((await scheduleOnTheFrame()).mains).toEqual({ checkEveryMinutes: 30, slideshowEveryMinutes: 60 });
  });

  it.each([
    ["null", "null"],
    ["an array", "[]"],
    ["a string", '"settings"'],
    ["not JSON", "{ nope"],
    ["nothing", ""],
  ])("refuse a body that is %s, and change nothing", async (_name, body) => {
    await put(changed);
    expect((await putRaw(body)).status).toBe(400);
    expect(await (await getSettings()).json()).toEqual(changed);
  });

  describe("that are damaged in storage", () => {
    it("give the defaults when it isn't JSON", async () => {
      await put(changed);
      await env.PHOTOS.put("frames/nord/settings.json", "{ not json");

      expect(await (await getSettings()).json()).toEqual(defaults);
      expect((await scheduleOnTheFrame()).mains).toEqual({ checkEveryMinutes: 15, slideshowEveryMinutes: 180 });
      expect((await scheduleOnTheFrame()).quietHours).toEqual({ from: "22:00", to: "07:00" });
    });

    it("give the defaults when one value is bad, rather than a mix", async () => {
      await put(changed);
      await env.PHOTOS.put("frames/nord/settings.json", JSON.stringify({ ...changed, checkEveryMinutes: 0 }));

      expect(await (await getSettings()).json()).toEqual(defaults);
      expect(await scheduleOnTheFrame()).toMatchObject({
        mains: { checkEveryMinutes: 15, slideshowEveryMinutes: 180 },
        quietHours: { from: "22:00", to: "07:00" },
      });
    });
  });

  const unreadable = async () => {
    throw new Error("get: Internal error (10001)");
  };
  it.each([
    ["can't be read", unreadable],
    ["breaks off while it is read", async () => ({ text: unreadable, json: unreadable })],
  ])("make the check-in fail, not fall back to the defaults, when the stored file %s", async (_name, getStored) => {
    await put(changed);
    const broken = new Proxy(env.PHOTOS, {
      get: (bucket, name) => async (...args: unknown[]) => {
        if (name === "get" && args[0] === "frames/nord/settings.json") return getStored();
        return (bucket as any)[name](...args);
      },
    });
    const req = new Request(`${BASE}/api/frame/check-in`, {
      method: "POST",
      headers: { authorization: "Bearer test-frame-key" },
      body: JSON.stringify({ power: "mains", showing: null }),
    });

    await expect(worker.fetch(req as any, { ...env, PHOTOS: broken } as Env)).rejects.toThrow("Internal error");
  });

  describe("without the family password", () => {
    it.each([
      ["a wrong password", "Bearer wrong"],
      ["the Frame's key", "Bearer test-frame-key"],
      ["the other Frame's key", "Bearer other-frame-key"],
      ["no authorization", ""],
    ])("refuse %s on both routes, and change nothing", async (_name, authorization) => {
      await put(changed);

      expect((await getSettings(authorization)).status).toBe(401);
      expect((await put(defaults, authorization)).status).toBe(401);

      expect(await (await getSettings()).json()).toEqual(changed);
    });
  });
});
