import { env } from "cloudflare:test";
import { describe, expect, it } from "vitest";
import { addPhoto, getCrop, listPhotos, type NewPhoto } from "../../src/photos";

// R2 allows about one write per second to the same key and throws above that
// (Miniflare doesn't), so a stand-in bucket plays the throttling.
function throttlingBucket(counterRefusals: number) {
  const stored = new Map<string, string>();
  let refusalsLeft = counterRefusals;
  const bucket = {
    async get(key: string) {
      const value = stored.get(key);
      return value === undefined ? null : { etag: value, text: async () => value };
    },
    async put(key: string, value: unknown) {
      if (key === "next-photo-id" && refusalsLeft > 0) {
        refusalsLeft--;
        throw new Error("put: We encountered rate limiting. (10058)");
      }
      stored.set(key, typeof value === "string" ? value : "bytes");
      return {};
    },
  };
  return { bucket: bucket as unknown as R2Bucket, stored };
}

const photo: NewPhoto = {
  from: "Luca",
  caption: "",
  landscape: new ArrayBuffer(8),
  portrait: new ArrayBuffer(8),
  original: new ArrayBuffer(8),
  originalType: "image/jpeg",
};
const noWait = async () => {};

describe("Taking the next Photo id", () => {
  it("waits and tries again when R2 throttles the counter", async () => {
    const { bucket, stored } = throttlingBucket(2);

    expect(await addPhoto(bucket, photo, { wait: noWait })).toBe(1);
    expect(stored.get("next-photo-id")).toBe("2");
  });

  it("gives up after a few tries rather than waiting forever", async () => {
    const { bucket, stored } = throttlingBucket(Infinity);

    await expect(addPhoto(bucket, photo, { wait: noWait })).rejects.toThrow("rate limiting");
    expect(stored.size).toBe(0);
  });
});

describe("Sending a stored Photo again with other Crops", () => {
  const crop = (text: string) => new TextEncoder().encode(text).buffer as ArrayBuffer;
  const first = { ...photo, key: "0123456789abcdef", caption: "first", landscape: crop("L1"), portrait: crop("P1") };
  const second = { ...first, caption: "second", landscape: crop("L2"), portrait: crop("P2") };

  async function onTheFrame() {
    const [{ id, caption }] = await listPhotos(env.PHOTOS);
    const read = async (orientation: "landscape" | "portrait") =>
      new Response(await getCrop(env.PHOTOS, id, orientation)).text();
    return [caption, await read("landscape"), await read("portrait")];
  }

  // The real bucket, except that storing this one thing fails.
  function failingAt(refused: unknown) {
    return new Proxy(env.PHOTOS, {
      get: (bucket, name) => (...args: unknown[]) => {
        if (name === "put" && args[1] === refused) throw new Error("put: Internal error (10001)");
        return (bucket as any)[name](...args);
      },
    });
  }

  it("replaces all of it", async () => {
    await addPhoto(env.PHOTOS, first);
    await addPhoto(env.PHOTOS, second);
    expect(await onTheFrame()).toEqual(["second", "L2", "P2"]);
  });

  it("changes nothing when it fails partway", async () => {
    await addPhoto(env.PHOTOS, first);
    await expect(addPhoto(failingAt(second.portrait), second)).rejects.toThrow("Internal error");
    expect(await onTheFrame()).toEqual(["first", "L1", "P1"]);
  });
});
