import { createScheduledController, env, SELF } from "cloudflare:test";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import worker from "../../src/index";
import { SILENCE_CRON } from "../../src/silence";
import wranglerConfig from "../../wrangler.jsonc?raw";

// The hourly silence check, run as Cloudflare would, at a chosen time. Its
// messages go to a fake that keeps them; nothing is ever sent.

const HOUR = 60 * 60 * 1000;
const RECORD = "frames/nord/silence-alert.json";
const FROM = "rahmen@example.com";

interface Message { from: string; to: string; subject: string; text: string }
let sent: Message[] = [];
// Addresses the fake refuses, as Cloudflare does with an unconfirmed one.
let refused: string[] = [];
const EMAIL = {
  async send(message: Message) {
    if (refused.includes(message.to)) {
      throw Object.assign(new Error(`${message.to} is not allowed`), { code: "E_RECIPIENT_NOT_ALLOWED" });
    }
    sent.push(message);
    return { messageId: String(sent.length) };
  },
};

beforeEach(() => {
  sent = [];
  refused = [];
  vi.useFakeTimers({ toFake: ["Date"], now: new Date("2026-12-21T13:05:00Z") });
});
afterEach(() => {
  vi.useRealTimers();
  vi.restoreAllMocks();
});

const later = (hours: number) => vi.setSystemTime(Date.now() + hours * HOUR);

// The Worker with these alertTo lists; undefined leaves the field out.
function workerEnv(nord?: unknown, sued?: unknown, extra: object = {}): Env {
  const FRAMES = JSON.stringify([
    { id: "nord", name: "Oma & Opa Nord", key: "test-frame-key", password: "test-family-password", alertTo: nord },
    { id: "sued", name: "Oma & Opa Süd", key: "other-frame-key", password: "other-family-password", alertTo: sued },
  ]);
  return { ...env, FRAMES, ALERT_FROM: FROM, EMAIL, ...extra } as unknown as Env;
}

const run = (cron: string | undefined, runEnv: Env) =>
  worker.scheduled(createScheduledController({ cron, scheduledTime: new Date() }), runEnv);
const check = (runEnv: Env) => run(SILENCE_CRON, runEnv);

async function checkIn(key = "test-frame-key") {
  const res = await SELF.fetch("https://frame.test/api/frame/check-in", {
    method: "POST",
    headers: { authorization: `Bearer ${key}` },
    body: JSON.stringify({ power: "mains", showing: null }),
  });
  expect(res.status).toBe(200);
  await res.arrayBuffer();
}

// Who got a message since the last call, in order.
const recipients = () => sent.splice(0).map((message) => message.to);
const storedKeys = async () => (await env.PHOTOS.list()).objects.map((object) => object.key);

describe("The silence check's trigger", () => {
  it("is one of the triggers in wrangler.jsonc, next to the daily clean-up", () => {
    const crons = JSON.parse(/"crons":\s*(\[[^\]]*\])/.exec(wranglerConfig)![1]!);
    expect(crons).toEqual(["0 2 * * *", SILENCE_CRON]);
  });

  it("runs every hour, but never at night in Germany", () => {
    // 7:00 to 19:00 UTC: 8:00 to 20:00 in winter, 9:00 to 21:00 in summer.
    expect(SILENCE_CRON).toBe("0 7-19 * * *");
  });

  it("has the binding it sends with, which the tests replace", () => {
    expect(env.EMAIL?.send).toBeTypeOf("function");
  });

  it("cleans up nothing", async () => {
    await env.PHOTOS.put("frames/nord/photos/0000000007/landscape", "left behind");
    // R2 dates it by the real clock, so two days later starts from that.
    vi.useRealTimers();
    vi.useFakeTimers({ toFake: ["Date"], now: Date.now() + 48 * HOUR });
    await check(workerEnv());
    expect(await storedKeys()).toEqual(["frames/nord/photos/0000000007/landscape"]);
    await run("0 2 * * *", workerEnv());
    expect(await storedKeys()).toEqual([]);
  });
});

describe("A silent Frame", () => {
  it("is reported once to each address of its own family", async () => {
    const both = workerEnv(["anna@example.com", "ben@example.com"], ["clara@example.com"]);
    await checkIn();
    later(4);
    await checkIn("other-frame-key");
    later(26); // 30 h of silence for nord: not longer than the limit yet
    await check(both);
    expect(recipients()).toEqual([]);

    later(1);
    await check(both);
    expect(recipients()).toEqual(["anna@example.com", "ben@example.com"]);
    later(1);
    await check(both);
    expect(recipients()).toEqual([]);
  });

  it("is told about per Frame to an address in both lists", async () => {
    const both = workerEnv(["anna@example.com"], ["anna@example.com"]);
    await checkIn();
    await checkIn("other-frame-key");
    later(31);
    await check(both);
    await check(both);
    expect(sent.map((message) => [message.to, message.from])).toEqual([["anna@example.com", FROM], ["anna@example.com", FROM]]);
    expect(sent[0]!.subject).toContain("Oma & Opa Nord");
    expect(sent[1]!.subject).toContain("Oma & Opa Süd");
  });
});

describe("No alert", () => {
  it("comes from a healthy Frame, even with the widest settings and one failed check", async () => {
    await checkIn();
    later(27);
    await check(workerEnv(["anna@example.com"]));
    expect(recipients()).toEqual([]);
  });

  it("comes from a Frame that never checked in", async () => {
    await check(workerEnv(["anna@example.com"]));
    expect(recipients()).toEqual([]);
  });

  it("is sent or stored for a Frame without alertTo", async () => {
    await checkIn();
    later(31);
    await check(workerEnv());
    expect(recipients()).toEqual([]);
    expect(await storedKeys()).toEqual(["frames/nord/frame-status.json"]);
  });

  it("is sent by the daily clean-up, which keeps the record", async () => {
    const anna = workerEnv(["anna@example.com"]);
    await checkIn();
    later(31);
    await run("0 2 * * *", anna);
    await run(undefined, anna);
    expect(recipients()).toEqual([]);

    await check(anna);
    expect(recipients()).toEqual(["anna@example.com"]);
    later(24 * 60);
    await run("0 2 * * *", anna);
    await check(anna);
    expect(recipients()).toEqual([]);
  });
});

describe("A failed send", () => {
  it("is repeated at the next run, without telling the others twice", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const both = workerEnv(["anna@example.com", "ben@example.com"]);
    await checkIn();
    later(31);
    refused = ["anna@example.com"];
    await expect(check(both)).rejects.toThrow("nord");
    expect(recipients()).toEqual(["ben@example.com"]);
    await expect(check(both)).rejects.toThrow("nord");
    expect(recipients()).toEqual([]);

    refused = [];
    await check(both);
    expect(recipients()).toEqual(["anna@example.com"]);
    await check(both);
    expect(recipients()).toEqual([]);
  });

  it("stores nothing if nobody was told", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    await checkIn();
    later(31);
    refused = ["anna@example.com"];
    await expect(check(workerEnv(["anna@example.com"]))).rejects.toThrow("nord");
    expect(await storedKeys()).toEqual(["frames/nord/frame-status.json"]);
  });

  it("is logged with the Frame, the place in alertTo and the code, but no address", async () => {
    const log = vi.spyOn(console, "error").mockImplementation(() => {});
    await checkIn();
    later(31);
    refused = ["ben@example.com"];
    const error = await check(workerEnv(["anna@example.com", "ben@example.com"])).then(() => null, (error: unknown) => error);
    const errors = [error, ...(error as AggregateError).errors] as Error[];
    const logged = [...log.mock.calls.flat(), ...errors].map((part) => (part instanceof Error ? `${part.stack} ${part.cause}` : String(part))).join("\n");
    expect(logged).toMatch(/nord.*2.*E_RECIPIENT_NOT_ALLOWED/);
    expect(logged).not.toContain("ben@");
    expect(logged).not.toContain("anna@");
  });

  it("doesn't keep an address added during the silence from being told, once", async () => {
    await checkIn();
    later(31);
    await check(workerEnv(["anna@example.com"]));
    recipients();
    const more = workerEnv(["anna@example.com", "ben@example.com"]);
    await check(more);
    expect(recipients()).toEqual(["ben@example.com"]);
    await check(more);
    expect(recipients()).toEqual([]);
  });
});

describe("A Frame that checks in again", () => {
  const subjects = () => sent.splice(0).map((message) => `${message.to}: ${message.subject}`);
  const SILENT = "Der Rahmen „Oma & Opa Nord“ meldet sich nicht";
  const BACK = "Der Rahmen „Oma & Opa Nord“ meldet sich wieder";

  it("is reported once to those who were told and are still in alertTo", async () => {
    await checkIn();
    later(31);
    await check(workerEnv(["anna@example.com", "ben@example.com"]));
    expect(subjects()).toEqual([`anna@example.com: ${SILENT}`, `ben@example.com: ${SILENT}`]);
    expect(await storedKeys()).toContain(RECORD);

    await checkIn();
    const now = workerEnv(["clara@example.com", "anna@example.com"]);
    await check(now);
    expect(subjects()).toEqual([`anna@example.com: ${BACK}`]);
    expect(await storedKeys()).not.toContain(RECORD);
    await check(now);
    expect(subjects()).toEqual([]);

    later(31);
    await check(now);
    expect(subjects()).toEqual([`clara@example.com: ${SILENT}`, `anna@example.com: ${SILENT}`]);
  });

  it("is reported at the next run to those whose message failed", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const both = workerEnv(["anna@example.com", "ben@example.com"]);
    await checkIn();
    later(31);
    await check(both);
    subjects();

    await checkIn();
    refused = ["ben@example.com"];
    await expect(check(both)).rejects.toThrow("nord");
    expect(subjects()).toEqual([`anna@example.com: ${BACK}`]);
    refused = [];
    await check(both);
    expect(subjects()).toEqual([`ben@example.com: ${BACK}`]);
    await check(both);
    expect(subjects()).toEqual([]);
  });

  it("and falls silent before that was reported, gets a new alert instead", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const anna = workerEnv(["anna@example.com"]);
    await checkIn();
    later(31);
    await check(anna);
    subjects();
    await checkIn();
    refused = ["anna@example.com"];
    await expect(check(anna)).rejects.toThrow("nord");

    refused = [];
    later(31);
    await check(anna);
    expect(subjects()).toEqual([`anna@example.com: ${SILENT}`]);
    await check(anna);
    expect(subjects()).toEqual([]);
  });

  it("is reported to nobody once alertTo is taken out, then or later", async () => {
    await checkIn();
    later(31);
    await check(workerEnv(["anna@example.com"]));
    subjects();
    await checkIn();
    await check(workerEnv());
    expect(await storedKeys()).not.toContain(RECORD);
    await check(workerEnv(["anna@example.com"]));
    expect(subjects()).toEqual([]);
  });
});

describe("What is wrong with one Frame", () => {
  async function bothSilent() {
    vi.spyOn(console, "error").mockImplementation(() => {});
    await checkIn();
    await checkIn("other-frame-key");
    later(31);
  }
  const failingForNord = new Proxy(env.PHOTOS, {
    get: (bucket, name) => (...args: any[]) => {
      if (String(args[0]).startsWith("frames/nord/")) throw new Error("get: Internal error (10001)");
      return (bucket as any)[name](...args);
    },
  });

  it("doesn't stop the others' alerts, and the run then fails naming it", async () => {
    await bothSilent();
    const failing = workerEnv(["anna@example.com"], ["clara@example.com"], { PHOTOS: failingForNord });
    await expect(check(failing)).rejects.toThrow(/nord$/);
    expect(recipients()).toEqual(["clara@example.com"]);
  });

  it.each([
    ["a text instead of a list", "anna@example.com"],
    ["something that isn't text", ["anna@example.com", 5]],
    ["a text that isn't an address", ["anna@example.com", "ben.example.com"]],
    ["two addresses in one text", ["anna@example.com, ben@example.com"]],
    ["an address without a dot after the @", ["anna@example"]],
    ["null", null],
  ])("is found in an alertTo with %s, while requests still work", async (_name, alertTo) => {
    await bothSilent();
    const wrong = workerEnv(alertTo, ["clara@example.com"]);
    const error = await check(wrong).then(() => null, (error: unknown) => error as AggregateError);
    expect(error?.message).toMatch(/nord$/);
    expect(error?.errors[0].message).toContain("alertTo");
    expect(error?.errors[0].message).not.toContain("example.com");
    expect(recipients()).toEqual(["clara@example.com"]);

    const res = await worker.fetch(
      new Request("https://frame.test/api/frame-status", { headers: { authorization: "Bearer test-family-password" } }) as any,
      wrong,
    );
    expect(res.status).toBe(200);
    expect(await res.json()).toMatchObject({ frame: { id: "nord", name: "Oma & Opa Nord" } });
  });

  it.each([undefined, "", "rahmen"])("is an ALERT_FROM of %j, but only once there is something to send", async (ALERT_FROM) => {
    const wrong = workerEnv(["anna@example.com"], undefined, { ALERT_FROM });
    await checkIn();
    await check(wrong);

    await bothSilent();
    const error = await check(wrong).then(() => null, (error: unknown) => error as AggregateError);
    expect(error?.message).toMatch(/nord$/);
    expect(error?.errors[0].message).toBe("ALERT_FROM is not set to an email address");
    expect(recipients()).toEqual([]);

    await check(workerEnv(["anna@example.com"]));
    expect(recipients()).toEqual(["anna@example.com"]);
  });
});

it("An address listed twice gets each message once", async () => {
  const twice = workerEnv(["anna@example.com", "anna@example.com"]);
  await checkIn();
  later(31);
  await check(twice);
  expect(recipients()).toEqual(["anna@example.com"]);
  await checkIn();
  await check(twice);
  expect(recipients()).toEqual(["anna@example.com"]);
});

describe("The messages", () => {
  it("name the Frame and its last check-in, in German winter time", async () => {
    const anna = workerEnv(["anna@example.com"]);
    await checkIn(); // Monday, 21 December, 13:05 UTC
    later(31);
    await check(anna);
    vi.setSystemTime(new Date("2026-12-23T08:15:00Z"));
    await checkIn();
    await check(anna);

    expect(sent).toEqual([
      {
        from: FROM,
        to: "anna@example.com",
        subject: "Der Rahmen „Oma & Opa Nord“ meldet sich nicht",
        text: `Der Rahmen „Oma & Opa Nord“ hat sich seit Montag, 21. Dezember, 14:05 Uhr nicht mehr gemeldet.

Frag am besten kurz nach, ob er am Stromnetz ist und ob das Internet geht. Steht „WLAN weg“ auf dem Rahmen, obwohl das Internet geht, soll jemand dort mit dem Handy den Code auf dem Bild scannen und die neuen WLAN-Daten eingeben.

Sobald er sich wieder meldet, bekommst du noch eine Nachricht.
`,
      },
      {
        from: FROM,
        to: "anna@example.com",
        subject: "Der Rahmen „Oma & Opa Nord“ meldet sich wieder",
        text: "Alles gut: Der Rahmen „Oma & Opa Nord“ meldet sich wieder, zuletzt am Mittwoch, 23. Dezember, um 9:15 Uhr.\n",
      },
    ]);
  });

  it("give the time in German summer time", async () => {
    vi.setSystemTime(new Date("2026-07-01T22:30:00Z"));
    await checkIn();
    later(31);
    await check(workerEnv(["anna@example.com"]));
    expect(sent[0]!.text).toContain("seit Donnerstag, 2. Juli, 0:30 Uhr nicht mehr");
  });
});
