import { describe, expect, it } from "vitest";
import {
  CHECK_CHOICES,
  choicesWith,
  FROM_CHOICES,
  loadSettings,
  saveSettings,
  SLIDESHOW_CHOICES,
  TO_CHOICES,
} from "../../public/js/settings.js";

const settings = { slideshowEveryMinutes: 60, checkEveryMinutes: 30, quietHours: { from: "21:30", to: "08:00" } };

// Stands in for the Worker: answers by path, and records each request.
function fakeWorker(answer: (init: RequestInit) => Response | Promise<Response>) {
  const requests: { request: string; authorization: string | null; body: unknown }[] = [];
  const fetch = async (url: string, init: RequestInit) => {
    requests.push({
      request: `${init.method} ${url}`,
      authorization: new Headers(init.headers).get("authorization"),
      body: typeof init.body === "string" ? JSON.parse(init.body) : undefined,
    });
    return answer(init);
  };
  return { fetch, requests };
}

// Never answers, and fails like a real fetch once the page gives up.
const silent = (init: RequestInit) =>
  new Promise<Response>((_, reject) =>
    init.signal?.addEventListener("abort", () => reject(new DOMException("The operation was aborted", "AbortError"))),
  );

describe("Loading the settings", () => {
  it("gets them with the family password", async () => {
    const worker = fakeWorker(() => Response.json(settings));

    expect(await loadSettings("5€", worker.fetch)).toEqual({ status: "ok", settings });
    expect(worker.requests).toEqual([{ request: "GET /api/settings", authorization: "Bearer 5%E2%82%AC", body: undefined }]);
  });

  it("tells a wrong password from a failure, with a reason to show", async () => {
    const load = (answer: () => Response | Promise<Response>) => loadSettings("x", fakeWorker(answer).fetch);

    expect(await load(() => new Response("", { status: 401 }))).toEqual({ status: "wrong password" });
    expect(await load(() => Promise.reject(new TypeError("Load failed")))).toEqual({ status: "failed", reason: "No connection" });
    expect(await load(() => new Response("<html>", { status: 500 }))).toEqual({ status: "failed", reason: "Something went wrong" });
    expect(await load(() => new Response("Too many requests", { status: 429 }))).toEqual({
      status: "failed",
      reason: "Too many tries. Wait a minute",
    });
  });

  it("counts an answer that breaks off, or isn't the settings, as no connection", async () => {
    const load = (answer: () => Response) => loadSettings("x", fakeWorker(answer).fetch);

    expect(await load(() => new Response("{ nope"))).toEqual({ status: "failed", reason: "No connection" });
  });

  it("gives up as no connection when the Worker doesn't answer in time", async () => {
    const worker = fakeWorker(silent);
    expect(await loadSettings("x", worker.fetch, { timeoutMs: 10 })).toEqual({ status: "failed", reason: "No connection" });
  });
});

describe("Saving the settings", () => {
  it("sends them as JSON with the family password", async () => {
    const worker = fakeWorker(() => new Response(null, { status: 204 }));

    expect(await saveSettings(settings, "5€", worker.fetch)).toEqual({ status: "ok" });
    expect(worker.requests).toEqual([{ request: "PUT /api/settings", authorization: "Bearer 5%E2%82%AC", body: settings }]);
  });

  it("tells a wrong password from a refusal, and passes the Worker's reason on", async () => {
    const save = (answer: () => Response | Promise<Response>) => saveSettings(settings, "x", fakeWorker(answer).fetch);

    expect(await save(() => new Response("", { status: 401 }))).toEqual({ status: "wrong password" });
    expect(await save(() => new Response("checkEveryMinutes must be a whole number from 5 to 240", { status: 400 }))).toEqual({
      status: "failed",
      reason: "checkEveryMinutes must be a whole number from 5 to 240",
    });
    expect(await save(() => Promise.reject(new TypeError("Load failed")))).toEqual({ status: "failed", reason: "No connection" });
    expect(await save(() => new Response("<html>", { status: 502 }))).toEqual({ status: "failed", reason: "Something went wrong" });
  });

  it("gives up as no connection when the Worker doesn't answer in time", async () => {
    const worker = fakeWorker(silent);
    expect(await saveSettings(settings, "x", worker.fetch, { timeoutMs: 10 })).toEqual({
      status: "failed",
      reason: "No connection",
    });
  });
});

describe("The choice lists", () => {
  const labels = (choices: { label: string }[]) => choices.map((choice) => choice.label);

  it("offer what the family decided, in order", () => {
    expect(SLIDESHOW_CHOICES.map((c) => c.value)).toEqual([0, 30, 60, 120, 180, 360, 720, 1440]);
    expect(labels(SLIDESHOW_CHOICES)).toEqual([
      "Paused",
      "Every 30 min",
      "Every hour",
      "Every 2 hours",
      "Every 3 hours",
      "Every 6 hours",
      "Every 12 hours",
      "Once a day",
    ]);
    expect(CHECK_CHOICES.map((c) => c.value)).toEqual([5, 15, 30, 60, 120, 240]);
    expect(labels(CHECK_CHOICES)).toEqual([
      "Every 5 min",
      "Every 15 min",
      "Every 30 min",
      "Every hour",
      "Every 2 hours",
      "Every 4 hours",
    ]);
  });

  it("start quiet hours between 18:00 and midnight, and end them between 04:00 and 12:00, in half hours", () => {
    expect(FROM_CHOICES.map((c) => c.value)).toEqual([
      "18:00", "18:30", "19:00", "19:30", "20:00", "20:30", "21:00", "21:30",
      "22:00", "22:30", "23:00", "23:30", "00:00",
    ]);
    expect(FROM_CHOICES.at(-1)?.label).toBe("00:00 (midnight)");
    expect(TO_CHOICES.map((c) => c.value)).toEqual([
      "04:00", "04:30", "05:00", "05:30", "06:00", "06:30", "07:00", "07:30",
      "08:00", "08:30", "09:00", "09:30", "10:00", "10:30", "11:00", "11:30", "12:00",
    ]);
  });

  it("keep a stored value the list doesn't have, so the page never shows a wrong one", () => {
    expect(choicesWith(CHECK_CHOICES, 45)).toEqual([...CHECK_CHOICES.slice(0, 3), { value: 45, label: "Every 45 min" }, ...CHECK_CHOICES.slice(3)]);
    expect(choicesWith(SLIDESHOW_CHOICES, 90).find((c) => c.value === 90)?.label).toBe("Every 90 min");
    expect(choicesWith(TO_CHOICES, "07:15").map((c) => c.value)).toContain("07:15");
    expect(choicesWith(FROM_CHOICES, "22:15").at(-1)).toEqual({ value: "22:15", label: "22:15" });
  });

  it("leave a list as it is when it has the stored value", () => {
    expect(choicesWith(CHECK_CHOICES, 15)).toEqual(CHECK_CHOICES);
    expect(choicesWith(FROM_CHOICES, "00:00")).toEqual(FROM_CHOICES);
  });
});
