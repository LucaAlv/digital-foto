// Frame Status: what the Frame last reported about itself (GLOSSARY.md).
// Overwritten at every check-in, read by the Upload Page.

import { isVersion } from "./firmware";

export interface FrameReport {
  power: "mains" | "battery";
  showing: number | null; // Photo id, or null when nothing is on screen yet
  firmware: string | null; // its version, or null from a Frame that doesn't report it
}

export interface FrameStatus extends FrameReport {
  lastCheckIn: number; // Unix seconds
}

// The Frame's report, checked. Null if it isn't one.
export function readFrameReport(body: unknown): FrameReport | null {
  if (typeof body !== "object" || body === null) return null;
  const { power, showing, firmware = null } = body as Record<string, unknown>;
  if (power !== "mains" && power !== "battery") return null;
  if (showing !== null && !(Number.isInteger(showing) && (showing as number) > 0)) return null;
  if (firmware !== null && !isVersion(firmware)) return null;
  return { power, showing: showing as number | null, firmware };
}

const KEY = "frame-status.json";

export async function saveFrameStatus(bucket: R2Bucket, report: FrameReport): Promise<void> {
  const status: FrameStatus = { ...report, lastCheckIn: Math.floor(Date.now() / 1000) };
  await bucket.put(KEY, JSON.stringify(status));
}

export async function loadFrameStatus(bucket: R2Bucket): Promise<FrameStatus | null> {
  const obj = await bucket.get(KEY);
  return obj ? obj.json<FrameStatus>() : null;
}
