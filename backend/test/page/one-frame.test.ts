import { describe, expect, it } from "vitest";
import { deletePhoto, loadAlbum, loadCrop, previewLoader } from "../../public/js/album.js";
import { oneFrame } from "../../public/js/one-frame.js";
import { loadSettings, saveSettings } from "../../public/js/settings.js";

// Stands in for the Worker: holds every answer back until the test gives it.
function slowWorker() {
  const requests: { password: string; answer: (res: Response) => void }[] = [];
  const fetch = (_url: string, init: RequestInit) =>
    new Promise<Response>((resolve) =>
      requests.push({ password: new Headers(init.headers).get("authorization")!.replace("Bearer ", ""), answer: resolve }),
    );
  return { fetch, requests };
}

// Long enough for every promise that can still settle.
const settled = () => new Promise((resolve) => setTimeout(resolve, 5));

const photo = { id: 1, from: "Luca", caption: "", sent: 1000, version: "a" };
const settings = { slideshowEveryMinutes: 180, checkEveryMinutes: 15, quietHours: { from: "22:00", to: "07:00" } };

describe("Requests for one Frame", () => {
  it("are all sent with its password, and answered while it is shown", async () => {
    const worker = slowWorker();
    const nord = oneFrame("apfelbaum");
    const answers = [
      nord.ask((password) => deletePhoto(1, password, worker.fetch)),
      nord.ask((password) => loadSettings(password, worker.fetch)),
    ];
    worker.requests[0].answer(new Response(null, { status: 204 }));
    worker.requests[1].answer(new Response("Unauthorized", { status: 401 }));
    expect(await Promise.all(answers)).toEqual([{ status: "ok" }, { status: "wrong password" }]);
    expect(worker.requests.map(({ password }) => password)).toEqual(["apfelbaum", "apfelbaum"]);
  });

  it.each([
    ["a delete", (password: string, fetch: ReturnType<typeof slowWorker>["fetch"]) => deletePhoto(1, password, fetch)],
    ["a preview", (password: string, fetch: ReturnType<typeof slowWorker>["fetch"]) => loadCrop(photo, password, fetch)],
    ["a load", (password: string, fetch: ReturnType<typeof slowWorker>["fetch"]) => loadAlbum(password, fetch)],
    ["loading the Settings", (password: string, fetch: ReturnType<typeof slowWorker>["fetch"]) => loadSettings(password, fetch)],
    ["a save", (password: string, fetch: ReturnType<typeof slowWorker>["fetch"]) => saveSettings(settings, password, fetch)],
  ])("never hand on the answer to %s once another Frame is shown, not even a 401", async (_what, request) => {
    for (const status of [200, 401]) {
      const worker = slowWorker();
      const nord = oneFrame("apfelbaum");
      let handedOn = false;
      nord.ask((password) => request(password, worker.fetch) as Promise<unknown>).finally(() => (handedOn = true));
      nord.close();
      for (const { answer } of worker.requests) answer(status === 401 ? new Response("", { status }) : Response.json({}));
      await settled();
      expect(handedOn).toBe(false);
    }
  });

  it("aren't even sent once another Frame is shown", () => {
    const worker = slowWorker();
    const nord = oneFrame("apfelbaum");
    nord.close();
    nord.ask((password) => deletePhoto(1, password, worker.fetch));
    expect(worker.requests).toEqual([]);
  });

  it("keep Photo 1 of one Frame off the other's cards", async () => {
    const worker = slowWorker();
    const cards: string[] = [];
    const view = (name: string, password: string) => {
      const frame = oneFrame(password);
      const previews = previewLoader(
        (wanted) => frame.ask((secret) => loadCrop(wanted, secret, worker.fetch)),
        (id, preview) => cards.push(`${name} ${id} ${preview.status}`),
      );
      return { ...frame, ...previews };
    };

    const nord = view("Nord", "apfelbaum");
    nord.show(photo);
    nord.close();
    const sued = view("Süd", "birnbaum");
    sued.show(photo);
    for (const { answer } of worker.requests) answer(new Response(new Uint8Array([1])));
    await settled();

    expect(worker.requests.map(({ password }) => password)).toEqual(["apfelbaum", "birnbaum"]);
    expect(cards).toEqual(["Nord 1 loading", "Süd 1 loading", "Süd 1 ok"]);
  });
});
