import { describe, expect, it } from "vitest";
import { deletePhoto, frameStatusLine, loadAlbum, loadCrop, previewLoader, restorePhoto, trashLine } from "../../public/js/album.js";

// Stands in for the Worker: answers by path, and records each request.
function fakeWorker(answers: Record<string, () => Response | Promise<Response>>) {
  const requests: { request: string; authorization: string | null }[] = [];
  const fetch = async (url: string, init: RequestInit) => {
    const request = `${init.method} ${url}`;
    requests.push({ request, authorization: new Headers(init.headers).get("authorization") });
    return answers[request]?.() ?? new Response("Not found", { status: 404 });
  };
  return { fetch, requests };
}

const christmas = { id: 12, from: "Luca", caption: "Christmas at home", sent: 1000, version: "a" };
const noCaption = { id: 13, from: "Anna", caption: "", sent: 2000, version: "b" };
const deleted = { id: 11, from: "Ben", caption: "Oops", sent: 500, version: "c", deleted: 3000 };

describe("Opening All Photos", () => {
  it("gets the Photos, the trash and the Frame Status", async () => {
    const status = { power: "mains", showing: 12, lastCheckIn: 5000 };
    const worker = fakeWorker({
      "GET /api/photos": () => Response.json({ photos: [christmas], trash: [deleted] }),
      "GET /api/frame-status": () => Response.json({ status }),
    });

    expect(await loadAlbum("5€", worker.fetch)).toEqual({
      status: "ok",
      photos: [christmas],
      trash: [deleted],
      frame: status,
    });
    expect(worker.requests.map((r) => r.authorization)).toEqual(["Bearer 5%E2%82%AC", "Bearer 5%E2%82%AC"]);
  });

  it("tells a wrong password from a failure, with a reason to show", async () => {
    const answering = (res: () => Response | Promise<Response>) =>
      fakeWorker({ "GET /api/photos": res, "GET /api/frame-status": () => Response.json({ status: null }) }).fetch;

    expect(await loadAlbum("x", answering(() => new Response("", { status: 401 })))).toEqual({ status: "wrong password" });
    expect(await loadAlbum("x", answering(() => Promise.reject(new TypeError("Load failed"))))).toEqual({
      status: "failed",
      reason: "No connection",
    });
    expect(await loadAlbum("x", answering(() => new Response("<html>", { status: 500 })))).toEqual({
      status: "failed",
      reason: "Something went wrong",
    });
  });
});

describe("Deleting and restoring", () => {
  it("asks the Worker for that Photo", async () => {
    const worker = fakeWorker({
      "DELETE /api/photos/12": () => new Response(null, { status: 204 }),
      "POST /api/photos/12/restore": () => new Response(null, { status: 204 }),
    });
    expect(await deletePhoto(12, "x", worker.fetch)).toEqual({ status: "ok" });
    expect(await restorePhoto(12, "x", worker.fetch)).toEqual({ status: "ok" });
    expect(await restorePhoto(99, "x", worker.fetch)).toEqual({
      status: "failed",
      reason: "This Photo is no longer there",
    });
  });
});

describe("Loading a Crop", () => {
  it("gives its bytes", async () => {
    const worker = fakeWorker({ "GET /api/photos/12/landscape?v=a": () => new Response(new Uint8Array([1, 2, 3])) });
    expect(await loadCrop(christmas, "x", worker.fetch)).toEqual({ status: "ok", bytes: new Uint8Array([1, 2, 3]) });
  });
});

describe("The previews in All Photos", () => {
  const ok = { status: "ok" as const, bytes: new Uint8Array([1]) };
  const refused = { status: "wrong password" as const };
  const offline = { status: "failed" as const, reason: "No connection" };
  type Answer = typeof ok | typeof refused | typeof offline;

  // Answers each load in turn, and records what a card would show.
  function previews(...answers: (Answer | Promise<Answer>)[]) {
    const shown: string[] = [];
    let loads = 0;
    const loader = previewLoader(
      async () => answers[loads++],
      (id, preview) => shown.push(`${id} ${preview.status}`),
    );
    return { ...loader, shown, loads: () => loads };
  }

  it("are loaded once, however often the list is shown", async () => {
    const { show, shown, loads } = previews(ok);
    await show(christmas);
    await show({ ...christmas, caption: "Edited" });
    expect(loads()).toBe(1);
    expect(shown).toEqual(["12 loading", "12 ok"]);
  });

  it("are loaded again when the Photo was sent again with other Crops", async () => {
    const { show, loads } = previews(ok, ok);
    await show(christmas);
    await show({ ...christmas, version: "z" });
    expect(loads()).toBe(2);
  });

  it("say so when the password was refused, and are loaded again after that", async () => {
    const { show, shown } = previews(refused, ok);
    await show(christmas);
    await show(christmas); // the new password has been typed in
    expect(shown).toEqual(["12 loading", "12 wrong password", "12 loading", "12 ok"]);
  });

  it("wait for Try again when they failed for another reason", async () => {
    const { show, retry, shown } = previews(offline, ok);
    await show(christmas);
    await show(christmas);
    expect(shown).toEqual(["12 loading", "12 failed"]);
    await retry(12);
    expect(shown.slice(2)).toEqual(["12 loading", "12 ok"]);
  });

  it("drop an answer that a newer version overtook", async () => {
    let answerLate = (_: Answer) => {};
    const { show, shown } = previews(new Promise<Answer>((resolve) => (answerLate = resolve)), offline);
    const old = show(christmas);
    await show({ ...christmas, version: "z" });
    answerLate(ok);
    await old;
    expect(shown).toEqual(["12 loading", "12 loading", "12 failed"]);
  });
});

describe("The Frame Status line", () => {
  const NOW = 1_797_500_000;
  const album = { photos: [christmas, noCaption], trash: [deleted] };
  const line = (secondsAgo: number, showing: number | null = null, power: "mains" | "battery" = "mains") =>
    frameStatusLine({ power, showing, lastCheckIn: NOW - secondsAgo }, album, NOW);

  it("reads as in PRODUCT.md", () => {
    expect(line(12 * 60, 12)).toBe("Frame last checked in 12 min ago · on mains power · showing: Christmas at home");
  });

  it("says whose Photo it is when it has no Caption, and finds deleted ones", () => {
    expect(line(60, 13, "battery")).toBe("Frame last checked in 1 min ago · on battery · showing: a Photo from Anna");
    expect(line(60, 11)).toContain("showing: Oops");
  });

  it("leaves out a Photo it doesn't know", () => {
    expect(line(60, 99)).toBe("Frame last checked in 1 min ago · on mains power");
  });

  it("picks a unit that reads well", () => {
    const when = (seconds: number) => /checked in (.*?) ·/.exec(line(seconds))?.[1];
    expect(when(-5)).toBe("just now"); // the phone's clock is behind
    expect(when(59)).toBe("just now");
    expect(when(59 * 60)).toBe("59 min ago");
    expect(when(60 * 60)).toBe("1 hour ago");
    expect(when(23.9 * 3600)).toBe("23 hours ago");
    expect(when(24 * 3600)).toBe("1 day ago");
    expect(when(9 * 86400)).toBe("9 days ago");
  });

  it("says when the Frame has never checked in", () => {
    expect(frameStatusLine(null, album, NOW)).toBe("The Frame hasn't checked in yet");
  });
});

describe("How long a deleted Photo is kept", () => {
  const DAY = 86400;
  it("counts down from 30 days", () => {
    expect(trashLine({ deleted: 0 }, 60)).toBe("Gone for good in 30 days");
    expect(trashLine({ deleted: 5 }, 0)).toBe("Gone for good in 30 days"); // the phone's clock is behind
    expect(trashLine({ deleted: 0 }, 28.5 * DAY)).toBe("Gone for good in 2 days");
    expect(trashLine({ deleted: 0 }, 29.5 * DAY)).toBe("Gone for good in 1 day");
    expect(trashLine({ deleted: 0 }, 30.2 * DAY)).toBe("Gone for good today"); // until the nightly clean-up
  });
});
