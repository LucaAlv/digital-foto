import { describe, expect, it } from "vitest";
import { checkPassword, newUploadKey, sendAll, sizeWarning, whatHappensNext } from "../../public/js/send.js";

const CROP_BYTES = 192_000;

// A Photo ready to send: two Crops and the original, as the Upload Page has them.
function readyPhoto(fill: number, caption?: string) {
  return {
    key: `upload-key-of-photo-${fill}`,
    landscape: new Uint8Array(CROP_BYTES).fill(fill),
    portrait: new Uint8Array(CROP_BYTES).fill(fill + 1),
    original: new File([new Uint8Array([0xff, 0xd8, fill])], `IMG_${fill}.jpg`, { type: "image/jpeg" }),
    ...(caption === undefined ? {} : { caption }),
  };
}

// Stands in for the Worker: records each request and answers with the next
// reply, 201 with a fresh id by default.
function fakeWorker(replies: (() => Response | Promise<Response>)[] = []) {
  const requests: { url: string; method: string; authorization: string | null; form: FormData }[] = [];
  let nextId = 1;
  const fetch = async (url: string, init: RequestInit) => {
    requests.push({
      url,
      method: init.method ?? "GET",
      authorization: new Headers(init.headers).get("authorization"),
      form: init.body as FormData,
    });
    const reply = replies.shift();
    return reply ? reply() : Response.json({ id: nextId++ }, { status: 201 });
  };
  return { fetch, requests };
}

describe("Send all", () => {
  it("sends each Photo as its own request, in the order picked", async () => {
    const worker = fakeWorker();
    const photos = [readyPhoto(0x10), readyPhoto(0x20)];

    const result = await sendAll(photos, {
      from: "Oma Liesel",
      password: "apfelbaum",
      caption: "",
      fetch: worker.fetch,
    });

    expect(result).toEqual({
      outcomes: [
        { status: "sent", id: 1 },
        { status: "sent", id: 2 },
      ],
      wrongPassword: false,
    });
    expect(worker.requests).toHaveLength(2);
    for (const [i, request] of worker.requests.entries()) {
      expect(request.url).toBe("/api/photos");
      expect(request.method).toBe("POST");
      expect(request.authorization).toBe("Bearer apfelbaum");
      expect(request.form.get("from")).toBe("Oma Liesel");
      const landscape = request.form.get("landscape") as File;
      const portrait = request.form.get("portrait") as File;
      expect(new Uint8Array(await landscape.arrayBuffer())).toEqual(photos[i].landscape);
      expect(new Uint8Array(await portrait.arrayBuffer())).toEqual(photos[i].portrait);
      const original = request.form.get("original") as File;
      expect(original.name).toBe(photos[i].original.name);
      expect(original.type).toBe("image/jpeg");
    }
  });

  it("gives each Photo the batch's Caption unless it has its own", async () => {
    const worker = fakeWorker();
    const photos = [readyPhoto(0x10), readyPhoto(0x20, "Tim's first snow"), readyPhoto(0x30, "")];

    await sendAll(photos, { from: "Luca", password: "apfelbaum", caption: "Christmas at home", fetch: worker.fetch });

    expect(worker.requests.map((r) => r.form.get("caption"))).toEqual([
      "Christmas at home",
      "Tim's first snow",
      "",
    ]);
  });

  it("sends each Photo's upload key, so the Worker recognises a retry", async () => {
    const worker = fakeWorker();
    await sendAll([readyPhoto(0x10), readyPhoto(0x20)], { from: "Luca", password: "x", caption: "", fetch: worker.fetch });
    expect(worker.requests.map((r) => r.form.get("key"))).toEqual(["upload-key-of-photo-16", "upload-key-of-photo-32"]);
  });

  it("makes a different key for every Photo picked", () => {
    expect(new Set(Array.from({ length: 100 }, newUploadKey)).size).toBe(100);
  });

  it("counts a connection lost while the reply arrives as no connection, and carries on", async () => {
    const cutOff = (status: number) => () =>
      new Response(new ReadableStream({ start: (stream) => stream.error(new TypeError("Load failed")) }), { status });
    const worker = fakeWorker([cutOff(400), cutOff(201)]);
    const photos = [readyPhoto(0x10), readyPhoto(0x20), readyPhoto(0x30)];

    const result = await sendAll(photos, { from: "Luca", password: "apfelbaum", caption: "", fetch: worker.fetch });

    expect(result).toEqual({
      outcomes: [
        { status: "failed", reason: "No connection" },
        { status: "failed", reason: "No connection" },
        { status: "sent", id: 1 },
      ],
      wrongPassword: false,
    });
  });

  it("carries on past a Photo that fails, and says why it failed", async () => {
    const worker = fakeWorker([
      () => new Response("original is missing", { status: 400 }),
      () => Promise.reject(new TypeError("Load failed")),
    ]);
    const photos = [readyPhoto(0x10), readyPhoto(0x20), readyPhoto(0x30)];

    const result = await sendAll(photos, { from: "Luca", password: "apfelbaum", caption: "", fetch: worker.fetch });

    expect(result).toEqual({
      outcomes: [
        { status: "failed", reason: "original is missing" },
        { status: "failed", reason: "No connection" },
        { status: "sent", id: 1 },
      ],
      wrongPassword: false,
    });
  });

  it("never shows an error page, or nothing at all, as the reason", async () => {
    const worker = fakeWorker([
      () => new Response("<!DOCTYPE html><title>Error 1101</title>", { status: 500 }),
      () => new Response("", { status: 400 }),
      () => new Response("<html>413 Request Entity Too Large</html>", { status: 413 }),
      () => new Response("Too many requests", { status: 429 }),
    ]);
    const photos = [readyPhoto(0x10), readyPhoto(0x20), readyPhoto(0x30), readyPhoto(0x40)];

    const result = await sendAll(photos, { from: "Luca", password: "apfelbaum", caption: "", fetch: worker.fetch });

    expect(result.outcomes).toEqual([
      { status: "failed", reason: "Something went wrong" },
      { status: "failed", reason: "Something went wrong" },
      { status: "failed", reason: "The Photo is too large" },
      { status: "failed", reason: "Too many tries. Wait a minute" },
    ]);
  });

  it("stops at a wrong password and leaves the rest waiting", async () => {
    const worker = fakeWorker([
      () => Response.json({ id: 7 }, { status: 201 }),
      () => new Response("Unauthorized", { status: 401 }),
    ]);
    const photos = [readyPhoto(0x10), readyPhoto(0x20), readyPhoto(0x30)];

    const seen: unknown[] = [];

    const result = await sendAll(photos, {
      from: "Luca",
      password: "old-password",
      caption: "",
      fetch: worker.fetch,
      onProgress: (index, status) => seen.push([index, status]),
    });

    expect(result).toEqual({
      outcomes: [{ status: "sent", id: 7 }, { status: "waiting" }, { status: "waiting" }],
      wrongPassword: true,
    });
    expect(worker.requests).toHaveLength(2);
    expect(seen.at(-1)).toEqual([1, { status: "waiting" }]);
  });

  it("reports each Photo as it starts and as it ends", async () => {
    const worker = fakeWorker([() => Response.json({ id: 4 }, { status: 201 }), () => new Response("too big", { status: 400 })]);
    const seen: unknown[] = [];

    await sendAll([readyPhoto(0x10), readyPhoto(0x20)], {
      from: "Luca",
      password: "apfelbaum",
      caption: "",
      fetch: worker.fetch,
      onProgress: (index, status) => seen.push([index, status]),
    });

    expect(seen).toEqual([
      [0, { status: "sending" }],
      [0, { status: "sent", id: 4 }],
      [1, { status: "sending" }],
      [1, { status: "failed", reason: "too big" }],
    ]);
  });
});

describe("The size warning when a Photo is picked", () => {
  const photoOf = (bytes: number) => new File([new Uint8Array(bytes)], "IMG_1.jpg");

  it("says how large the Photo is when it is over 10 MB", () => {
    expect(sizeWarning(photoOf(14.2 * 1024 * 1024))).toBe(
      "This Photo is 14.2 MB, and the limit is 10 MB. Remove it and choose a smaller one.",
    );
  });

  it("never claims that 10 MB is over 10 MB", () => {
    expect(sizeWarning(photoOf(10 * 1024 * 1024 + 1))).toContain("10.1 MB");
  });

  it("is absent up to 10 MB", () => {
    expect(sizeWarning(photoOf(10 * 1024 * 1024))).toBeNull();
  });
});

describe("Checking the family password when it is typed in", () => {
  it("says so when there were too many tries", async () => {
    const worker = fakeWorker([() => new Response("Too many requests", { status: 429 })]);

    expect(await checkPassword("apfelbaum", worker.fetch)).toBe("too many tries");
  });

  it("asks the Worker, and tells right from wrong from no connection", async () => {
    const worker = fakeWorker([
      () => Response.json({ status: null }),
      () => new Response("Unauthorized", { status: 401 }),
      () => Promise.reject(new TypeError("Load failed")),
    ]);

    expect(await checkPassword("apfelbaum", worker.fetch)).toBe("right");
    expect(await checkPassword("birnbaum", worker.fetch)).toBe("wrong");
    expect(await checkPassword("apfelbaum", worker.fetch)).toBe("no connection");
    expect(worker.requests[0]).toMatchObject({ url: "/api/frame-status", method: "GET", authorization: "Bearer apfelbaum" });
  });

  it("sends a password with any characters, percent-encoded as a header needs", async () => {
    const worker = fakeWorker([() => Response.json({ status: null })]);

    expect(await checkPassword("Grüße für 5€", worker.fetch)).toBe("right");
    await sendAll([readyPhoto(0x10)], { from: "Luca", password: "Grüße für 5€", caption: "", fetch: worker.fetch });

    const encoded = "Bearer Gr%C3%BC%C3%9Fe%20f%C3%BCr%205%E2%82%AC";
    expect(worker.requests.map((r) => r.authorization)).toEqual([encoded, encoded]);
  });

  it("works in browsers without AbortSignal.timeout, such as iOS 15", async () => {
    const worker = fakeWorker([() => Response.json({ status: null })]);
    const timeout = AbortSignal.timeout;
    Object.assign(AbortSignal, { timeout: undefined });
    try {
      expect(await checkPassword("apfelbaum", worker.fetch)).toBe("right");
    } finally {
      Object.assign(AbortSignal, { timeout });
    }
  });

  it("gives up on a Worker that doesn't answer, as no connection", async () => {
    // Answers only by failing once the request is called off.
    const silent = (_url: string, init: RequestInit) =>
      new Promise<Response>((_, reject) => init.signal?.addEventListener("abort", () => reject(init.signal?.reason)));

    expect(await checkPassword("apfelbaum", silent, { timeoutMs: 20 })).toBe("no connection");
  });
});

// "Usually": a Slideshow change shows a waiting New Photo too, so with a short
// Slideshow interval and rare checks they appear faster than one per check.
// "The Photo you sent", not "it": after a partial failure, this follows
// "1 not sent; tap Send all to try it again."
describe("What happens after sending", () => {
  it("says that several Photos appear one at a time, with others' in between", () => {
    expect(whatHappensNext(8)).toBe(
      "At its next check, or once quiet hours end, the Frame starts fetching the Photos you sent. It shows New Photos one at a time, usually one per check, oldest first. " +
        "If someone else is sending too, their Photos may appear in between.",
    );
  });

  it("says that a single Photo may have to wait its turn", () => {
    expect(whatHappensNext(1)).toBe(
      "At its next check, or once quiet hours end, the Frame fetches the Photo you sent. If other New Photos are already waiting, they are shown first, usually one per check.",
    );
  });

  it("says nothing when nothing was sent", () => {
    expect(whatHappensNext(0)).toBe("");
  });
});
