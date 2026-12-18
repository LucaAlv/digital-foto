import { describe, expect, it } from "vitest";
import { addPhoto, type NewPhoto } from "../../src/photos";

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
