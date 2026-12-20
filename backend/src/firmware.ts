// Firmware for the Frame's nightly update. tools/publish_firmware.py puts it in
// the bucket: first the file, then current.json, which makes it the one to run.

export interface Firmware {
  version: string; // SHA-256 of the build, in hex
  size: number; // bytes
}

export const isVersion = (value: unknown): value is string =>
  typeof value === "string" && /^[0-9a-f]{64}$/.test(value);

export async function currentFirmware(bucket: R2Bucket): Promise<Firmware | null> {
  const obj = await bucket.get("firmware/current.json");
  return obj ? obj.json<Firmware>() : null;
}

export async function getFirmware(bucket: R2Bucket, version: string): Promise<ReadableStream | null> {
  const obj = await bucket.get(`firmware/${version}.bin`);
  return obj?.body ?? null;
}
