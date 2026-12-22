// The Upload Page: asks who is sending, lets them pick Photos, shows the two
// Crops of each exactly as the Frame will draw them, and sends the batch.
// The logic lives in the tested modules; this file wires them to the page.

import { setUpAlbum } from "./album-screen.js";
import { defaultBox, moveBox, zoomBox } from "./crop-box.js";
import { decodePhoto } from "./decode.js";
import { cardLines, isThrough, keepChoice, locked, newDelivery, sendingText, sendPlan, sendToFrames, sentPlan, summaryOf } from "./deliver.js";
import { $, cloneCard } from "./dom.js";
import { DecoderUnavailable } from "./heic.js";
import {
  addPassword,
  forgetPassword,
  frameToAskFor,
  loadIdentity,
  nameFrame,
  rememberName,
  rememberViewed,
  removeFrame,
  viewedFrame,
} from "./identity.js";
import { prepareCrop, previewCrop } from "./prepare.js";
import { limitMessage, MAX_BATCH, newUploadKey, sizeWarning } from "./send.js";
import { setUpSettings } from "./settings-screen.js";
import { drawStrip, STRIP_HEIGHT } from "./strip.js";

/**
 * @typedef {import("./prepare.js").Orientation} Orientation
 * @typedef {import("./prepare.js").CropBox} CropBox
 * @typedef {import("./crop-box.js").Size} Size
 * @typedef {Record<Orientation, CropBox>} Boxes
 * @typedef {Record<Orientation, Uint8Array<ArrayBuffer>>} Crops
 *
 * One picked Photo: what deliver.js needs to send it, and its card.
 * @typedef {object} OnThePage
 * @property {Size} [size] of the working copy, which the boxes refer to
 * @property {Boxes} [boxes]
 * @property {Crops} [crops]
 * @property {HTMLLIElement} card
 * @typedef {import("./deliver.js").Item & OnThePage} Item
 *
 * @typedef {import("./deliver.js").SendPlan<Item>} SendPlan
 * @typedef {import("./identity.js").KnownFrame} KnownFrame
 * @typedef {import("./identity.js").UsableFrame} UsableFrame
 */

const ORIENTATIONS = /** @type {const} */ (["landscape", "portrait"]);
const storage = window.localStorage;

/** @type {Item[]} */
let batch = [];
let sharedCaption = "";
/** Ids of the Frames ticked for sending. Never stored: each batch is chosen anew. @type {Set<string>} */
const chosen = new Set();
/** What a tap on the button would do now, as render() last showed it. @type {SendPlan} */
let plan;
/** The send under way. @type {{ plan: SendPlan, now: import("./deliver.js").Now | null } | null} */
let sending = null;
/** The last send, for the summary. @type {import("./deliver.js").SentPlan | null} */
let done = null;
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

const framesOnPhone = () => loadIdentity(storage).frames;
const knowsSeveral = () => framesOnPhone().length > 1;
/** As the phone knows it right now. @param {KnownFrame["id"]} id */
const frameById = (id) => framesOnPhone().find((frame) => frame.id === id);

/** The first screen still needed: name, then a password, then the batch. */
function next() {
  const { name } = loadIdentity(storage);
  if (!name) return askName();
  const frame = viewedFrame(storage);
  if (!frame) return askPassword({ frame: frameToAskFor(storage), done: next, later: next });
  $(".name", $("#batch")).textContent = name;
  showBatch();
  album.view(frame); // for the Frame Status line, and the Frame's name
}

/** @param {string} [focus] selector of the control that had left it */
function showBatch(focus) {
  if (!viewedFrame(storage)) return next();
  show("batch");
  dropThrough(); // a Frame may have been removed meanwhile
  render(); // the Caption Strips carry the name
  if (focus) $(focus).focus();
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
  if (!rememberName(storage, input.value)) return showProblem($("#who"), "Bitte gib deinen Namen ein.");
  next();
});

/**
 * One visit to the password screen.
 * @typedef {object} Question
 * @property {KnownFrame | null} frame whose password is asked for; null when adding one, or on a phone that knows none
 * @property {boolean} [adding]
 * @property {string} [problem]
 * @property {(frame: import("./identity.js").FrameName) => void} done
 * @property {() => void} later when it was left without a password
 */

/** The visit going on; an answer that belongs to another one is dropped. @type {Question | null} */
let asking = null;

const PASSWORD_CHANGED = "Das Passwort hat sich geändert. Gib das neue ein.";

/** @param {Question} question */
function askPassword(question) {
  asking = question;
  const { frame, adding = false } = question;
  const several = knowsSeveral();
  const usable = viewedFrame(storage) !== null;
  const screen = $("#password");

  $("h1", screen).textContent = adding ? "Weiterer Rahmen" : "Familienpasswort";
  let lead = "Das Passwort, das Luca mit der Familie geteilt hat.";
  if (adding) lead = "Jeder Rahmen hat ein eigenes Familienpasswort. Gib das für den Rahmen ein, der dazukommen soll.";
  else if (several && frame) {
    lead = `Für den Rahmen „${frame.name}“.${usable ? "" : " Das Passwort eines anderen Rahmens geht auch."}`;
  }
  $(".lead", screen).textContent = lead;

  // The phone's password manager files each Frame's password under its own name.
  const name = loadIdentity(storage).name ?? "";
  const about = adding ? "weiterer Rahmen" : several && frame ? frame.name : "";
  /** @type {HTMLInputElement} */ ($(".for-password-manager", screen)).value = about ? `${name} (${about})` : name;
  /** @type {HTMLInputElement} */ ($("#password-input")).value = "";

  const later = $("[data-action=later]", screen);
  later.textContent = adding ? "Abbrechen" : "Später";
  later.hidden = !adding && !usable;
  checking(false);
  showProblem(screen, question.problem ?? (frame ? PASSWORD_CHANGED : ""));
  show("password");
  $("h1", screen).focus({ preventScroll: true });
}

/** @param {boolean} busy */
function checking(busy) {
  const button = /** @type {HTMLButtonElement} */ ($("#password button[type=submit]"));
  button.disabled = busy;
  button.textContent = busy ? "Wird geprüft…" : "Weiter";
}

$("#password form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const mine = asking;
  if (!mine) return;
  const screen = $("#password");
  const input = /** @type {HTMLInputElement} */ ($("#password-input"));
  checking(true);
  showProblem(screen, "");
  const answer = await addPassword(storage, input.value, { stillWanted: () => asking === mine });
  if (answer.status === "cancelled") return;
  checking(false);
  if (answer.status === "wrong") {
    const wrong = mine.adding || knowsSeveral() ? "Dieses Passwort gehört zu keinem Rahmen." : "Das ist nicht das Familienpasswort.";
    return showProblem(screen, wrong);
  }
  if (answer.status === "too many tries") return showProblem(screen, "Zu viele Versuche. Warte eine Minute und versuch es dann noch mal.");
  if (answer.status !== "right") return showProblem(screen, "Keine Verbindung. Versuch es noch mal, wenn du online bist.");
  const { frame, known } = answer;
  if (mine.adding && known) {
    return showProblem(screen, `„${frame.name}“ ist schon auf diesem Handy. Für einen weiteren Rahmen brauchst du dessen Passwort.`);
  }
  if (mine.frame?.id && mine.frame.id !== frame.id) {
    const x = mine.frame.name;
    return askPassword({
      ...mine,
      problem: `Das Passwort gehört zu „${frame.name}“ und ist gespeichert. Für „${x}“ fehlt es noch. Brauchst du „${x}“ nicht mehr, entferne ihn in den Einstellungen.`,
    });
  }
  asking = null;
  mine.done(frame);
});

$("#password [data-action=later]").addEventListener("click", () => {
  const mine = asking;
  asking = null; // a check under way stores nothing any more
  mine?.later();
});

$("[data-action=not-me]").addEventListener("click", askName);

// ----------------------------------------------------------------- batch --

/** Whether new Photos were picked since the last send. */
let hideNext = false;

const picker = /** @type {HTMLInputElement} */ ($("#batch .pick input"));
picker.addEventListener("change", () => {
  const picked = [...(picker.files ?? [])];
  const room = MAX_BATCH - batch.length;
  for (const file of picked.slice(0, room)) addPhoto(file);
  showProblem($("#batch"), picked.length > room ? limitMessage(picked.length - room) : "");
  if (picked.length) hideNext = true; // it would cover the new cards
  picker.value = ""; // so the same Photos can be picked again
  render();
});

/** @param {File} file */
function addPhoto(file) {
  const card = cloneCard("#card");
  /** @type {Item} */
  const item = { file, key: newUploadKey(), state: "preparing", delivery: newDelivery(), card };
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

/**
 * A line each, and only written when they changed, so a screen reader reads
 * them once. @param {HTMLElement} element @param {{ text: string, bad: boolean }[]} lines
 */
function setLines(element, lines) {
  const now = JSON.stringify(lines);
  if (element.dataset.lines === now) return;
  element.dataset.lines = now;
  element.replaceChildren(
    ...lines.map(({ text, bad }) => {
      const line = document.createElement("span");
      line.className = bad ? "line problem" : "line";
      line.textContent = text;
      return line;
    }),
  );
}

/** Brings every card, the shared Caption, the rows and "Send all" up to date. */
function render() {
  if (batch.length === 0) chosen.clear();
  const frames = framesOnPhone();
  plan = sendPlan(batch, frames, chosen, sending?.plan ?? null);

  for (const item of batch) {
    item.card.dataset.state = item.state;
    const status = $(".status", item.card);
    // With several Frames the footer reads out the send, not thirty cards.
    if (sending && plan.several) status.setAttribute("aria-live", "off");
    else status.removeAttribute("aria-live");
    setLines(status, cardLines(item, frames, chosen, sending?.now ?? null));
    const caption = /** @type {HTMLInputElement} */ ($(".caption", item.card));
    if (item.caption === undefined) caption.value = sharedCaption;
    drawStrips(item);
    for (const preview of item.card.querySelectorAll(".preview")) {
      /** @type {HTMLButtonElement} */ (preview).disabled = !canEdit(item);
    }
    // Also while preparing, so one slow Photo can be taken out of the batch.
    /** @type {HTMLButtonElement} */ ($(".remove", item.card)).disabled = sending !== null;
    const retry = /** @type {HTMLButtonElement} */ ($(".retry", item.card));
    retry.hidden = item.state !== "offline";
    retry.disabled = sending !== null;
    caption.disabled = sending !== null || locked(item) || item.state === "unreadable" || item.state === "too-large";
  }

  $("[data-empty]").hidden = batch.length > 0;
  $(".shared-caption").hidden = batch.length < 2;
  // What is sent was fixed when Send all was tapped; the cards must keep showing it.
  sharedInput.disabled = sending !== null;
  if (batch.length === 0) sharedInput.value = sharedCaption = "";

  renderRows(frames);
  $(".partly").hidden = !plan.partly;

  const footer = $("#batch .send");
  const { lines, next } = done ? summaryOf(done, frames) : { lines: [sendingText(sending?.now ?? null, plan.several)], next: "" };
  const summary = lines.filter((text) => text !== "").map((text) => ({ text, bad: false }));
  setLines($(".summary", footer), summary);
  const whatNext = $(".what-next", footer);
  const nextText = hideNext ? "" : next;
  if (whatNext.textContent !== nextText) whatNext.textContent = nextText;
  $(".destination", footer).textContent = plan.to;
  footer.hidden = batch.length === 0 && summary.length === 0;
  const button = /** @type {HTMLButtonElement} */ ($("[data-action=send-all]"));
  button.hidden = batch.length === 0;
  button.disabled = plan.button.disabled;
  button.textContent = plan.button.text;
}

const rows = $(".frame-rows");
let rowsFor = "";

/** "An welche Rahmen?" @param {KnownFrame[]} frames */
function renderRows(frames) {
  rows.hidden = !plan.rows;
  if (!sending) {
    // Made anew only when the Frames changed, so the focus stays where it is.
    const now = JSON.stringify(frames.map(({ id, name }) => [id, name]));
    if (now !== rowsFor) {
      rowsFor = now;
      $(".rows", rows).replaceChildren(...frames.map(rowFor));
    }
  }
  for (const tick of /** @type {NodeListOf<HTMLInputElement>} */ (rows.querySelectorAll("input"))) {
    tick.checked = chosen.has(tick.value);
    tick.disabled = sending !== null;
  }
}

/** @param {KnownFrame} frame */
function rowFor({ id, name }) {
  const row = /** @type {HTMLElement} */ (cloneCard("#frame-tick"));
  $("span", row).textContent = name;
  const tick = /** @type {HTMLInputElement} */ ($("input", row));
  tick.value = id ?? "";
  tick.addEventListener("change", () => {
    if (tick.checked) chosen.add(tick.value);
    else chosen.delete(tick.value);
    render();
  });
  return row;
}

/** Once it reached a Frame, a Photo stays as it is, so the others get the same. @param {Item} item */
const canEdit = (item) => !sending && item.state === "ready" && !locked(item);

/** Photos that have nowhere left to go leave the batch. */
function dropThrough() {
  if (sending) return;
  const frames = framesOnPhone();
  for (const item of batch.filter((item) => isThrough(item, frames))) item.card.remove();
  batch = batch.filter((item) => !isThrough(item, frames));
}

$("[data-action=send-all]").addEventListener("click", async () => {
  const { name } = loadIdentity(storage);
  if (!name || !viewedFrame(storage)) return next();
  if (plan.button.choose) {
    rows.scrollIntoView({ block: "center" });
    $("input", rows).focus({ preventScroll: true });
    return;
  }
  const sent = plan; // exactly what the page said it would do
  sending = { plan: sent, now: null };
  done = null;
  hideNext = false;
  render();
  const awake = await keepScreenOn();

  const { refused } = await sendToFrames(sent, {
    from: name,
    caption: sharedCaption,
    onProgress(frame, item) {
      sending = { plan: sent, now: { frame, item } };
      render();
    },
  });

  awake?.release().catch(() => {});
  sending = null;
  done = sentPlan(sent);
  // A Frame without a name when Send all was tapped can have one now; its password tells which it is.
  const known = framesOnPhone();
  const refusedIds = refused.map(({ id, password }) => (password !== null && known.find((frame) => frame.password === password)?.id) || id);
  for (const { password } of refused) if (password !== null) forgetPassword(storage, password);
  if (!keepChoice(sent.items)) chosen.clear();
  dropThrough();
  render();
  settings.render(); // Frames can be removed again
  // Somewhere else on the page, it can wait: the cards and the summary say so.
  if (refused.length && !$("#batch").hidden) askAfterSending(refusedIds);
});

/** One after another. @param {KnownFrame["id"][]} refused */
function askAfterSending(refused) {
  if (!knowsSeveral()) {
    // Another tab may have the new password already.
    if (viewedFrame(storage)) return showBatch();
    const problem = "Das Familienpasswort hat sich geändert. Gib das neue ein, dann tippe noch mal auf „Alle senden“.";
    return askPassword({ frame: frameToAskFor(storage), problem, done: next, later: next });
  }
  // Only for a Frame still on this phone, and still without a password.
  const missing = refused.map(frameById).filter((frame) => frame?.password === null);
  const [frame, ...rest] = /** @type {KnownFrame[]} */ (missing);
  if (!frame) return showBatch("[data-action=send-all]");
  askPassword({
    frame,
    problem: `${PASSWORD_CHANGED} Dann tippe noch mal auf „Alle senden“.`,
    done: () => askAfterSending(rest.map(({ id }) => id)),
    later: () => showBatch("[data-action=send-all]"),
  });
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

/** @typedef {"album" | "settings"} OneFrameScreen shows one Frame at a time */

/** @param {OneFrameScreen} id @param {UsableFrame | null} [frame] @param {string} [message] about the Frames on this phone */
function openScreen(id, frame = viewedFrame(storage), message) {
  if (!frame) return next();
  if (frame.id) rememberViewed(storage, frame.id);
  show(id);
  if (id === "album") return album.open(frame);
  settings.open(frame, message);
  album.view(frame); // for the Frame Status line
}

/**
 * The Worker refused the password the screen was opened with: it changed, or
 * was never right.
 * @param {OneFrameScreen} id @param {UsableFrame} refused @param {boolean} [saving]
 */
function passwordRefused(id, refused, saving = false) {
  forgetPassword(storage, refused.password);
  const frame = refused.id === null ? frameToAskFor(storage) : (frameById(refused.id) ?? null);
  // Typed in again in another tab, or the Frame was removed there: go on with what is known now.
  const unsaved = saving ? "Einstellungen nicht gespeichert. Versuch es noch mal." : undefined;
  if (frame && frame.password !== null) return openScreen(id, /** @type {UsableFrame} */ (frame), unsaved);
  if (!frame && viewedFrame(storage)) return openScreen(id, undefined, unsaved);

  if (!knowsSeveral()) {
    const problem = saving
      ? "Einstellungen nicht gespeichert: Das Familienpasswort hat sich geändert. Gib das neue ein und öffne dann die Einstellungen noch mal."
      : "Das Familienpasswort hat sich geändert. Gib das neue ein.";
    return askPassword({ frame, problem, done: next, later: next });
  }
  askPassword({
    frame,
    problem: saving ? `Einstellungen nicht gespeichert: ${PASSWORD_CHANGED}` : PASSWORD_CHANGED,
    done: ({ id: named }) => openNamed(id, named),
    later: () => showBatch(id === "album" ? "[data-action=all-photos]" : "[data-action=settings]"),
  });
}

/** @param {OneFrameScreen} id @param {string} frameId */
function openNamed(id, frameId) {
  const frame = frameById(frameId);
  openScreen(id, frame?.password ? /** @type {UsableFrame} */ (frame) : undefined);
}

/**
 * Shows another Frame on the same screen, asking for its password if it is missing.
 * @param {OneFrameScreen} id @param {string} frameId @param {string} opener selector of the control used
 */
function pickFrame(id, frameId, opener) {
  const frame = frameById(frameId);
  if (!frame || frame.password !== null) return openNamed(id, frameId);
  askPassword({
    frame,
    done: ({ id: named }) => openNamed(id, named),
    later() {
      openScreen(id); // the Frame shown before
      $(opener).focus();
    },
  });
}

const album = setUpAlbum({
  frames: framesOnPhone,
  onWrongPassword: (frame) => passwordRefused("album", frame),
  onNamed(of, password) {
    const before = framesOnPhone().find((frame) => frame.password === password);
    nameFrame(storage, of, password);
    if (!before || (before.id === of.id && before.name === of.name)) return;
    if (before.id !== of.id) rememberViewed(storage, of.id);
    render(); // where a tap sends has changed, or what it is called
    settings.render();
  },
  onPick: (frameId) => pickFrame("album", frameId, "#album-frame"),
});

$("[data-action=all-photos]").addEventListener("click", () => openScreen("album"));

$("[data-action=back]", $("#album")).addEventListener("click", () => showBatch());

const settings = setUpSettings({
  frames: framesOnPhone,
  sending: () => sending !== null,
  onWrongPassword: (frame, saving) => passwordRefused("settings", frame, saving),
  onPick: (frameId, opener) => pickFrame("settings", frameId, opener),
  onAdd() {
    askPassword({
      frame: null,
      adding: true,
      done({ name }) {
        const choose = knowsSeveral() ? " Beim Senden wählst du ab jetzt aus, an welche Rahmen." : "";
        openScreen("settings", undefined, `„${name}“ ist jetzt auf diesem Handy.${choose}`);
      },
      later() {
        openScreen("settings");
        $("#add-frame").focus();
      },
    });
  },
  onRemove(frame, shown) {
    if (frame.id) removeFrame(storage, frame.id);
    const message = `„${frame.name}“ ist nicht mehr auf diesem Handy.`;
    const left = viewedFrame(storage);
    if (shown || !left) return openScreen("settings", left, message);
    settings.render(); // what was changed above, but not saved, stays
    settings.say(message);
    album.view(left);
  },
  onBack: () => showBatch("[data-action=settings]"),
});

$("[data-action=settings]").addEventListener("click", () => openScreen("settings"));

// Another tab added or removed a Frame, or changed a password.
window.addEventListener("storage", () => {
  render();
  album.render();
  settings.render();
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
  if (!canEdit(item) || !item.boxes) return;
  $(".editor-title", editor).textContent = orientation === "landscape" ? "Querformat" : "Hochformat";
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
  showBatch();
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
