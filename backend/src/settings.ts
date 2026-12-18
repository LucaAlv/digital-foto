// Settings: what the family changes on the Upload Page (docs/api.md), kept in
// settings.json. The Frame refuses a whole check-in reply when one schedule
// value is unusable (lib/frame_logic/src/check_in.cpp), so nothing outside
// these limits is ever stored or sent.

import { SCHEDULE } from "./schedule";

export interface Settings {
  slideshowEveryMinutes: number; // 0 = paused
  checkEveryMinutes: number;
  quietHours: { from: string; to: string };
}

// What the Frame gets until someone saves.
export const DEFAULT_SETTINGS: Settings = {
  slideshowEveryMinutes: SCHEDULE.mains.slideshowEveryMinutes,
  checkEveryMinutes: SCHEDULE.mains.checkEveryMinutes,
  quietHours: SCHEDULE.quietHours,
};

// The Upload Page's lists (public/js/settings.js) offer only some of these.
const SLIDESHOW_MINUTES = { min: 30, max: 1440 };
const CHECK_MINUTES = { min: 5, max: 240 };
// A night that starts in the evening (or at midnight) and ends in the morning,
// so the Frame's "day" always lies between the two.
const FROM = { min: "18:00", max: "23:59" };
const TO = { min: "04:00", max: "12:00" };

const isWholeNumber = (value: unknown): value is number => typeof value === "number" && Number.isInteger(value);

// "HH:MM" as written, so a plain comparison of strings is a comparison of times.
const isTime = (value: unknown): value is string => typeof value === "string" && /^([01]\d|2[0-3]):[0-5]\d$/.test(value);

// The settings, checked, with only the known fields copied. Returns what is
// wrong as text, naming the setting.
export function readSettings(body: unknown): Settings | string {
  if (typeof body !== "object" || body === null || Array.isArray(body)) return "Expected a settings object";
  const { slideshowEveryMinutes, checkEveryMinutes, quietHours } = body as Record<string, unknown>;

  if (
    !isWholeNumber(slideshowEveryMinutes) ||
    (slideshowEveryMinutes !== 0 &&
      (slideshowEveryMinutes < SLIDESHOW_MINUTES.min || slideshowEveryMinutes > SLIDESHOW_MINUTES.max))
  ) {
    return `slideshowEveryMinutes must be 0 (paused) or a whole number from ${SLIDESHOW_MINUTES.min} to ${SLIDESHOW_MINUTES.max}`;
  }
  if (!isWholeNumber(checkEveryMinutes) || checkEveryMinutes < CHECK_MINUTES.min || checkEveryMinutes > CHECK_MINUTES.max) {
    return `checkEveryMinutes must be a whole number from ${CHECK_MINUTES.min} to ${CHECK_MINUTES.max}`;
  }
  if (typeof quietHours !== "object" || quietHours === null || Array.isArray(quietHours)) {
    return "quietHours must be { from, to }";
  }
  const { from, to } = quietHours as Record<string, unknown>;
  if (!isTime(from) || !(from === "00:00" || (from >= FROM.min && from <= FROM.max))) {
    return `quietHours.from must be HH:MM, from ${FROM.min} to ${FROM.max}, or 00:00`;
  }
  if (!isTime(to) || to < TO.min || to > TO.max) {
    return `quietHours.to must be HH:MM, from ${TO.min} to ${TO.max}`;
  }
  return { slideshowEveryMinutes, checkEveryMinutes, quietHours: { from, to } };
}

const KEY = "settings.json";

export async function saveSettings(bucket: R2Bucket, settings: Settings): Promise<void> {
  await bucket.put(KEY, JSON.stringify(settings));
}

// What was saved, or the defaults when nothing was or what is stored is
// unusable. A failing bucket throws: a check-in then fails and the Frame keeps
// its last values, instead of quietly getting the defaults.
export async function loadSettings(bucket: R2Bucket): Promise<Settings> {
  const obj = await bucket.get(KEY);
  if (!obj) return DEFAULT_SETTINGS;
  const text = await obj.text();
  let stored: unknown;
  try {
    stored = JSON.parse(text);
  } catch {
    return DEFAULT_SETTINGS;
  }
  const settings = readSettings(stored);
  return typeof settings === "string" ? DEFAULT_SETTINGS : settings;
}

// SCHEDULE with the family's values; battery and timezone stay as they are.
export function scheduleFor({ slideshowEveryMinutes, checkEveryMinutes, quietHours }: Settings): typeof SCHEDULE {
  return { ...SCHEDULE, mains: { slideshowEveryMinutes, checkEveryMinutes }, quietHours };
}
