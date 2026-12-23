import { describe, expect, it } from "vitest";
import {
  addPassword,
  forgetPassword,
  frameToAskFor,
  loadIdentity,
  nameFrame,
  rememberFrame,
  rememberName,
  rememberViewed,
  removeFrame,
  viewedFrame,
} from "../../public/js/identity.js";

const nord = { id: "nord", name: "Oma & Opa Nord" };
const sued = { id: "sued", name: "Oma & Opa Süd" };

// A phone's localStorage, as far as the Upload Page uses it.
function phoneStorage(stored: Record<string, string> = {}) {
  const items = new Map(Object.entries(stored));
  return {
    getItem: (key: string) => items.get(key) ?? null,
    setItem: (key: string, value: string) => void items.set(key, value),
    removeItem: (key: string) => void items.delete(key),
  };
}

// A phone that knows both Frames.
function phoneWithBoth() {
  const storage = phoneStorage();
  rememberFrame(storage, nord, "apfelbaum");
  rememberFrame(storage, sued, "birnbaum");
  return storage;
}

// As the page before it knew several Frames left it.
const oldPhone = () => phoneStorage({ name: "Anna", password: "apfelbaum" });

const framesOn = (storage: ReturnType<typeof phoneStorage>) => loadIdentity(storage).frames;

describe("Who is sending", () => {
  it("is unknown on a phone that hasn't been asked yet", () => {
    expect(loadIdentity(phoneStorage())).toEqual({ name: null, frames: [] });
  });

  it("is remembered on the phone once given", () => {
    const storage = phoneStorage();
    rememberName(storage, "  Oma Liesel ");
    expect(loadIdentity(storage).name).toBe("Oma Liesel");
  });

  it("isn't remembered when the name is blank", () => {
    const storage = phoneStorage();
    expect(rememberName(storage, "   ")).toBe(false);
    expect(loadIdentity(storage).name).toBeNull();
  });
});

describe("The Frames on a phone", () => {
  it("are remembered with their passwords", () => {
    expect(framesOn(phoneWithBoth())).toEqual([
      { ...nord, password: "apfelbaum" },
      { ...sued, password: "birnbaum" },
    ]);
  });

  it("never have the same Frame twice", () => {
    const storage = phoneWithBoth();
    rememberFrame(storage, { id: "nord", name: "Oma Nord" }, "kirschbaum");
    expect(framesOn(storage)).toEqual([
      { id: "nord", name: "Oma Nord", password: "kirschbaum" },
      { ...sued, password: "birnbaum" },
    ]);
  });

  it("are all kept when two tabs each add one", () => {
    const storage = phoneStorage();
    loadIdentity(storage); // the first tab has read the empty list
    rememberFrame(storage, sued, "birnbaum"); // the second tab
    rememberFrame(storage, nord, "apfelbaum"); // the first tab
    expect(framesOn(storage).map(({ id }) => id)).toEqual(["sued", "nord"]);
  });

  it("lose only the removed one", () => {
    const storage = phoneWithBoth();
    removeFrame(storage, "nord");
    expect(framesOn(storage)).toEqual([{ ...sued, password: "birnbaum" }]);
  });

  it.each(["{", "null", "7", '{"id":"nord"}', '[null, 3, {"id":"nord"}]'])("count as none when damaged: %s", (frames) => {
    expect(framesOn(phoneStorage({ frames }))).toEqual([]);
    expect(framesOn(phoneStorage({ frames, password: "apfelbaum" }))).toEqual([{ id: null, name: null, password: "apfelbaum" }]);
  });
});

describe("A password the Worker refused", () => {
  it("is forgotten for its Frame only, which stays with its name", () => {
    const storage = phoneWithBoth();
    rememberName(storage, "Luca");
    forgetPassword(storage, "apfelbaum");
    expect(loadIdentity(storage)).toEqual({
      name: "Luca",
      frames: [
        { ...nord, password: null },
        { ...sued, password: "birnbaum" },
      ],
    });
  });

  it("forgets nothing when another one was typed in meanwhile", () => {
    const storage = phoneWithBoth();
    rememberFrame(storage, nord, "kirschbaum");
    forgetPassword(storage, "apfelbaum");
    expect(framesOn(storage)[0]).toEqual({ ...nord, password: "kirschbaum" });
  });
});

describe("A phone with the single password from before", () => {
  it("knows one Frame, without a name yet", () => {
    expect(loadIdentity(oldPhone())).toEqual({ name: "Anna", frames: [{ id: null, name: null, password: "apfelbaum" }] });
    expect(viewedFrame(oldPhone())).toEqual({ id: null, name: null, password: "apfelbaum" });
  });

  it("learns the name from the next answer", () => {
    const storage = oldPhone();
    nameFrame(storage, nord, "apfelbaum");
    expect(framesOn(storage)).toEqual([{ ...nord, password: "apfelbaum" }]);
    removeFrame(storage, "nord");
    expect(framesOn(storage)).toEqual([]); // the old password doesn't come back
  });

  it("forgets it when it is refused, and only then", () => {
    const storage = oldPhone();
    forgetPassword(storage, "another");
    expect(framesOn(storage)).toHaveLength(1);
    forgetPassword(storage, "apfelbaum");
    expect(framesOn(storage)).toEqual([]);
  });
});

describe("An answer that names its Frame", () => {
  it("picks up a new name", () => {
    const storage = phoneWithBoth();
    nameFrame(storage, { id: "nord", name: "Oma Nord" }, "apfelbaum");
    expect(framesOn(storage)[0]).toEqual({ id: "nord", name: "Oma Nord", password: "apfelbaum" });
  });

  it("doesn't bring back a Frame that was removed, or a password that was replaced", () => {
    const storage = phoneWithBoth();
    removeFrame(storage, "nord");
    nameFrame(storage, nord, "apfelbaum");
    rememberFrame(storage, sued, "kirschbaum");
    nameFrame(storage, sued, "birnbaum");
    expect(framesOn(storage)).toEqual([{ ...sued, password: "kirschbaum" }]);
  });

  it("moves the password when it now belongs to another Frame", () => {
    const storage = phoneStorage();
    rememberFrame(storage, nord, "apfelbaum");
    nameFrame(storage, sued, "apfelbaum");
    expect(framesOn(storage)).toEqual([
      { ...nord, password: null },
      { ...sued, password: "apfelbaum" },
    ]);
  });

  it("moves it to an entry that is there already, too", () => {
    const storage = phoneWithBoth();
    nameFrame(storage, sued, "apfelbaum");
    expect(framesOn(storage)).toEqual([
      { ...nord, password: null },
      { ...sued, password: "apfelbaum" },
    ]);
  });
});

describe("The Frame shown last", () => {
  it("is remembered", () => {
    const storage = phoneWithBoth();
    rememberViewed(storage, "sued");
    expect(viewedFrame(storage)?.id).toBe("sued");
  });

  it("is the first one with a password when none is remembered, or that one can't be shown", () => {
    const storage = phoneWithBoth();
    expect(viewedFrame(storage)?.id).toBe("nord");
    rememberViewed(storage, "nord");
    forgetPassword(storage, "apfelbaum");
    expect(viewedFrame(storage)?.id).toBe("sued");
    removeFrame(storage, "sued");
    expect(viewedFrame(storage)).toBeNull();
  });
});

describe("The Frame whose password is asked for when none has one", () => {
  it("is the one shown last, or else the first", () => {
    const storage = phoneWithBoth();
    forgetPassword(storage, "apfelbaum");
    forgetPassword(storage, "birnbaum");
    expect(frameToAskFor(storage)).toEqual({ ...nord, password: null });
    rememberViewed(storage, "sued");
    expect(frameToAskFor(storage)).toEqual({ ...sued, password: null });
  });

  it("is open on a phone that knows none", () => {
    expect(frameToAskFor(phoneStorage())).toBeNull();
  });
});

describe("A password typed in", () => {
  // Answers by password: with its Frame, 401 for any other, or no connection.
  function worker(online = true) {
    const asked: string[] = [];
    const passwords: Record<string, typeof nord> = { apfelbaum: nord, birnbaum: sued };
    const send = async (_url: string, init: RequestInit) => {
      const password = new Headers(init.headers).get("authorization")!.replace("Bearer ", "");
      asked.push(password);
      if (!online) throw new TypeError("Load failed");
      const frame = passwords[password];
      return frame ? Response.json({ frame, status: null }) : new Response("Unauthorized", { status: 401 });
    };
    return { send, asked };
  }
  const wanted = () => true;

  it("is remembered for the Frame it belongs to", async () => {
    const storage = phoneStorage();
    expect(await addPassword(storage, "birnbaum", { send: worker().send, stillWanted: wanted })).toEqual({
      status: "right",
      frame: sued,
      known: false,
    });
    expect(framesOn(storage)).toEqual([{ ...sued, password: "birnbaum" }]);
  });

  it("says when the phone could use that Frame already", async () => {
    const storage = phoneWithBoth();
    const { send } = worker();
    expect(await addPassword(storage, "birnbaum", { send, stillWanted: wanted })).toMatchObject({ known: true });
    forgetPassword(storage, "birnbaum");
    expect(await addPassword(storage, "birnbaum", { send, stillWanted: wanted })).toMatchObject({ known: false });
    expect(framesOn(storage)).toHaveLength(2);
  });

  it("changes nothing when it is wrong or there is no connection", async () => {
    const storage = phoneWithBoth();
    const before = framesOn(storage);
    expect(await addPassword(storage, "tippfehler", { send: worker().send, stillWanted: wanted })).toEqual({ status: "wrong" });
    expect(await addPassword(storage, "apfelbaum", { send: worker(false).send, stillWanted: wanted })).toEqual({
      status: "no connection",
    });
    expect(framesOn(storage)).toEqual(before);
  });

  it("names the Frame of an old password first, so both are kept", async () => {
    const storage = oldPhone();
    const { send, asked } = worker();
    expect(await addPassword(storage, "birnbaum", { send, stillWanted: wanted })).toMatchObject({ frame: sued, known: false });
    expect(asked).toEqual(["apfelbaum", "birnbaum"]);
    expect(framesOn(storage)).toEqual([
      { ...nord, password: "apfelbaum" },
      { ...sued, password: "birnbaum" },
    ]);
  });

  it("recognises the old password itself", async () => {
    const storage = oldPhone();
    expect(await addPassword(storage, "apfelbaum", { send: worker().send, stillWanted: wanted })).toMatchObject({ known: true });
    expect(framesOn(storage)).toEqual([{ ...nord, password: "apfelbaum" }]);
    removeFrame(storage, "nord");
    expect(framesOn(storage)).toEqual([]);
  });

  it("takes the place of an old password the Worker refuses", async () => {
    const storage = phoneStorage({ password: "abgelaufen" });
    expect(await addPassword(storage, "birnbaum", { send: worker().send, stillWanted: wanted })).toMatchObject({ frame: sued });
    expect(framesOn(storage)).toEqual([{ ...sued, password: "birnbaum" }]);
  });

  it("leaves an old password alone without a connection", async () => {
    const storage = oldPhone();
    expect(await addPassword(storage, "birnbaum", { send: worker(false).send, stillWanted: wanted })).toEqual({
      status: "no connection",
    });
    expect(framesOn(storage)).toEqual([{ id: null, name: null, password: "apfelbaum" }]);
  });

  it.each([1, 2])("stores nothing when it was cancelled during check %i", async (cancelledDuring) => {
    const storage = oldPhone();
    const { send, asked } = worker();
    const stillWanted = () => asked.length < cancelledDuring;
    expect(await addPassword(storage, "birnbaum", { send, stillWanted })).toEqual({ status: "cancelled" });
    expect(framesOn(storage).map(({ password }) => password)).toEqual(["apfelbaum"]);
  });
});
