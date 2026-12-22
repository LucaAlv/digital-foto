import { describe, expect, it } from "vitest";
import {
  changedText,
  changeLabel,
  deletePhoto,
  frameStatusLine,
  loadAlbum,
  loadCrop,
  previewLoader,
  restorePhoto,
  sentOn,
  trashLine,
} from "../../public/js/album.js";

// The page is typed without Node, and only a test here sets the time zone.
declare const process: { env: Record<string, string | undefined> };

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
  it("gets the Photos, the trash and the Frame Status, and which Frame they are of", async () => {
    const status = { power: "mains", showing: 12, lastCheckIn: 5000 };
    const worker = fakeWorker({
      "GET /api/photos": () => Response.json({ photos: [christmas], trash: [deleted] }),
      "GET /api/frame-status": () => Response.json({ frame: { id: "nord", name: "Oma & Opa Nord" }, status }),
    });

    expect(await loadAlbum("5€", worker.fetch)).toEqual({
      status: "ok",
      photos: [christmas],
      trash: [deleted],
      frame: status,
      of: { id: "nord", name: "Oma & Opa Nord" },
    });
    expect(worker.requests.map((r) => r.authorization)).toEqual(["Bearer 5%E2%82%AC", "Bearer 5%E2%82%AC"]);
  });

  it("tells a wrong password from a failure, with a reason to show", async () => {
    const answering = (res: () => Response | Promise<Response>) =>
      fakeWorker({ "GET /api/photos": res, "GET /api/frame-status": () => Response.json({ status: null }) }).fetch;

    expect(await loadAlbum("x", answering(() => new Response("", { status: 401 })))).toEqual({ status: "wrong password" });
    expect(await loadAlbum("x", answering(() => Promise.reject(new TypeError("Load failed"))))).toEqual({
      status: "failed",
      reason: "Keine Verbindung",
    });
    expect(await loadAlbum("x", answering(() => new Response("<html>", { status: 500 })))).toEqual({
      status: "failed",
      reason: "Etwas ist schiefgelaufen",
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
      reason: "Dieses Foto ist nicht mehr da",
    });
  });

  it("gives up on a Worker that doesn't answer, so another Frame can be shown again", async () => {
    // Answers only by failing once the request is called off.
    const silent = (_url: string, init: RequestInit) =>
      new Promise<Response>((_, reject) => init.signal?.addEventListener("abort", () => reject(init.signal?.reason)));
    const noConnection = { status: "failed", reason: "Keine Verbindung" };

    expect(await deletePhoto(12, "x", silent, { timeoutMs: 20 })).toEqual(noConnection);
    expect(await restorePhoto(12, "x", silent, { timeoutMs: 20 })).toEqual(noConnection);
  });

  it("says a refusal in German, not with the Worker's reason", async () => {
    const refuse = () => new Response("that is not a Photo id", { status: 400 });
    const worker = fakeWorker({ "DELETE /api/photos/12": refuse, "POST /api/photos/12/restore": refuse });
    const refused = { status: "failed", reason: "Abgelehnt. Sag Luca Bescheid" };

    expect(await deletePhoto(12, "x", worker.fetch)).toEqual(refused);
    expect(await restorePhoto(12, "x", worker.fetch)).toEqual(refused);
  });
});

describe("What the page says once a Photo is deleted or restored", () => {
  it("doesn't mention other Frames when the phone knows one", () => {
    expect(changedText("delete")).toBe("Gelöscht. Unter „Zuletzt gelöscht“ kannst du es 30 Tage lang wiederherstellen.");
    expect(changedText("restore")).toBe(
      "Wiederhergestellt. Es ist wieder unter „Alle Fotos“ und kommt wieder in die Diashow.",
    );
  });

  it("names the only Frame it was deleted from when the phone knows several", () => {
    expect(changedText("delete", "Oma & Opa Nord")).toBe(
      "Nur auf „Oma & Opa Nord“ gelöscht. Unter „Zuletzt gelöscht“ kannst du es 30 Tage lang wiederherstellen.",
    );
    expect(changedText("restore", "Oma & Opa Nord")).toBe(
      "Auf „Oma & Opa Nord“ wiederhergestellt. Es ist wieder unter „Alle Fotos“ und kommt wieder in die Diashow.",
    );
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
    expect(line(12 * 60, 12)).toBe("Der Rahmen hat sich vor 12 Min. gemeldet · am Stromnetz · zeigt: Christmas at home");
  });

  it("says whose Photo it is when it has no Caption, and finds deleted ones", () => {
    expect(line(60, 13, "battery")).toBe("Der Rahmen hat sich vor 1 Min. gemeldet · mit Akku · zeigt: ein Foto von Anna");
    expect(line(60, 11)).toContain("zeigt: Oops");
  });

  it("leaves out a Photo it doesn't know", () => {
    expect(line(60, 99)).toBe("Der Rahmen hat sich vor 1 Min. gemeldet · am Stromnetz");
  });

  it("picks a unit that reads well", () => {
    const when = (seconds: number) => /sich (.*?) gemeldet/.exec(line(seconds))?.[1];
    expect(when(-5)).toBe("gerade eben"); // the phone's clock is behind
    expect(when(59)).toBe("gerade eben");
    expect(when(59 * 60)).toBe("vor 59 Min.");
    expect(when(60 * 60)).toBe("vor 1 Stunde");
    expect(when(23.9 * 3600)).toBe("vor 23 Stunden");
    expect(when(24 * 3600)).toBe("vor 1 Tag");
    expect(when(9 * 86400)).toBe("vor 9 Tagen");
  });

  it("says when the Frame has never checked in", () => {
    expect(frameStatusLine(null, album, NOW)).toBe("Der Rahmen hat sich noch nicht gemeldet");
  });

  it("names the Frame once its name is known", () => {
    const status = { power: "mains" as const, showing: 12, lastCheckIn: NOW - 12 * 60 };
    expect(frameStatusLine(status, album, NOW, "Oma & Opa Nord")).toBe(
      "Der Rahmen „Oma & Opa Nord“ hat sich vor 12 Min. gemeldet · am Stromnetz · zeigt: Christmas at home",
    );
    expect(frameStatusLine(null, album, NOW, "Oma & Opa Nord")).toBe("Der Rahmen „Oma & Opa Nord“ hat sich noch nicht gemeldet");
  });

  // A Frame used for testing still reports its old Photo 1 when the first real
  // Photo 1 is sent.
  it("leaves out a Photo sent after the Frame last checked in, which it can't show yet", () => {
    const showing1 = (sent: number) =>
      frameStatusLine(
        { power: "mains", showing: 1, lastCheckIn: NOW - 60 },
        { photos: [{ ...christmas, id: 1, sent }], trash: [] },
        NOW,
      );
    expect(showing1(NOW - 59)).toBe("Der Rahmen hat sich vor 1 Min. gemeldet · am Stromnetz");
    expect(showing1(NOW - 60)).toContain("zeigt: Christmas at home");
  });
});

describe("How long a deleted Photo is kept", () => {
  const DAY = 86400;
  it("counts down from 30 days", () => {
    expect(trashLine({ deleted: 0 }, 60)).toBe("in 30 Tagen endgültig gelöscht");
    expect(trashLine({ deleted: 5 }, 0)).toBe("in 30 Tagen endgültig gelöscht"); // the phone's clock is behind
    expect(trashLine({ deleted: 0 }, 28.5 * DAY)).toBe("in 2 Tagen endgültig gelöscht");
    expect(trashLine({ deleted: 0 }, 29.5 * DAY)).toBe("in 1 Tag endgültig gelöscht");
    expect(trashLine({ deleted: 0 }, 30.2 * DAY)).toBe("heute endgültig gelöscht"); // until the nightly clean-up
  });
});

describe("When a Photo was sent", () => {
  const noon = new Date(2026, 11, 24, 12).getTime() / 1000;

  it("is a German date", () => {
    expect(sentOn(noon)).toBe("24. Dez. 2026");
  });

  it("is the day on the phone, also just after midnight", () => {
    const zone = process.env.TZ;
    process.env.TZ = "Europe/Berlin"; // ahead of UTC, where it is still the 23rd
    try {
      expect(sentOn(new Date(2026, 11, 24, 0, 30).getTime() / 1000)).toBe("24. Dez. 2026");
    } finally {
      if (zone === undefined) delete process.env.TZ;
      else process.env.TZ = zone;
    }
  });
});

describe("What a screen reader says for a card's button", () => {
  it("names the Photo first and the action last, always with the date", () => {
    const christmasAtHome = { ...christmas, caption: "Weihnachten zu Hause" };
    expect(changeLabel(christmasAtHome, "24. Dez. 2026", "delete")).toBe("„Weihnachten zu Hause“ vom 24. Dez. 2026 löschen");
    expect(changeLabel(noCaption, "24. Dez. 2026", "restore")).toBe("Foto von Anna vom 24. Dez. 2026 wiederherstellen");
  });
});
