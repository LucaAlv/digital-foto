// The "All Photos" screen with its trash, and the Frame Status line there and
// on the other screens, for one Frame at a time. The logic is in album.js; this
// wires it to the page.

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
} from "./album.js";
import { $, cloneCard, fillFrameChoice, fleeting } from "./dom.js";
import { oneFrame } from "./one-frame.js";
import { previewCrop } from "./prepare.js";

/**
 * @typedef {import("./album.js").Photo} Photo
 * @typedef {import("./album.js").TrashedPhoto} TrashedPhoto
 * @typedef {import("./identity.js").KnownFrame} KnownFrame
 * @typedef {import("./identity.js").UsableFrame} UsableFrame
 * @typedef {Extract<Awaited<ReturnType<typeof loadAlbum>>, { status: "ok" }>} Album
 */

// Each preview is a request, and the Worker takes 100 a minute.
const AT_ONCE = 12;

/**
 * @param {object} options
 * @param {() => KnownFrame[]} options.frames what the phone knows right now
 * @param {(frame: UsableFrame) => void} options.onWrongPassword
 * @param {(of: import("./identity.js").FrameName, password: string) => void} options.onNamed an answer said which Frame it is about
 * @param {(id: string) => void} options.onPick another Frame was picked in the drop-down
 * @returns {{ open: (frame: UsableFrame) => void, view: (frame: UsableFrame) => Promise<void>, render: () => void }}
 *   view: for the Frame Status line, while another screen is showing
 */
export function setUpAlbum({ frames, onWrongPassword, onNamed, onPick }) {
  const screen = $("#album");
  const list = $(".album-cards", screen);
  const message = $(".album-message", screen);
  const more = $("[data-action=more]", screen);
  const toggle = $("[data-action=toggle-trash]", screen);
  const back = /** @type {HTMLButtonElement} */ ($("[data-action=back]", screen));
  const choice = /** @type {HTMLSelectElement} */ ($("#album-frame"));
  const say = fleeting(message);

  /**
   * The Frame on show, with everything that is only about it. Every Frame has a
   * Photo 1, so its cards and previews go when another one is shown.
   * @type {ReturnType<typeof startView> | null}
   */
  let current = null;
  /** @type {Album | null} */
  let album = null;
  let inTrash = false;
  let limit = AT_ONCE;
  let problem = "";
  // Counts refreshes and changes, so an answer that was overtaken by a newer
  // one, or by a delete, is dropped.
  let latest = 0;

  /** @param {UsableFrame} frame */
  function startView(frame) {
    const requests = oneFrame(frame.password);
    /** Cards by Photo id, kept so their previews stay drawn. @type {Map<number, HTMLLIElement>} */
    const cards = new Map();
    const previews = previewLoader(
      (photo) => requests.ask((password) => loadCrop(photo, password)),
      (id, preview) => {
        if (preview.status === "wrong password") {
          // Once is enough: asking hides this screen, and other previews may be refused too.
          if (!screen.hidden) onWrongPassword(frame);
          return;
        }
        const card = /** @type {HTMLElement} */ (cards.get(id));
        $(".retry", card).hidden = preview.status !== "failed";
        $(".status", card).textContent = preview.status === "failed" ? preview.reason : "";
        if (preview.status === "loading") card.dataset.state = "preparing";
        else if (preview.status === "failed") card.dataset.state = "failed";
        else {
          delete card.dataset.state;
          drawSmall(/** @type {HTMLCanvasElement} */ ($("canvas", card)), preview.bytes);
        }
      },
    );
    return { frame, requests, cards, previews, /** Deletes and restores under way. */ changes: 0 };
  }

  /** Nothing of the Frame shown before stays, and nothing of it can still arrive. @param {UsableFrame} frame */
  function switchTo(frame) {
    if (current?.frame.password === frame.password) return;
    current?.requests.close();
    current = startView(frame);
    album = null;
    problem = "";
    inTrash = false;
    limit = AT_ONCE;
    say("");
  }

  const now = () => Math.floor(Date.now() / 1000);

  async function refresh() {
    if (!current) return;
    const { frame, requests } = current;
    const mine = ++latest;
    const answer = await requests.ask(loadAlbum);
    if (mine !== latest) return;
    if (answer.status === "ok") {
      onNamed(answer.of, frame.password);
      album = answer;
      problem = "";
    } else if (answer.status === "failed") {
      problem = `Fotos können nicht geladen werden: ${answer.reason}. Geh zurück und öffne „Alle Fotos“ noch mal.`;
    } else if (!screen.hidden) {
      // On the batch screen it can wait: "Send all" asks again by itself.
      return onWrongPassword(frame);
    }
    render();
  }

  /** With several Frames, none can be left until a delete is answered, so its failure is never hidden. */
  function lockWhileChanging() {
    choice.disabled = back.disabled = frames().length > 1 && (current?.changes ?? 0) > 0;
  }

  function render() {
    const known = frames();
    const several = known.length > 1;
    for (const line of document.querySelectorAll(".frame-status")) {
      line.textContent = album ? frameStatusLine(album.frame, album, now(), album.of.name) : "";
    }
    // Above the Photos to send, it would look like where they go.
    if (several) $("#batch .frame-status").textContent = "";

    fillFrameChoice(choice, known, known.find(({ password }) => password === current?.frame.password)?.id ?? null);
    $(".hint", /** @type {HTMLElement} */ (choice.closest(".frame-choice"))).hidden = inTrash;
    lockWhileChanging();
    $("h1", screen).textContent = inTrash ? "Zuletzt gelöscht" : "Alle Fotos";
    toggle.textContent = inTrash ? "Alle Fotos" : `Zuletzt gelöscht${album?.trash.length ? ` (${album.trash.length})` : ""}`;

    /** @type {(Photo | TrashedPhoto)[]} */
    const photos = (inTrash ? album?.trash : album?.photos) ?? [];
    const shown = screen.hidden ? [] : photos.slice(0, limit);
    list.replaceChildren(...shown.map(cardFor));
    more.hidden = photos.length <= limit;

    const empty = inTrash ? "In den letzten 30 Tagen wurde nichts gelöscht." : "Noch keine Fotos.";
    $(".album-note", screen).textContent = problem || (!album ? "Wird geladen…" : photos.length ? "" : empty);
    $(".album-note", screen).classList.toggle("problem", problem !== "");
  }

  /** @param {Photo | TrashedPhoto} photo */
  function cardFor(photo) {
    const view = /** @type {NonNullable<typeof current>} */ (current); // it has Photos, so there is one
    const card = view.cards.get(photo.id) ?? newCard(view, photo.id);
    const sent = sentOn(photo.sent);
    $(".album-caption", card).textContent = photo.caption;
    $(".album-details", card).textContent = "deleted" in photo ? `${photo.from} · ${trashLine(photo, now())}` : `${photo.from} · ${sent}`;
    $("canvas", card).setAttribute("aria-label", photo.caption || `Foto von ${photo.from}`);
    const button = $(".change", card);
    button.textContent = inTrash ? "Wiederherstellen" : "Löschen";
    button.setAttribute("aria-label", changeLabel(photo, sent, inTrash ? "restore" : "delete"));
    view.previews.show(photo);
    return card;
  }

  /** Its buttons belong to this Frame for good. @param {NonNullable<typeof current>} view @param {number} id */
  function newCard(view, id) {
    const card = cloneCard("#album-card");
    view.cards.set(id, card);
    $(".change", card).addEventListener("click", () => change(view, id));
    $(".retry", card).addEventListener("click", () => view.previews.retry(id));
    return card;
  }

  /** Deletes a Photo, or restores it from the trash. @param {NonNullable<typeof current>} view @param {number} id */
  async function change(view, id) {
    const restoring = inTrash;
    const button = /** @type {HTMLButtonElement} */ ($(".change", /** @type {HTMLElement} */ (view.cards.get(id))));
    button.disabled = true;
    view.changes++;
    lockWhileChanging();
    const answer = await view.requests.ask((password) => (restoring ? restorePhoto : deletePhoto)(id, password));
    view.changes--;
    button.disabled = false;
    lockWhileChanging();
    if (answer.status === "wrong password") {
      if (!screen.hidden) onWrongPassword(view.frame);
      return;
    }
    if (answer.status === "failed") {
      return say(`Nicht ${restoring ? "wiederhergestellt" : "gelöscht"}: ${answer.reason}`);
    }
    say(changedText(restoring ? "restore" : "delete", frames().length > 1 ? album?.of.name : undefined));
    message.focus({ preventScroll: true }); // the button that had the focus is gone
    await refresh();
  }

  choice.addEventListener("change", () => onPick(choice.value));
  toggle.addEventListener("click", () => {
    inTrash = !inTrash;
    limit = AT_ONCE;
    say("");
    render();
    window.scrollTo(0, 0);
  });
  more.addEventListener("click", () => {
    limit += AT_ONCE;
    render();
  });
  // A page on the home screen stays open for days.
  document.addEventListener("visibilitychange", () => {
    if (!document.hidden) refresh();
  });

  return {
    render,
    view(frame) {
      switchTo(frame);
      render();
      return refresh();
    },
    open(frame) {
      switchTo(frame);
      inTrash = false;
      limit = AT_ONCE;
      say("");
      render();
      refresh();
    },
  };
}

// Crops are drawn full size here and then scaled down, so each card only holds
// a small canvas (iOS limits how much a page may have).
const fullSize = document.createElement("canvas");

/** @param {HTMLCanvasElement} canvas @param {Uint8Array} bytes */
function drawSmall(canvas, bytes) {
  const { data, width, height } = previewCrop(bytes, "landscape");
  fullSize.width = width;
  fullSize.height = height;
  const pixels = new ImageData(/** @type {Uint8ClampedArray<ArrayBuffer>} */ (data), width, height);
  /** @type {CanvasRenderingContext2D} */ (fullSize.getContext("2d")).putImageData(pixels, 0, 0);
  const context = /** @type {CanvasRenderingContext2D} */ (canvas.getContext("2d"));
  context.imageSmoothingQuality = "high";
  context.drawImage(fullSize, 0, 0, canvas.width, canvas.height);
}
