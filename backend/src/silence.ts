// The silence alert: an email to a Frame's own family when the Frame has
// stopped checking in, and another once it is back (README.md, "Silence alert").

import { loadFrameStatus } from "./frame-status";
import type { Frame } from "./frames";

// Its trigger, as in wrangler.jsonc: hourly, by day in Germany. UTC.
export const SILENCE_CRON = "0 7-19 * * *";

// The widest settings (a check every 240 min, Quiet Hours from 18:00 to 12:00)
// let a healthy Frame be silent for 22 h, for 26 h if one check fails, and for
// 27 h when the clocks go back.
const LIMIT = 30 * 60 * 60 * 1000;

// Which silence was reported to whom. An object of its own: a check-in
// overwrites frame-status.json, and writing to that here could undo one.
const KEY = "silence-alert.json";
interface SilenceAlert {
  lastCheckIn: number; // the one the silence began with, Unix seconds
  told: string[]; // addresses
}

const isAddress = (value: unknown): value is string =>
  typeof value === "string" && /^[^\s@<>,;]+@[^\s@<>,;]+\.[^\s@<>,;]+$/.test(value);

// alertTo, checked, each address once with its place in the list. The error
// names what is wrong by its place, never the address.
function readAlertTo(alertTo: unknown = []): [place: number, address: string][] {
  if (!Array.isArray(alertTo)) throw new Error("alertTo must be a list of email addresses");
  const wrong = alertTo.findIndex((value) => !isAddress(value));
  if (wrong !== -1) throw new Error(`alertTo: entry ${wrong + 1} is not an email address`);
  return [...alertTo.entries()].filter(([index, to]) => alertTo.indexOf(to) === index).map(([index, to]) => [index + 1, to]);
}

// "Montag, 21. Dezember" and "14:05" for the family, who live in Germany.
const DAY = new Intl.DateTimeFormat("de-DE", { timeZone: "Europe/Berlin", weekday: "long", day: "numeric", month: "long" });
const TIME = new Intl.DateTimeFormat("de-DE", { timeZone: "Europe/Berlin", hour: "2-digit", minute: "2-digit" });
const day = (seconds: number) => DAY.format(seconds * 1000);
const time = (seconds: number) => TIME.format(seconds * 1000).replace(/^0/, "");

interface Message {
  subject: string;
  text: string;
}

const silentMessage = (name: string, lastCheckIn: number): Message => ({
  subject: `Der Rahmen „${name}“ meldet sich nicht`,
  text: `Der Rahmen „${name}“ hat sich seit ${day(lastCheckIn)}, ${time(lastCheckIn)} Uhr nicht mehr gemeldet.

Frag am besten kurz nach, ob er am Stromnetz ist und ob das Internet geht. Steht „WLAN weg“ auf dem Rahmen, obwohl das Internet geht, soll jemand dort mit dem Handy den Code auf dem Bild scannen und die neuen WLAN-Daten eingeben.

Sobald er sich wieder meldet, bekommst du noch eine Nachricht.
`,
});

const backMessage = (name: string, lastCheckIn: number): Message => ({
  subject: `Der Rahmen „${name}“ meldet sich wieder`,
  text: `Alles gut: Der Rahmen „${name}“ meldet sich wieder, zuletzt am ${day(lastCheckIn)}, um ${time(lastCheckIn)} Uhr.
`,
});

// For one Frame, with its bucket (frameBucket). Fails after everybody else was
// told if a message could not be sent.
export async function checkSilence(frame: Frame, bucket: R2Bucket, env: Env, now: number): Promise<void> {
  const alertTo = readAlertTo(frame.alertTo);
  const status = await loadFrameStatus(bucket);
  if (!status) return;
  const { lastCheckIn } = status;
  const record = await (await bucket.get(KEY))?.json<SilenceAlert>();

  let failed = 0;
  // One message per address, so one that is refused doesn't keep the others
  // from being told, and nobody sees the others' addresses. The log gets the
  // place in the list instead of the address.
  async function send(place: number, to: string, message: Message): Promise<boolean> {
    if (!isAddress(env.ALERT_FROM)) throw new Error("ALERT_FROM is not set to an email address");
    try {
      await env.EMAIL.send({ from: env.ALERT_FROM, to, ...message });
      return true;
    } catch (error) {
      failed++;
      const code = (error as { code?: unknown } | null)?.code ?? "no code";
      console.error(`${frame.id}: the message to address ${place} in alertTo failed: ${code}`);
      return false;
    }
  }

  if (now - lastCheckIn * 1000 > LIMIT) {
    const told = record?.lastCheckIn === lastCheckIn ? record.told : [];
    const before = told.length;
    for (const [place, to] of alertTo) {
      if (told.includes(to)) continue;
      if (await send(place, to, silentMessage(frame.name, lastCheckIn))) told.push(to);
    }
    // Only after sending worked, so a failed send is repeated at the next run.
    if (told.length > before) await bucket.put(KEY, JSON.stringify({ lastCheckIn, told } satisfies SilenceAlert));
  } else if (record && lastCheckIn > record.lastCheckIn) {
    const waiting: string[] = [];
    for (const [place, to] of alertTo) {
      if (!record.told.includes(to)) continue;
      if (!(await send(place, to, backMessage(frame.name, lastCheckIn)))) waiting.push(to);
    }
    // Those it failed for stay in the record for the next run.
    if (waiting.length) await bucket.put(KEY, JSON.stringify({ ...record, told: waiting } satisfies SilenceAlert));
    else await bucket.delete(KEY);
  }

  if (failed) throw new Error(`${failed} of its messages could not be sent`);
}
