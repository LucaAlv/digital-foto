// The "All Photos" screen with its trash, and the Frame Status line there and
// on the batch screen. The logic is in album.js; this wires it to the page.

import {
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
import { $, cloneCard } from "./dom.js";
import { previewCrop } from "./prepare.js";

/**
 * @typedef {import("./album.js").Photo} Photo
 * @typedef {import("./album.js").TrashedPhoto} TrashedPhoto
 */

// Each preview is a request, and the Worker takes 100 a minute.
const AT_ONCE = 12;

/**
 * @param {{ password: () => string | null, onWrongPassword: () => void }} options
 * @returns {{ open: () => void, refresh: () => Promise<void> }}
 */
export function setUpAlbum({ password, onWrongPassword }) {
  const screen = $("#album");
  const list = $(".album-cards", screen);
  const message = $(".album-message", screen);
  const more = $("[data-action=more]", screen);
  const toggle = $("[data-action=toggle-trash]", screen);

  /** @type {{ photos: Photo[], trash: TrashedPhoto[], frame: import("./album.js").FrameStatus | null } | null} */
  let album = null;
  let inTrash = false;
  let limit = AT_ONCE;
  let problem = "";
  // Counts refreshes and changes, so an answer that was overtaken by a newer
  // one, or by a delete, is dropped.
  let latest = 0;
  /** Cards by Photo id, kept so their previews stay drawn. @type {Map<number, HTMLLIElement>} */
  const cards = new Map();

  /** @type {ReturnType<typeof setTimeout> | undefined} */
  let messageTimer;
  /** Shown over the list, so it goes away by itself. @param {string} text */
  function say(text) {
    clearTimeout(messageTimer);
    message.textContent = text;
    if (text) messageTimer = setTimeout(() => say(""), 8000);
  }

  const now = () => Math.floor(Date.now() / 1000);

  async function refresh() {
    const secret = password();
    if (!secret) return;
    const mine = ++latest;
    const answer = await loadAlbum(secret);
    if (mine !== latest) return;
    if (answer.status === "ok") {
      album = answer;
      problem = "";
    } else if (answer.status === "failed") {
      problem = `Fotos können nicht geladen werden: ${answer.reason}. Geh zurück und öffne „Alle Fotos“ noch mal.`;
    } else if (!screen.hidden) {
      // On the batch screen it can wait: "Send all" asks again by itself.
      return onWrongPassword();
    }
    render();
  }

  function render() {
    for (const line of document.querySelectorAll(".frame-status")) {
      line.textContent = album ? frameStatusLine(album.frame, album, now()) : "";
    }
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
    const card = cards.get(photo.id) ?? newCard(photo.id);
    const sent = sentOn(photo.sent);
    $(".album-caption", card).textContent = photo.caption;
    $(".album-details", card).textContent = "deleted" in photo ? `${photo.from} · ${trashLine(photo, now())}` : `${photo.from} · ${sent}`;
    $("canvas", card).setAttribute("aria-label", photo.caption || `Foto von ${photo.from}`);
    const button = $(".change", card);
    button.textContent = inTrash ? "Wiederherstellen" : "Löschen";
    button.setAttribute("aria-label", changeLabel(photo, sent, inTrash ? "restore" : "delete"));
    previews.show(photo);
    return card;
  }

  /** @param {number} id */
  function newCard(id) {
    const card = cloneCard("#album-card");
    cards.set(id, card);
    $(".change", card).addEventListener("click", () => change(id));
    $(".retry", card).addEventListener("click", () => previews.retry(id));
    return card;
  }

  const previews = previewLoader(
    (photo) => loadCrop(photo, password() ?? ""),
    (id, preview) => {
      if (preview.status === "wrong password") {
        // Once is enough: asking hides this screen, and other previews may be refused too.
        if (!screen.hidden) onWrongPassword();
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

  /** Deletes a Photo, or restores it from the trash. @param {number} id */
  async function change(id) {
    const secret = password();
    if (!secret) return onWrongPassword();
    const restoring = inTrash;
    const button = /** @type {HTMLButtonElement} */ ($(".change", /** @type {HTMLElement} */ (cards.get(id))));
    button.disabled = true;
    const answer = await (restoring ? restorePhoto : deletePhoto)(id, secret);
    button.disabled = false;
    if (answer.status === "wrong password") return onWrongPassword();
    if (answer.status === "failed") {
      return say(`Nicht ${restoring ? "wiederhergestellt" : "gelöscht"}: ${answer.reason}`);
    }
    say(
      restoring
        ? "Wiederhergestellt. Es ist wieder unter „Alle Fotos“ und kommt wieder in die Diashow."
        : "Gelöscht. Unter „Zuletzt gelöscht“ kannst du es 30 Tage lang wiederherstellen.",
    );
    message.focus({ preventScroll: true }); // the button that had the focus is gone
    await refresh();
  }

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
    refresh,
    open() {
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
