// The Upload Page: asks who is sending, lets them pick Photos, shows the two
// Crops of each exactly as the Frame will draw them, and sends the batch.
// The logic lives in the tested modules; this file wires them to the page.

import { setUpAlbum } from "./album-screen.js";
import { defaultBox, moveBox, zoomBox } from "./crop-box.js";
import { decodePhoto } from "./decode.js";
import { $, cloneCard } from "./dom.js";
import { DecoderUnavailable } from "./heic.js";
import { forgetPassword, loadIdentity, rememberName, rememberPassword } from "./identity.js";
import { prepareCrop, previewCrop } from "./prepare.js";
import { checkPassword, newUploadKey, sendAll, sizeWarning, whatHappensNext } from "./send.js";
import { setUpSettings } from "./settings-screen.js";
import { drawStrip, STRIP_HEIGHT } from "./strip.js";

/**
 * @typedef {import("./prepare.js").Orientation} Orientation
 * @typedef {import("./prepare.js").CropBox} CropBox
 * @typedef {import("./crop-box.js").Size} Size
 * @typedef {Record<Orientation, CropBox>} Boxes
 * @typedef {Record<Orientation, Uint8Array<ArrayBuffer>>} Crops
 *
 * One picked Photo on its way to the Frame.
 * @typedef {object} Item
 * @property {File} file
 * @property {string} key the same for every try at sending it
 * @property {"preparing" | "ready" | "too-large" | "unreadable" | "offline" | "sending" | "sent" | "failed"} state
 *   "offline": the HEIC decoder it needs didn't load, so preparing can be tried again
 * @property {string} [reason] why it failed
 * @property {Size} [size] of the working copy, which the boxes refer to
 * @property {Boxes} [boxes]
 * @property {Crops} [crops]
 * @property {string} [caption] its own Caption; left out, it has the batch's
 * @property {HTMLLIElement} card
 */

const ORIENTATIONS = /** @type {const} */ (["landscape", "portrait"]);
// Each card holds two preview canvases (about 3 MB); iOS limits how much
// canvas memory a page may have, so a batch stays well below it.
const MAX_BATCH = 30;
const storage = window.localStorage;

/** @type {Item[]} */
let batch = [];
let sharedCaption = "";
let sending = false;
// Photos are prepared one at a time: each holds a large working copy briefly.
let preparing = Promise.resolve();

// ---------------------------------------------------------------- screens --

/** @param {"who" | "password" | "batch" | "editor" | "album" | "settings"} id */
function show(id) {
  for (const screen of document.querySelectorAll(".screen")) {
    /** @type {HTMLElement} */ (screen).hidden = screen.id !== id;
  }
  window.scrollTo(0, 0);
}

/** @param {HTMLElement} screen @param {string} text */
function showProblem(screen, text) {
  const problem = $(".problem", screen);
  problem.textContent = text;
  problem.hidden = !text;
}

/** The first screen still needed: name, then password, then the batch. */
function next() {
  const { name, password } = loadIdentity(storage);
  if (!name) return askName();
  if (!password) return askPassword();
  $(".name", $("#batch")).textContent = name;
  show("batch");
  render(); // the Caption Strips carry the name
  album.refresh(); // for the Frame Status line
}

function askName() {
  const screen = $("#who");
  const input = /** @type {HTMLInputElement} */ ($("input", screen));
  input.value = loadIdentity(storage).name ?? "";
  showProblem(screen, "");
  show("who");
}

$("#who form").addEventListener("submit", (event) => {
  event.preventDefault();
  const input = /** @type {HTMLInputElement} */ ($("#who-name"));
  if (!rememberName(storage, input.value)) return showProblem($("#who"), "Please type your name.");
  next();
});

/** @param {string} [problem] */
function askPassword(problem = "") {
  const screen = $("#password");
  /** @type {HTMLInputElement} */ ($(".for-password-manager", screen)).value = loadIdentity(storage).name ?? "";
  /** @type {HTMLInputElement} */ ($("#password-input")).value = "";
  showProblem(screen, problem);
  show("password");
}

$("#password form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const screen = $("#password");
  const input = /** @type {HTMLInputElement} */ ($("#password-input"));
  const button = /** @type {HTMLButtonElement} */ ($("button", screen));
  button.disabled = true;
  showProblem(screen, "");
  const answer = await checkPassword(input.value);
  button.disabled = false;
  if (answer === "wrong") return showProblem(screen, "That isn't the family password.");
  if (answer === "too many tries") return showProblem(screen, "Too many tries. Wait a minute, then try again.");
  if (answer === "no connection") return showProblem(screen, "No connection. Try again when you're online.");
  rememberPassword(storage, input.value);
  next();
});

$("[data-action=not-me]").addEventListener("click", askName);

// ----------------------------------------------------------------- batch --

const picker = /** @type {HTMLInputElement} */ ($("#batch .pick input"));
picker.addEventListener("change", () => {
  const picked = [...(picker.files ?? [])];
  const room = MAX_BATCH - batch.length;
  for (const file of picked.slice(0, room)) addPhoto(file);
  showProblem(
    $("#batch"),
    picked.length > room
      ? `Up to ${MAX_BATCH} Photos at a time. Send these, then choose the other ${picked.length - room}.`
      : "",
  );
  if (picked.length) $(".what-next").textContent = ""; // it would cover the new cards
  picker.value = ""; // so the same Photos can be picked again
  render();
});

/** @param {File} file */
function addPhoto(file) {
  const card = cloneCard("#card");
  /** @type {Item} */
  const item = { file, key: newUploadKey(), state: "preparing", card };
  batch.push(item);
  $(".cards").append(card);

  for (const button of card.querySelectorAll(".preview")) {
    const orientation = /** @type {Orientation} */ (/** @type {HTMLElement} */ (button).dataset.orientation);
    button.addEventListener("click", () => openEditor(item, orientation));
  }
  const caption = /** @type {HTMLInputElement} */ ($(".caption", card));
  caption.addEventListener("input", () => {
    item.caption = caption.value;
    drawStrips(item);
  });
  $(".remove", card).addEventListener("click", () => {
    batch = batch.filter((other) => other !== item);
    card.remove();
    render();
  });
  $(".retry", card).addEventListener("click", () => {
    item.state = "preparing";
    preparing = preparing.then(() => prepare(item));
    render();
  });

  // Said at once, rather than after preparing and uploading it.
  if (sizeWarning(file)) item.state = "too-large";
  else preparing = preparing.then(() => prepare(item));
}

/** Decodes the Photo and makes both Crops with their boxes centred. @param {Item} item */
async function prepare(item) {
  await nextFrame(); // let the card appear before the work starts
  if (!batch.includes(item)) return; // removed while waiting
  try {
    const pixels = await decodePhoto(item.file);
    item.size = { width: pixels.width, height: pixels.height };
    const size = item.size;
    item.boxes = /** @type {Boxes} */ (Object.fromEntries(ORIENTATIONS.map((o) => [o, defaultBox(size, o)])));
    /** @type {Partial<Crops>} */
    const crops = {};
    for (const orientation of ORIENTATIONS) {
      crops[orientation] = prepareCrop(pixels, item.boxes[orientation], orientation);
      drawPreview(item, orientation, crops[orientation]);
      await nextFrame();
    }
    item.crops = /** @type {Crops} */ (crops);
    item.state = "ready";
  } catch (error) {
    item.state = error instanceof DecoderUnavailable ? "offline" : "unreadable";
  }
  render();
}

/** @param {Item} item @param {Orientation} orientation */
function previewContext(item, orientation) {
  const canvas = /** @type {HTMLCanvasElement} */ ($(`[data-orientation=${orientation}] canvas`, item.card));
  return /** @type {CanvasRenderingContext2D} */ (canvas.getContext("2d"));
}

/** Draws the Crop; render() adds its Caption Strip. @param {Item} item @param {Orientation} orientation @param {Uint8Array} bytes */
function drawPreview(item, orientation, bytes) {
  const preview = previewCrop(bytes, orientation);
  const data = /** @type {Uint8ClampedArray<ArrayBuffer>} */ (preview.data);
  previewContext(item, orientation).putImageData(new ImageData(data, preview.width, preview.height), 0, 0);
}

/** The Caption Strip on both previews, as the Frame will draw it. @param {Item} item */
function drawStrips(item) {
  if (!item.crops) return;
  const from = loadIdentity(storage).name ?? "";
  for (const orientation of ORIENTATIONS) {
    drawStrip(previewContext(item, orientation), from, item.caption ?? sharedCaption);
  }
}

const sharedInput = /** @type {HTMLInputElement} */ ($("#shared-caption"));
sharedInput.addEventListener("input", () => {
  sharedCaption = sharedInput.value;
  render();
});

/** Brings every card, the shared Caption and "Send all" up to date. */
function render() {
  for (const item of batch) {
    item.card.dataset.state = item.state;
    $(".status", item.card).textContent = STATUS_TEXT[item.state](item);
    const caption = /** @type {HTMLInputElement} */ ($(".caption", item.card));
    if (item.caption === undefined) caption.value = sharedCaption;
    drawStrips(item);
    for (const preview of item.card.querySelectorAll(".preview")) {
      /** @type {HTMLButtonElement} */ (preview).disabled = sending || !isSendable(item);
    }
    // Also while preparing, so one slow Photo can be taken out of the batch.
    /** @type {HTMLButtonElement} */ ($(".remove", item.card)).disabled = sending;
    const retry = /** @type {HTMLButtonElement} */ ($(".retry", item.card));
    retry.hidden = item.state !== "offline";
    retry.disabled = sending;
    caption.disabled = sending || item.state === "unreadable" || item.state === "too-large";
  }

  $("[data-empty]").hidden = batch.length > 0;
  $(".shared-caption").hidden = batch.length < 2;
  // What is sent was fixed when Send all was tapped; the cards must keep showing it.
  sharedInput.disabled = sending;
  if (batch.length === 0) sharedInput.value = sharedCaption = "";

  const sendable = batch.filter(isSendable).length;
  const stillPreparing = batch.some((item) => item.state === "preparing");
  const footer = $("#batch .send");
  footer.hidden = batch.length === 0 && !$(".summary", footer).textContent;
  const button = /** @type {HTMLButtonElement} */ ($("[data-action=send-all]"));
  button.hidden = batch.length === 0;
  button.disabled = sending || stillPreparing || sendable === 0;
  button.textContent = sending ? "Sending…" : stillPreparing ? "Preparing…" : `Send all (${sendable})`;
}

/** @type {Record<Item["state"], (item: Item) => string>} */
const STATUS_TEXT = {
  preparing: () => "Preparing…",
  ready: () => "",
  "too-large": (item) => sizeWarning(item.file) ?? "",
  unreadable: () => "Can't read this Photo. Remove it and try another.",
  offline: () => "No connection. This Photo needs a download before it can be shown.",
  sending: () => "Sending…",
  sent: () => "Sent",
  failed: (item) => `Not sent: ${item.reason}`,
};

/** @param {Item} item */
const isSendable = (item) => item.state === "ready" || item.state === "failed";

$("[data-action=send-all]").addEventListener("click", async () => {
  const { name, password } = loadIdentity(storage);
  if (!name || !password) return next();
  const toSend = batch.filter(isSendable);
  sending = true;
  $(".summary").textContent = "";
  $(".what-next").textContent = "";
  render();
  const awake = await keepScreenOn();

  const result = await sendAll(
    toSend.map((item) => ({
      key: item.key,
      landscape: /** @type {Crops} */ (item.crops).landscape,
      portrait: /** @type {Crops} */ (item.crops).portrait,
      original: item.file,
      ...(item.caption === undefined ? {} : { caption: item.caption }),
    })),
    {
      from: name,
      password,
      caption: sharedCaption,
      onProgress: (index, status) => {
        const item = toSend[index];
        if (status.status === "waiting") item.state = "ready";
        else item.state = status.status;
        if (status.status === "failed") item.reason = status.reason;
        render();
      },
    },
  );

  awake?.release().catch(() => {});
  sending = false;
  const sent = result.outcomes.filter((outcome) => outcome.status === "sent").length;
  for (const item of batch.filter((item) => item.state === "sent")) item.card.remove();
  batch = batch.filter((item) => item.state !== "sent");
  $(".summary").textContent = summary(sent, batch.filter((item) => item.state === "failed").length);
  $(".what-next").textContent = whatHappensNext(sent);
  render();

  if (result.wrongPassword) {
    forgetPassword(storage);
    askPassword("The family password has changed. Type the new one, then tap Send all again.");
  }
});

/** @param {number} sent @param {number} failed */
function summary(sent, failed) {
  const parts = [];
  if (sent) parts.push(`${sent} ${sent === 1 ? "Photo" : "Photos"} sent.`);
  if (failed) parts.push(`${failed} not sent; tap Send all to try ${failed === 1 ? "it" : "them"} again.`);
  return parts.join(" ");
}

// Sending a batch of originals takes a while; a locked phone would stop it.
async function keepScreenOn() {
  try {
    return await navigator.wakeLock?.request("screen");
  } catch {
    return undefined;
  }
}

// ------------------------------------------------- album and settings --

/** The family password changed, or was never right. @param {string} [problem] */
function passwordRefused(problem = "The family password has changed. Type the new one.") {
  forgetPassword(storage);
  askPassword(problem);
}

const password = () => loadIdentity(storage).password;

const album = setUpAlbum({ password, onWrongPassword: () => passwordRefused() });

$("[data-action=all-photos]").addEventListener("click", () => {
  show("album");
  album.open();
});

$("[data-action=back]", $("#album")).addEventListener("click", () => {
  show("batch");
  render();
});

const settings = setUpSettings({
  password,
  onWrongPassword: passwordRefused,
  onBack() {
    show("batch");
    render();
    $("[data-action=settings]").focus();
  },
});

$("[data-action=settings]").addEventListener("click", () => {
  show("settings");
  settings.open();
  album.refresh(); // for the Frame Status line
});

// ---------------------------------------------------------------- editor --

const editor = $("#editor");
const stage = /** @type {HTMLElement} */ ($(".stage", editor));
const stageCanvas = /** @type {HTMLCanvasElement} */ ($("canvas", stage));
const boxView = /** @type {HTMLElement} */ ($(".box", stage));

/** @type {{ item: Item, orientation: Orientation, pixels: ImageData, box: CropBox } | null} */
let editing = null;
// Counts editor openings and closings, so a decode that finishes after its
// editor was closed knows it is no longer wanted.
let editorSession = 0;
/** Fingers on the stage, by pointer id, in screen pixels. @type {Map<number, { x: number, y: number }>} */
const fingers = new Map();

/** @param {Item} item @param {Orientation} orientation */
async function openEditor(item, orientation) {
  if (sending || item.state !== "ready" && item.state !== "failed" || !item.boxes) return;
  $(".editor-title", editor).textContent = orientation === "landscape" ? "Landscape" : "Portrait";
  editor.dataset.orientation = orientation;
  editor.dataset.loading = "";
  show("editor");
  const session = ++editorSession;
  const pixels = await decodePhoto(item.file).catch(() => null);
  // Cancelled, or another Photo opened, while this one was decoding.
  if (session !== editorSession) return;
  if (!pixels) return closeEditor();
  delete editor.dataset.loading;
  stageCanvas.width = pixels.width;
  stageCanvas.height = pixels.height;
  /** @type {CanvasRenderingContext2D} */ (stageCanvas.getContext("2d")).putImageData(pixels, 0, 0);
  editing = { item, orientation, pixels, box: item.boxes[orientation] };
  const cropHeight = orientation === "landscape" ? 480 : 800;
  $(".strip", boxView).style.height = `${(STRIP_HEIGHT / cropHeight) * 100}%`;
  drawBox();
}

function drawBox() {
  if (!editing) return;
  const { box, pixels } = editing;
  boxView.style.left = `${(box.x / pixels.width) * 100}%`;
  boxView.style.top = `${(box.y / pixels.height) * 100}%`;
  boxView.style.width = `${(box.width / pixels.width) * 100}%`;
  boxView.style.height = `${(box.height / pixels.height) * 100}%`;
}

function closeEditor() {
  editorSession++;
  editing = null;
  fingers.clear();
  stageCanvas.width = stageCanvas.height = 0; // free the working copy (iOS)
  show("batch");
  render();
}

/** Screen pixels to the working copy's pixels. */
function photoScale() {
  return /** @type {NonNullable<typeof editing>} */ (editing).pixels.width / stageCanvas.getBoundingClientRect().width;
}

/** @param {number} x @param {number} y screen pixels */
function toPhoto(x, y) {
  const rect = stageCanvas.getBoundingClientRect();
  const scale = photoScale();
  return { x: (x - rect.left) * scale, y: (y - rect.top) * scale };
}

stage.addEventListener("pointerdown", (event) => {
  fingers.set(event.pointerId, { x: event.clientX, y: event.clientY });
  stage.setPointerCapture(event.pointerId); // keep following a finger that leaves the stage
});

stage.addEventListener("pointermove", (event) => {
  const before = fingers.get(event.pointerId);
  if (!editing || !before) return;
  const size = { width: editing.pixels.width, height: editing.pixels.height };
  if (fingers.size === 1) {
    const scale = photoScale();
    editing.box = moveBox(editing.box, (event.clientX - before.x) * scale, (event.clientY - before.y) * scale, size);
  } else {
    // Two fingers: the box follows their midpoint and grows as they spread.
    const [a, b] = [...fingers.values()];
    const other = a === before ? b : a;
    const now = { x: event.clientX, y: event.clientY };
    const spreadBefore = Math.hypot(before.x - other.x, before.y - other.y);
    const spreadNow = Math.hypot(now.x - other.x, now.y - other.y);
    const middle = toPhoto((now.x + other.x) / 2, (now.y + other.y) / 2);
    const scale = photoScale();
    const moved = moveBox(editing.box, ((now.x - before.x) / 2) * scale, ((now.y - before.y) / 2) * scale, size);
    if (spreadNow > 0) editing.box = zoomBox(moved, spreadBefore / spreadNow, middle, size);
  }
  fingers.set(event.pointerId, { x: event.clientX, y: event.clientY });
  drawBox();
});

for (const type of ["pointerup", "pointercancel"]) {
  stage.addEventListener(type, (event) => fingers.delete(/** @type {PointerEvent} */ (event).pointerId));
}

// A mouse wheel or trackpad does what pinching does.
stage.addEventListener(
  "wheel",
  (event) => {
    if (!editing) return;
    event.preventDefault();
    const size = { width: editing.pixels.width, height: editing.pixels.height };
    editing.box = zoomBox(editing.box, Math.exp(-event.deltaY / 500), toPhoto(event.clientX, event.clientY), size);
    drawBox();
  },
  { passive: false },
);

$("[data-action=cancel]", editor).addEventListener("click", closeEditor);

$("[data-action=centre]", editor).addEventListener("click", () => {
  if (!editing) return;
  editing.box = defaultBox(editing.pixels, editing.orientation);
  drawBox();
});

$("[data-action=done]", editor).addEventListener("click", () => {
  if (!editing) return;
  const { item, orientation, pixels, box } = editing;
  const boxes = /** @type {Boxes} */ (item.boxes);
  const crops = /** @type {Crops} */ (item.crops);
  boxes[orientation] = box;
  crops[orientation] = prepareCrop(pixels, box, orientation);
  drawPreview(item, orientation, crops[orientation]);
  closeEditor();
});

// ------------------------------------------------------------------ start --

/** @returns {Promise<void>} */
const nextFrame = () => new Promise((resolve) => requestAnimationFrame(() => setTimeout(resolve)));

render();
next();
