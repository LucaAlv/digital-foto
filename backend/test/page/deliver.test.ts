import { describe, expect, it } from "vitest";
import {
  cardLines,
  isThrough,
  keepChoice,
  locked,
  newDelivery,
  sendingText,
  sendPlan,
  sendToFrames,
  sentPlan,
  summaryOf,
  targetsOf,
} from "../../public/js/deliver.js";
import type { KnownFrame } from "../../public/js/identity.js";

const nord: KnownFrame = { id: "nord", name: "Oma & Opa Nord", password: "apfelbaum" };
const sued: KnownFrame = { id: "sued", name: "Oma & Opa Süd", password: "birnbaum" };
const both = [nord, sued];
const unnamed: KnownFrame = { id: null, name: null, password: "apfelbaum" };
const without = (frame: KnownFrame): KnownFrame => ({ ...frame, password: null });

const nobody = new Set<string>();
const chose = (...frames: KnownFrame[]) => new Set(frames.map(({ id }) => id as string));

type State = "preparing" | "ready" | "too-large" | "unreadable" | "offline";

// A picked Photo, as the page holds it; small, since only its way matters here.
function photo(key: string, state: State = "ready", caption?: string) {
  const crop = new Uint8Array([1]);
  return {
    key,
    state,
    file: new File([crop], `${key}.jpg`),
    crops: { landscape: crop, portrait: crop },
    delivery: newDelivery(),
    caption,
  };
}

type Reply = "sent" | "refused" | "offline";

// Stands in for the Worker: answers each password's requests in turn, then
// takes everything. Records which Photo went to which password.
function fakeWorker(replies: Record<string, Reply[]> = {}) {
  const got: string[] = [];
  const captions: unknown[] = [];
  let id = 1;
  const fetch = async (_url: string, init: RequestInit) => {
    const password = new Headers(init.headers).get("authorization")!.replace("Bearer ", "");
    const form = init.body as FormData;
    got.push(`${form.get("key")} → ${password}`);
    captions.push(form.get("caption"));
    const reply = replies[password]?.shift() ?? "sent";
    if (reply === "offline") throw new TypeError("Load failed");
    return reply === "sent" ? Response.json({ id: id++ }, { status: 201 }) : new Response("", { status: 401 });
  };
  return { fetch, got, captions };
}

type Item = ReturnType<typeof photo>;

// A tap on "Alle senden".
async function send(items: Item[], frames: KnownFrame[], chosen: Set<string>, worker = fakeWorker(), caption = "") {
  const plan = sendPlan(items, frames, chosen, null);
  const { refused } = await sendToFrames(plan, { from: "Luca", caption, fetch: worker.fetch });
  return { plan, refused: refused.map(({ id }) => id), got: worker.got };
}

describe("The Frames a batch goes to", () => {
  it("are none until one is chosen", () => {
    expect(targetsOf(both, nobody)).toEqual([]);
  });

  it("are the chosen ones, or the only one", () => {
    expect(targetsOf(both, chose(sued))).toEqual([sued]);
    expect(targetsOf(both, chose(sued, nord))).toEqual(both);
    expect(targetsOf([nord], nobody)).toEqual([nord]);
    expect(targetsOf([unnamed], nobody)).toEqual([unnamed]);
  });

  it("never become the other one when the chosen one is removed from the phone", () => {
    expect(targetsOf([sued], chose(nord))).toEqual([]);
    const plan = sendPlan([photo("a")], [sued], chose(nord), null);
    expect(plan).toMatchObject({ rows: true, deliveries: [], button: { text: "Rahmen auswählen", disabled: false } });
  });
});

describe("Sending to several Frames", () => {
  it("sends every Photo to each, with the same upload key", async () => {
    const { got, refused } = await send([photo("a"), photo("b")], both, chose(nord, sued));
    expect(got).toEqual(["a → apfelbaum", "b → apfelbaum", "a → birnbaum", "b → birnbaum"]);
    expect(refused).toEqual([]);
  });

  it("goes on to the next Frame when one refuses its password", async () => {
    const worker = fakeWorker({ apfelbaum: ["refused"] });
    const { got, refused } = await send([photo("a"), photo("b")], both, chose(nord, sued), worker);
    expect(got).toEqual(["a → apfelbaum", "a → birnbaum", "b → birnbaum"]);
    expect(refused).toEqual(["nord"]);
  });

  it("counts a Frame without a password as refused, without asking the Worker", async () => {
    const { got, refused } = await send([photo("a")], [without(nord), sued], chose(nord, sued));
    expect(got).toEqual(["a → birnbaum"]);
    expect(refused).toEqual(["nord"]);
  });

  it("tries again only where it failed", async () => {
    const items = [photo("a"), photo("b")];
    await send(items, both, chose(nord, sued), fakeWorker({ apfelbaum: ["sent", "offline"], birnbaum: ["offline", "sent"] }));
    const again = await send(items, both, chose(nord, sued));
    expect(again.got).toEqual(["b → apfelbaum", "a → birnbaum"]);
    expect(items.every((item) => isThrough(item, both))).toBe(true);
  });

  it("sends all to the refusing Frame only, once its new password is there", async () => {
    const items = [photo("a"), photo("b")];
    await send(items, both, chose(nord, sued), fakeWorker({ birnbaum: ["refused"] }));
    const again = await send(items, [nord, { ...sued, password: "kirschbaum" }], nobody);
    expect(again.got).toEqual(["a → kirschbaum", "b → kirschbaum"]);
  });

  it("doesn't send a new Photo where an earlier one still has to go", async () => {
    const old = photo("old");
    await send([old], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    const { got } = await send([old, photo("new")], both, chose(nord));
    expect(got).toEqual(["new → apfelbaum", "old → birnbaum"]);
  });

  it("sends only Photos that are ready", async () => {
    const items = [photo("a"), photo("b", "too-large"), photo("c", "unreadable"), photo("d", "offline")];
    expect((await send(items, both, chose(nord))).got).toEqual(["a → apfelbaum"]);
  });

  it("reports each Photo and Frame as it goes", async () => {
    const items = [photo("a")];
    const seen: string[] = [];
    await sendToFrames(sendPlan(items, both, chose(nord, sued), null), {
      from: "Luca",
      caption: "",
      fetch: fakeWorker({ birnbaum: ["offline"] }).fetch,
      onProgress: (frame, item) => seen.push(item ? `${item.key} an ${frame.id}` : `${frame.id} fertig`),
    });
    expect(seen).toEqual(["a an nord", "nord fertig", "a an sued", "sued fertig"]);
  });
});

describe("A Photo that reached at least one Frame", () => {
  it("keeps its Frames and its Caption, whatever is chosen or typed later", async () => {
    const item = photo("a");
    await send([item], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }), "Weihnachten");
    expect(locked(item)).toBe(true);
    expect(item.caption).toBe("Weihnachten");

    const worker = fakeWorker();
    await send([item], both, chose(nord), worker, "Ostern");
    expect(worker.got).toEqual(["a → birnbaum"]);
    expect(worker.captions).toEqual(["Weihnachten"]);
  });

  it("is through once nothing is left to reach, also when the missing Frame was removed", async () => {
    const item = photo("a");
    expect(isThrough(item, both)).toBe(false);
    await send([item], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    expect(isThrough(item, both)).toBe(false);
    expect(isThrough(item, [nord])).toBe(true);
  });

  it("isn't expected on a Frame added during the send", async () => {
    const item = photo("a");
    await send([item], [nord], nobody);
    expect(isThrough(item, both)).toBe(true);
  });

  it("is through when its only Frame got its name during the send", async () => {
    const item = photo("a");
    await send([item], [unnamed], nobody);
    expect(isThrough(item, [nord])).toBe(true);
  });

  it("isn't locked by a failure alone", async () => {
    const item = photo("a");
    await send([item], both, chose(nord), fakeWorker({ apfelbaum: ["offline"] }));
    expect(locked(item)).toBe(false);
    expect((await send([item], both, chose(sued))).got).toEqual(["a → birnbaum"]);
  });
});

describe("The choice of Frames after a send", () => {
  it("stays while a Photo that arrived nowhere can be sent again", async () => {
    const items = [photo("a"), photo("b")];
    const { plan } = await send(items, both, chose(nord), fakeWorker({ apfelbaum: ["sent", "offline"] }));
    expect(keepChoice(plan.items)).toBe(true);
  });

  it("goes once every Photo arrived somewhere", async () => {
    const { plan } = await send([photo("a")], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    expect(keepChoice(plan.items)).toBe(false);
  });

  it("isn't kept by Photos that can't be sent, or that were picked meanwhile", async () => {
    const items = [photo("a"), photo("b", "unreadable")];
    const { plan } = await send(items, both, chose(nord));
    items.push(photo("picked meanwhile"));
    expect(keepChoice(plan.items)).toBe(false);
  });
});

describe("What the button does", () => {
  const button = (items: Item[], frames: KnownFrame[], chosen: Set<string>) => sendPlan(items, frames, chosen, null).button;

  it("is as before on a phone with one Frame", () => {
    expect(button([photo("a"), photo("b", "preparing")], [nord], nobody)).toEqual({ text: "Wird vorbereitet…", disabled: true, choose: false });
    expect(button([photo("a"), photo("b", "unreadable")], [nord], nobody)).toEqual({ text: "Alle senden (1)", disabled: false, choose: false });
    expect(button([photo("b", "too-large")], [nord], nobody)).toEqual({ text: "Alle senden (0)", disabled: true, choose: false });
    expect(sendPlan([photo("a")], [nord], nobody, null)).toMatchObject({ rows: false, to: "" });
  });

  it("asks for a Frame first, also while Photos are being prepared", () => {
    expect(button([photo("a", "preparing")], both, nobody)).toEqual({ text: "Rahmen auswählen", disabled: false, choose: true });
    expect(button([photo("a", "preparing")], both, chose(nord))).toEqual({ text: "Wird vorbereitet…", disabled: true, choose: false });
  });

  it("counts Photos, not Photos times Frames", () => {
    expect(button([photo("a"), photo("b")], both, chose(nord, sued))).toEqual({ text: "Alle senden (2)", disabled: false, choose: false });
  });

  it("needs no choice when no Photo is left to choose for", async () => {
    const item = photo("a");
    await send([item], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    expect(sendPlan([item], both, nobody, null)).toMatchObject({ rows: false, button: { text: "Alle senden (1)", disabled: false } });
    expect(sendPlan([photo("b", "unreadable")], both, nobody, null)).toMatchObject({ rows: false, button: { text: "Alle senden (0)", disabled: true } });
  });

  it("stays as it was at the tap while sending, with the rows and the line above it", () => {
    const items = [photo("a")];
    const plan = sendPlan(items, both, chose(nord), null);
    const during = sendPlan([...items, photo("picked meanwhile", "preparing")], [sued], nobody, plan);
    expect(during).toMatchObject({ rows: true, to: "An: Oma & Opa Nord", partly: false });
    expect(during.button).toEqual({ text: "Wird gesendet…", disabled: true, choose: false });
  });
});

describe("Where a tap sends, said above the button", () => {
  const to = (items: Item[], frames: KnownFrame[], chosen: Set<string>) => sendPlan(items, frames, chosen, null).to;

  it("names the chosen Frames", () => {
    expect(to([photo("a")], both, chose(nord, sued))).toBe("An: Oma & Opa Nord, Oma & Opa Süd");
    expect(to([photo("a")], both, nobody)).toBe("");
  });

  it("names the Frames still missing when only those are left", async () => {
    const item = photo("a");
    await send([item], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    expect(to([item], both, chose(nord))).toBe("An: Oma & Opa Süd");
  });

  it("speaks of the new Photos only when others still have to go elsewhere", async () => {
    const item = photo("a");
    await send([item], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    const plan = sendPlan([item, photo("new")], both, chose(nord), null);
    expect(plan.to).toBe("Neue Fotos an: Oma & Opa Nord");
    expect(plan.partly).toBe(true);
  });

  it("stays within about two lines", () => {
    const long = (n: number): KnownFrame => ({ id: `f${n}`, name: `${n} `.padEnd(40, "x"), password: `p${n}` });
    const many = [long(1), long(2), long(3)];
    expect(to([photo("a")], many, chose(...many))).toBe(`An: ${long(1).name} und 2 weitere`);
    expect(to([photo("a")], many.slice(0, 2), chose(...many))).toBe(`An: ${long(1).name} und 1 weiteren`);
  });
});

describe("What a card says", () => {
  const lines = (item: Item, frames: KnownFrame[], chosen = nobody, now: Parameters<typeof cardLines>[3] = null) =>
    cardLines(item, frames, chosen, now).map(({ text, bad }) => (bad ? `! ${text}` : text));

  it("is as before on a phone with one Frame", async () => {
    const item = photo("a");
    expect(lines(item, [nord])).toEqual([]);
    expect(lines(item, [nord], nobody, { frame: nord, item })).toEqual(["Wird gesendet…"]);
    await send([item], [nord], nobody, fakeWorker({ apfelbaum: ["offline"] }));
    expect(lines(item, [nord])).toEqual(["! Nicht gesendet: Keine Verbindung"]);
    await send([item], [nord], nobody);
    expect(lines(item, [nord])).toEqual(["Gesendet"]);
  });

  it("keeps the reason when the only Frame gets its name after the failure", async () => {
    const item = photo("a");
    await send([item], [unnamed], nobody, fakeWorker({ apfelbaum: ["offline"] }));
    expect(lines(item, [nord])).toEqual(["! Nicht gesendet: Keine Verbindung"]);
    await send([item], [nord], nobody);
    expect(lines(item, [nord])).toEqual(["Gesendet"]);
  });

  it("is about preparing until the Photo is ready, however many Frames there are", () => {
    const tooLarge = { ...photo("b", "too-large"), file: new File([new Uint8Array(14.2 * 1024 * 1024)], "b.jpg") };
    for (const frames of [[nord], both]) {
      expect(lines(photo("a", "preparing"), frames)).toEqual(["Wird vorbereitet…"]);
      expect(lines(tooLarge, frames)).toEqual(["! Dieses Foto ist 14,2 MB groß, erlaubt sind 10 MB. Entferne es und wähle ein kleineres."]);
      expect(lines(photo("c", "unreadable"), frames)).toEqual([
        "! Dieses Foto lässt sich nicht lesen. Entferne es und versuch ein anderes.",
      ]);
      expect(lines(photo("d", "offline"), frames)).toEqual([
        "! Keine Verbindung. Für dieses Foto muss erst etwas geladen werden, bevor es gezeigt werden kann.",
      ]);
    }
  });

  it("has a line for each Frame when there are several", async () => {
    const item = photo("a");
    const chosen = chose(nord, sued);
    expect(lines(item, both, chosen)).toEqual([]);
    expect(lines(item, both, chosen, { frame: nord, item })).toEqual(["Wird an „Oma & Opa Nord“ gesendet…"]);
    await send([item], both, chosen, fakeWorker({ birnbaum: ["offline"] }));
    expect(lines(item, both)).toEqual(["Gesendet an „Oma & Opa Nord“", "! Nicht gesendet an „Oma & Opa Süd“: Keine Verbindung"]);
    expect(lines(item, both, nobody, { frame: sued, item })).toEqual([
      "Gesendet an „Oma & Opa Nord“",
      "Wird an „Oma & Opa Süd“ gesendet…",
    ]);
  });

  it("keeps the reason when another Frame is added during the send, and nothing is chosen", async () => {
    const named = photo("a");
    await send([named], [nord], nobody, fakeWorker({ apfelbaum: ["offline"] }));
    expect(lines(named, both)).toEqual(["! Nicht gesendet an „Oma & Opa Nord“: Keine Verbindung"]);

    // Sent before the phone knew the Frame's name.
    const old = photo("b");
    await send([old], [unnamed], nobody, fakeWorker({ apfelbaum: ["offline"] }));
    expect(lines(old, both)).toEqual(["! Nicht gesendet: Keine Verbindung"]);
  });

  it("says that a password is missing only as long as it is", async () => {
    const item = photo("a");
    await send([item], both, chose(nord, sued), fakeWorker({ birnbaum: ["refused"] }));
    expect(lines(item, [nord, without(sued)])).toEqual([
      "Gesendet an „Oma & Opa Nord“",
      "! Noch nicht an „Oma & Opa Süd“: Passwort fehlt",
    ]);
    expect(lines(item, both)).toEqual(["Gesendet an „Oma & Opa Nord“"]);
  });

  it("doesn't call a Photo sent when it is missing on the one Frame left", async () => {
    const item = photo("a");
    await send([item], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    expect(lines(item, [sued])).toEqual(["! Nicht gesendet an „Oma & Opa Süd“: Keine Verbindung"]);
  });
});

describe("The summary after a send", () => {
  const NORD_WAITS =
    "Beim nächsten Abruf, oder sobald die Ruhezeit vorbei ist, holt der Rahmen das Foto, das du gesendet hast. Wenn schon andere neue Fotos warten, kommen die zuerst, meist eins pro Abruf.";
  const ONLY_THE_REST = "„Alle senden“ versucht nur, was noch fehlt.";

  it("is as before on a phone with one Frame, also when it gets its name meanwhile", async () => {
    const items = [photo("a"), photo("b")];
    const { plan } = await send(items, [unnamed], nobody, fakeWorker({ apfelbaum: ["sent", "offline"] }));
    for (const frames of [[unnamed], [nord]]) {
      expect(summaryOf(plan, frames)).toEqual({
        lines: ["1 Foto gesendet. 1 nicht gesendet. Der Grund steht beim Foto, „Alle senden“ versucht es noch mal."],
        next: NORD_WAITS,
      });
    }
  });

  it("counts nothing as failed that waits for the password, as before", async () => {
    const { plan } = await send([photo("a"), photo("b")], [nord], nobody, fakeWorker({ apfelbaum: ["sent", "refused"] }));
    expect(summaryOf(plan, [without(nord)])).toEqual({ lines: ["1 Foto gesendet."], next: NORD_WAITS });
  });

  it("doesn't count a Photo as failed that arrived after failing on a Frame removed since", async () => {
    const item = photo("a");
    await send([item], both, chose(sued), fakeWorker({ birnbaum: ["offline"] }));
    const { plan } = await send([item], [nord], nobody);
    expect(summaryOf(plan, [nord])).toEqual({ lines: ["1 Foto gesendet."], next: NORD_WAITS });
  });

  it("doesn't count a Photo as sent that arrived only on a Frame removed since", async () => {
    const item = photo("a");
    await send([item], both, chose(nord, sued), fakeWorker({ apfelbaum: ["offline"] }));
    const { plan } = await send([item], [nord], nobody, fakeWorker({ apfelbaum: ["offline"] }));
    expect(summaryOf(plan, [nord])).toEqual({
      lines: ["1 nicht gesendet. Der Grund steht beim Foto, „Alle senden“ versucht es noch mal."],
      next: "",
    });
  });

  it("is one sentence when every Photo reached the same Frames", async () => {
    const three = await send([photo("a"), photo("b"), photo("c")], both, chose(nord, sued));
    expect(summaryOf(three.plan, both)).toEqual({
      lines: ["3 Fotos gesendet an „Oma & Opa Nord“ und „Oma & Opa Süd“."],
      next: "Jeder Rahmen zeigt die Fotos ab seinem nächsten Abruf, meist eins pro Abruf.",
    });
    const one = await send([photo("a")], both, chose(nord));
    expect(summaryOf(one.plan, both)).toEqual({ lines: ["1 Foto gesendet an „Oma & Opa Nord“."], next: NORD_WAITS });
  });

  it("has a line for each Frame otherwise", async () => {
    const worker = fakeWorker({ apfelbaum: ["sent", "sent", "sent"], birnbaum: ["sent", "offline", "offline"] });
    const { plan } = await send([photo("a"), photo("b"), photo("c")], both, chose(nord, sued), worker);
    expect(summaryOf(plan, both)).toEqual({
      lines: ["Oma & Opa Nord: 3 gesendet", "Oma & Opa Süd: 1 gesendet, 2 nicht"],
      next: ONLY_THE_REST,
    });
  });

  it("says that nothing reached a Frame, and that a password is missing only as long as it is", async () => {
    const worker = fakeWorker({ birnbaum: ["refused"] });
    const { plan } = await send([photo("a"), photo("b")], both, chose(nord, sued), worker);
    expect(summaryOf(plan, [nord, without(sued)])).toEqual({
      lines: ["Oma & Opa Nord: 2 gesendet", "Oma & Opa Süd: Passwort fehlt"],
      next: ONLY_THE_REST,
    });
    expect(summaryOf(plan, both).lines[1]).toBe("Oma & Opa Süd: 2 nicht gesendet");
  });

  it("names no wrong Frame when Photos went to different ones", async () => {
    const old = photo("old");
    await send([old], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    const { plan } = await send([old, photo("new")], both, chose(nord));
    expect(summaryOf(plan, both)).toEqual({
      lines: ["Oma & Opa Nord: 1 gesendet", "Oma & Opa Süd: 1 gesendet"],
      next: "Jeder Rahmen zeigt die Fotos ab seinem nächsten Abruf, meist eins pro Abruf.",
    });
  });

  it("offers no retry for a Frame that was removed from the phone", async () => {
    const { plan } = await send([photo("a")], both, chose(nord, sued), fakeWorker({ birnbaum: ["offline"] }));
    expect(summaryOf(plan, [nord])).toEqual({ lines: ["Oma & Opa Nord: 1 gesendet"], next: NORD_WAITS });
  });

  // Up to 30 cards, each with about 3 MB of canvas, would stay in memory otherwise.
  it("needs nothing of the Photos themselves, so their cards can go", async () => {
    const worker = fakeWorker({ birnbaum: ["sent", "offline"] });
    const { plan } = await send([photo("a"), photo("b")], both, chose(nord, sued), worker);
    const kept = sentPlan(plan);
    for (const item of [...kept.items, ...kept.deliveries.flatMap(({ items }) => items)]) {
      expect(Object.keys(item)).toEqual(["delivery"]);
    }
    expect(summaryOf(kept, both)).toEqual({
      lines: ["Oma & Opa Nord: 2 gesendet", "Oma & Opa Süd: 1 gesendet, 1 nicht"],
      next: ONLY_THE_REST,
    });
  });

  it("announces each Frame's start on a phone with several", async () => {
    expect(sendingText({ frame: nord, item: photo("a") }, true)).toBe("Wird an „Oma & Opa Nord“ gesendet…");
    expect(sendingText({ frame: nord, item: photo("a") }, false)).toBe("");
    expect(sendingText(null, true)).toBe("");
  });
});
