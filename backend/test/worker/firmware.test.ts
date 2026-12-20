import { env, SELF } from "cloudflare:test";
import { describe, expect, it } from "vitest";

const BASE = "https://frame.test";
const FIRST = "a1".repeat(32);
const SECOND = "b2".repeat(32);

function frame(path: string, key = "test-frame-key") {
  return SELF.fetch(`${BASE}/api/frame/firmware${path}`, { headers: { authorization: `Bearer ${key}` } });
}

// What tools/publish_firmware.py does.
async function publish(version: string, bytes: Uint8Array) {
  await env.PHOTOS.put(`firmware/${version}.bin`, bytes);
  await env.PHOTOS.put("firmware/current.json", JSON.stringify({ version, size: bytes.byteLength }));
}

describe("The current firmware", () => {
  it("is 404 before any was published", async () => {
    expect((await frame("")).status).toBe(404);
  });

  it("is the version published last, with its size", async () => {
    await publish(FIRST, new Uint8Array(10));
    await publish(SECOND, new Uint8Array(20));
    const res = await frame("");
    expect(res.status).toBe(200);
    expect(await res.json()).toEqual({ version: SECOND, size: 20 });
  });

  it("is refused without the Frame's secret key", async () => {
    await publish(FIRST, new Uint8Array(10));
    expect((await frame("", "wrong-key")).status).toBe(401);
  });
});

describe("Downloading a firmware", () => {
  it("returns exactly the published bytes", async () => {
    await publish(FIRST, new Uint8Array([0xe9, 1, 2, 3]));
    const res = await frame(`/${FIRST}`);
    expect(res.status).toBe(200);
    expect(res.headers.get("content-type")).toBe("application/octet-stream");
    expect([...new Uint8Array(await res.arrayBuffer())]).toEqual([0xe9, 1, 2, 3]);
  });

  it("still returns an older version, for a download that began before a newer one came", async () => {
    await publish(FIRST, new Uint8Array([1]));
    await publish(SECOND, new Uint8Array([2]));
    expect((await frame(`/${FIRST}`)).status).toBe(200);
  });

  it("is 404 for a version that was never published", async () => {
    expect((await frame(`/${FIRST}`)).status).toBe(404);
  });

  it("is refused without the Frame's secret key", async () => {
    await publish(FIRST, new Uint8Array(10));
    expect((await frame(`/${FIRST}`, "wrong-key")).status).toBe(401);
  });
});

describe("The firmware in the Frame Status", () => {
  function checkIn(body: unknown) {
    return SELF.fetch(`${BASE}/api/frame/check-in`, {
      method: "POST",
      headers: { authorization: "Bearer test-frame-key", "content-type": "application/json" },
      body: JSON.stringify(body),
    });
  }
  async function status() {
    const res = await SELF.fetch(`${BASE}/api/frame-status`, {
      headers: { authorization: "Bearer test-family-password" },
    });
    return (await res.json<any>()).status;
  }

  it("is the version the Frame reported", async () => {
    expect((await checkIn({ power: "mains", showing: null, firmware: FIRST })).status).toBe(200);
    expect((await status()).firmware).toBe(FIRST);
  });

  it("is null for a Frame whose firmware doesn't report it yet", async () => {
    expect((await checkIn({ power: "mains", showing: null })).status).toBe(200);
    expect((await status()).firmware).toBeNull();
  });

  it("must be a version", async () => {
    expect((await checkIn({ power: "mains", showing: null, firmware: "1.0" })).status).toBe(400);
  });
});
