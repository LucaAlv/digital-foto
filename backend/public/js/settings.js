// Settings: what the Upload Page asks the Worker (docs/api.md), and the
// choices it offers. The Worker takes more than these lists offer; every choice
// here is one it accepts (a test keeps the two together).

import { bearer, reasonFor } from "./send.js";

/**
 * @typedef {{ slideshowEveryMinutes: number, checkEveryMinutes: number, quietHours: { from: string, to: string } }} Settings
 * @typedef {{ status: "wrong password" } | { status: "failed", reason: string }} Refusal
 * @typedef {import("./send.js").Fetch} Fetch
 * @typedef {{ value: number | string, label: string }} Choice
 */

/**
 * One request. A Worker that doesn't answer in time counts as no connection,
 * so the page never waits forever (as in checkPassword). The connection can
 * drop before the answer or in the middle of it, too.
 * @template T
 * @param {string} method @param {string | undefined} body @param {string} password @param {Fetch} send
 * @param {number} timeoutMs
 * @param {(res: Response) => Promise<T>} onOk
 * @returns {Promise<T | Refusal>}
 */
async function request(method, body, password, send, timeoutMs, onOk) {
  // Not AbortSignal.timeout, which iOS 15 doesn't have.
  const giveUp = new AbortController();
  const timer = setTimeout(() => giveUp.abort(), timeoutMs);
  try {
    const res = await send("/api/settings", {
      method,
      headers: { authorization: bearer(password), ...(body === undefined ? {} : { "content-type": "application/json" }) },
      body,
      signal: giveUp.signal,
    });
    if (res.ok) return await onOk(res);
    if (res.status === 401) return { status: "wrong password" };
    return { status: "failed", reason: reasonFor(res) };
  } catch {
    return { status: "failed", reason: "Keine Verbindung" };
  } finally {
    clearTimeout(timer);
  }
}

/**
 * @param {string} password @param {Fetch} [send] @param {{ timeoutMs?: number }} [options]
 * @returns {Promise<{ status: "ok", settings: Settings } | Refusal>}
 */
export function loadSettings(password, send = fetch, { timeoutMs = 15_000 } = {}) {
  return request("GET", undefined, password, send, timeoutMs, async (res) => ({
    status: /** @type {const} */ ("ok"),
    settings: /** @type {Settings} */ (await res.json()),
  }));
}

/**
 * @param {Settings} settings @param {string} password @param {Fetch} [send] @param {{ timeoutMs?: number }} [options]
 * @returns {Promise<{ status: "ok" } | Refusal>}
 */
export function saveSettings(settings, password, send = fetch, { timeoutMs = 15_000 } = {}) {
  return request("PUT", JSON.stringify(settings), password, send, timeoutMs, async () => ({
    status: /** @type {const} */ ("ok"),
  }));
}

/** @param {number} minutes */
function every(minutes) {
  if (minutes === 60) return "Jede Stunde";
  if (minutes % 60 === 0 && minutes < 1440) return `Alle ${minutes / 60} Stunden`;
  return `Alle ${minutes} Min.`;
}

/** @type {Choice[]} */
export const SLIDESHOW_CHOICES = [
  { value: 0, label: "Angehalten" },
  ...[30, 60, 120, 180, 360, 720].map((minutes) => ({ value: minutes, label: every(minutes) })),
  { value: 1440, label: "Einmal am Tag" },
];

/** @type {Choice[]} */
export const CHECK_CHOICES = [5, 15, 30, 60, 120, 240].map((minutes) => ({ value: minutes, label: every(minutes) }));

/** @param {number} hour @param {number} minute */
const time = (hour, minute) => `${String(hour).padStart(2, "0")}:${minute ? "30" : "00"}`;

/** Half hours from 18:00 to 23:30, then midnight. @type {Choice[]} */
export const FROM_CHOICES = [
  ...Array.from({ length: 12 }, (_, i) => time(18 + Math.floor(i / 2), (i % 2) * 30)).map((value) => ({ value, label: value })),
  { value: "00:00", label: "00:00 (Mitternacht)" },
];

/** Half hours from 04:00 to 12:00. @type {Choice[]} */
export const TO_CHOICES = Array.from({ length: 17 }, (_, i) => time(4 + Math.floor(i / 2), (i % 2) * 30)).map((value) => ({
  value,
  label: value,
}));

/**
 * The list with the stored value in it, so the page never shows a value the
 * Worker doesn't hold. A number goes in its place by size; a time goes last.
 * @param {Choice[]} choices @param {number | string} current
 * @returns {Choice[]}
 */
export function choicesWith(choices, current) {
  if (choices.some(({ value }) => value === current)) return choices;
  if (typeof current === "string") return [...choices, { value: current, label: current }];
  const later = choices.findIndex(({ value }) => Number(value) > current);
  const added = { value: current, label: every(current) };
  return later === -1 ? [...choices, added] : [...choices.slice(0, later), added, ...choices.slice(later)];
}
