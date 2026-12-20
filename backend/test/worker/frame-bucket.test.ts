import { env } from "cloudflare:test";
import { describe, expect, it } from "vitest";
import { frameBucket, readFrames } from "../../src/frames";

const all = async () => (await env.PHOTOS.list()).objects.map((obj) => obj.key).sort();

describe("A Frame's bucket", () => {
  const nord = () => frameBucket(env.PHOTOS, "nord");
  const sued = () => frameBucket(env.PHOTOS, "sued");

  it("stores, reads and deletes under frames/<id>/, and gives keys back without it", async () => {
    const put = await nord().put("photos/1/original", "bytes", { customMetadata: { from: "Luca" } });
    expect(put?.key).toBe("photos/1/original");
    expect(put?.customMetadata).toEqual({ from: "Luca" });
    expect(await all()).toEqual(["frames/nord/photos/1/original"]);

    const got = await nord().get("photos/1/original");
    expect(got?.key).toBe("photos/1/original");
    expect(await got?.text()).toBe("bytes");
    expect(got?.uploaded).toBeInstanceOf(Date);
    expect((await nord().head("photos/1/original"))?.customMetadata).toEqual({ from: "Luca" });

    await nord().delete("photos/1/original");
    expect(await all()).toEqual([]);
  });

  it("deletes a list of keys", async () => {
    for (const key of ["a", "b", "c"]) await nord().put(key, key);
    await nord().delete(["a", "b"]);
    expect(await all()).toEqual(["frames/nord/c"]);
  });

  it("keeps conditional writes and reads as they are", async () => {
    const first = await nord().put("next-photo-id", "1", { onlyIf: { etagDoesNotMatch: "*" } });
    expect(first).not.toBeNull();
    expect(await nord().put("next-photo-id", "9", { onlyIf: { etagDoesNotMatch: "*" } })).toBeNull();
    expect(await nord().put("next-photo-id", "2", { onlyIf: { etagMatches: first!.etag } })).not.toBeNull();
    expect(await (await nord().get("next-photo-id"))?.text()).toBe("2");

    const unchanged = await nord().get("next-photo-id", { onlyIf: { etagDoesNotMatch: (await nord().head("next-photo-id"))!.etag } });
    expect(unchanged).not.toBeNull();
    expect(unchanged && "body" in unchanged).toBe(false);
  });

  it("lists only its own objects, with their keys as it knows them and their details", async () => {
    await nord().put("photos/1/original", "n", { customMetadata: { from: "Nord" } });
    await sued().put("photos/1/original", "s", { customMetadata: { from: "Süd" } });
    await env.PHOTOS.put("firmware/current.json", "{}");

    const page = await nord().list({ prefix: "photos/", include: ["customMetadata"] });
    expect(page.objects.map((obj) => [obj.key, obj.customMetadata])).toEqual([["photos/1/original", { from: "Nord" }]]);
    expect(page.objects[0]!.uploaded).toBeInstanceOf(Date);
    expect((await nord().list()).objects.map((obj) => obj.key)).toEqual(["photos/1/original"]);
    expect(await nord().get("../sued/photos/1/original")).toBeNull();
  });

  it("goes through a list page by page", async () => {
    for (const key of ["a", "b", "c"]) await nord().put(key, key);
    await sued().put("d", "d");
    const keys: string[] = [];
    let cursor: string | undefined;
    do {
      const page = await nord().list({ limit: 2, cursor });
      keys.push(...page.objects.map((obj) => obj.key));
      cursor = page.truncated ? page.cursor : undefined;
    } while (cursor);
    expect(keys).toEqual(["a", "b", "c"]);
  });

  it("refuses to list past its prefix", async () => {
    await expect(nord().list({ startAfter: "a" })).rejects.toThrow();
    await expect(nord().list({ delimiter: "/" })).rejects.toThrow();
  });

  it("has nothing else to reach the bucket with", () => {
    const bucket = nord() as unknown as Record<string, unknown>;
    expect(Object.keys(bucket).sort()).toEqual(["delete", "get", "head", "list", "put"]);
    expect(bucket.createMultipartUpload).toBeUndefined();
  });

  it("is refused for an id that isn't one", () => {
    expect(() => frameBucket(env.PHOTOS, "../firmware")).toThrow();
    expect(() => frameBucket(env.PHOTOS, "")).toThrow();
  });
});

describe("Reading FRAMES", () => {
  const nord = { id: "nord", name: "Oma & Opa Nord", key: "Kx7-secret-key", password: "Grüße-geheim" };
  const sued = { id: "sued", name: "Oma & Opa Süd", key: "Qz9-secret-key", password: "Apfel-geheim" };

  it("gives the Frames, with only the known fields", () => {
    expect(readFrames(JSON.stringify([{ ...nord, extra: 1 }, sued]))).toEqual([nord, sued]);
  });

  it.each([
    ["two equal keys", [nord, { ...sued, key: nord.key }], "sued's key", "nord's key"],
    ["two equal passwords", [nord, { ...sued, password: nord.password }], "sued's password", "nord's password"],
    ["a key equal to a password", [nord, { ...sued, key: encodeURIComponent(nord.password) }], "sued's key", "nord's password"],
    ["a shared id", [nord, { ...sued, id: "nord" }], "Frame 2", "nord"],
  ])("names what is wrong with %s, but no secret", (_name, list, ...named) => {
    const reason = readFrames(JSON.stringify(list));
    expect(typeof reason).toBe("string");
    for (const part of named) expect(reason).toContain(part);
    for (const secret of [nord.key, nord.password, encodeURIComponent(nord.password), sued.key, sued.password]) {
      expect(reason).not.toContain(secret);
    }
  });
});
