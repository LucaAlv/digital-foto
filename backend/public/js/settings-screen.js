// The Settings screen. The logic and the choice lists are in settings.js; this
// wires them to the page. They are one Frame's; below them are the Frames this
// phone knows.

import { $, cloneCard, fillFrameChoice, fleeting } from "./dom.js";
import { oneFrame } from "./one-frame.js";
import {
  CHECK_CHOICES,
  choicesWith,
  FROM_CHOICES,
  loadSettings,
  saveSettings,
  SLIDESHOW_CHOICES,
  TO_CHOICES,
} from "./settings.js";

/**
 * @typedef {import("./settings.js").Settings} Settings
 * @typedef {import("./identity.js").KnownFrame} KnownFrame
 * @typedef {import("./identity.js").UsableFrame} UsableFrame
 */

/** @param {string | null} [name] the Frame's, when the phone knows several */
const savedText = (name) =>
  `Gespeichert${name ? ` für „${name}“` : ""}. Der Rahmen nutzt das ab seinem nächsten Abruf oder sobald seine Ruhezeit vorbei ist.`;
const LEAVE_UNSAVED = "Ohne Speichern weiter? Deine Änderungen gehen verloren.";

/**
 * @param {object} options
 * @param {() => KnownFrame[]} options.frames what the phone knows right now
 * @param {() => boolean} options.sending whether a batch is being sent
 * @param {(frame: UsableFrame, saving: boolean) => void} options.onWrongPassword
 * @param {(id: string, opener: string) => void} options.onPick show this Frame, or ask for its password; opener: selector of the control used
 * @param {() => void} options.onAdd
 * @param {(frame: KnownFrame, shown: boolean) => void} options.onRemove shown: it is the one whose Settings are showing
 * @param {() => void} options.onBack
 * @returns {{ open: (frame: UsableFrame, message?: string) => void, render: () => void, say: (text: string) => void }}
 *   say: a message about the Frames on this phone
 */
export function setUpSettings({ frames, sending, onWrongPassword, onPick, onAdd, onRemove, onBack }) {
  const screen = $("#settings");
  const heading = $("h1", screen);
  const note = $(".settings-note", screen);
  const reload = $("[data-action=reload]", screen);
  const back = /** @type {HTMLButtonElement} */ ($("[data-action=back]", screen));
  const form = /** @type {HTMLFormElement} */ ($("form", screen));
  const result = $(".settings-result", form);
  const save = /** @type {HTMLButtonElement} */ ($("button[type=submit]", form));
  const slideshow = /** @type {HTMLSelectElement} */ ($("#settings-slideshow"));
  const check = /** @type {HTMLSelectElement} */ ($("#settings-check"));
  const from = /** @type {HTMLSelectElement} */ ($("#settings-from"));
  const to = /** @type {HTMLSelectElement} */ ($("#settings-to"));
  const choice = /** @type {HTMLSelectElement} */ ($("#settings-frame"));
  const list = $(".frame-list", screen);
  const add = /** @type {HTMLButtonElement} */ ($("#add-frame"));
  const message = $(".frames-message", screen);
  const sayBelow = fleeting(message);

  /** Whose Settings these are; loading and saving both go through it. @type {{ frame: UsableFrame, requests: ReturnType<typeof oneFrame> } | null} */
  let current = null;
  const shown = () => frames().find(({ password }) => password === current?.frame.password) ?? current?.frame;

  /** Loading and load failed hide the form, so the defaults are never shown for what is stored. @type {"loading" | "load-failed" | "idle" | "saving"} */
  let state = "loading";
  let problem = "";
  /** What the Worker holds; null when a failed save leaves that open. @type {Settings | null} */
  let stored = null;
  // Counts loads and saves, so an answer that was overtaken by a newer one is dropped.
  let latest = 0;

  /** @returns {Settings} */
  const read = () => ({
    slideshowEveryMinutes: Number(slideshow.value),
    checkEveryMinutes: Number(check.value),
    quietHours: { from: from.value, to: to.value },
  });

  /** @param {Settings} a @param {Settings | null} b */
  const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
  const changed = () => state === "idle" && !same(read(), stored);

  /** @param {HTMLSelectElement} select @param {import("./settings.js").Choice[]} choices @param {number | string} current */
  function fillSelect(select, choices, current) {
    select.replaceChildren(...choicesWith(choices, current).map(({ value, label }) => new Option(label, String(value))));
    select.value = String(current);
  }

  /** @param {Settings} settings */
  function fill(settings) {
    fillSelect(slideshow, SLIDESHOW_CHOICES, settings.slideshowEveryMinutes);
    fillSelect(check, CHECK_CHOICES, settings.checkEveryMinutes);
    fillSelect(from, FROM_CHOICES, settings.quietHours.from);
    fillSelect(to, TO_CHOICES, settings.quietHours.to);
  }

  /** The line above Save. @param {string} text @param {boolean} [bad] */
  function say(text, bad = false) {
    result.textContent = text;
    result.classList.toggle("problem", bad);
  }

  function render() {
    form.hidden = state !== "idle" && state !== "saving";
    note.textContent = state === "loading" ? "Wird geladen…" : state === "load-failed" ? problem : "";
    note.classList.toggle("problem", state === "load-failed");
    reload.hidden = state !== "load-failed";
    for (const control of /** @type {HTMLCollectionOf<HTMLButtonElement | HTMLSelectElement>} */ (form.elements)) {
      control.disabled = state === "saving";
    }
    save.textContent = state === "saving" ? "Wird gespeichert…" : "Speichern";
    back.disabled = state === "saving";

    const known = frames();
    fillFrameChoice(choice, known, shown()?.id ?? null);
    choice.disabled = add.disabled = state === "saving";
    renderList(known);
  }

  let listed = "";
  /** @param {KnownFrame[]} known */
  function renderList(known) {
    $(".known-frames", screen).hidden = known.length < 2;
    // Made anew only when it changed, so the focus stays where it is.
    const now = JSON.stringify(known);
    if (now !== listed) {
      listed = now;
      list.replaceChildren(...known.map(rowFor));
    }
    for (const button of /** @type {NodeListOf<HTMLButtonElement>} */ (list.querySelectorAll("button"))) {
      button.disabled = state === "saving" || (button.matches(".remove") && sending());
    }
  }

  /** @param {KnownFrame} frame */
  function rowFor(frame) {
    const row = cloneCard("#frame-row");
    $(".frame-name", row).textContent = frame.name;
    $(".problem", row).hidden = frame.password !== null;
    const enter = $(".enter", row);
    enter.hidden = frame.password !== null;
    enter.id = `enter-${frame.id}`;
    enter.setAttribute("aria-label", `Passwort eingeben für „${frame.name}“`);
    enter.addEventListener("click", () => {
      if (mayLeave()) onPick(frame.id ?? "", `#${enter.id}`);
    });
    const remove = $(".remove", row);
    remove.setAttribute("aria-label", `„${frame.name}“ von diesem Handy entfernen`);
    remove.addEventListener("click", () => {
      const isShown = frame.id === shown()?.id;
      const question = `„${frame.name}“ von diesem Handy entfernen? Seine Fotos bleiben auf dem Rahmen. Zum Hinzufügen brauchst du wieder das Passwort.`;
      if (confirm(isShown && changed() ? `${question} Nicht gespeicherte Änderungen gehen verloren.` : question)) onRemove(frame, isShown);
    });
    return row;
  }

  const mayLeave = () => !changed() || confirm(LEAVE_UNSAVED);

  /**
   * @param {{ quietly?: boolean }} [options] quietly: the screen is showing
   *   already, so a failure is left alone and nothing the person changed is overwritten
   */
  async function load({ quietly = false } = {}) {
    if (!current) return;
    const { frame, requests } = current;
    const mine = ++latest;
    if (!quietly) {
      state = "loading";
      render();
    }
    const answer = await requests.ask(loadSettings);
    // Dropped when the screen was left, or a newer load or a save has started.
    if (mine !== latest || screen.hidden) return;
    if (answer.status === "wrong password") return onWrongPassword(frame, false);
    if (answer.status === "failed") {
      if (quietly) return;
      problem = `Einstellungen können nicht geladen werden: ${answer.reason}`;
      state = "load-failed";
      return render();
    }
    // Started choosing while the answer was on its way, or nothing is new.
    if (quietly && (changed() || same(answer.settings, stored))) return;
    say(""); // a "Saved" was about other values
    stored = answer.settings;
    fill(stored);
    state = "idle";
    render();
  }

  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    if (state !== "idle" || !current) return;
    const { frame, requests } = current;
    const settings = read();
    const mine = ++latest; // a load still on its way would undo this
    state = "saving";
    say("");
    render();
    const answer = await requests.ask((password) => saveSettings(settings, password));
    // "Send all" can ask for the password meanwhile; a late answer must not ask again.
    if (mine !== latest || screen.hidden) return;
    if (answer.status === "wrong password") return onWrongPassword(frame, true);
    state = "idle";
    if (answer.status === "ok") {
      stored = settings;
      say(savedText(frames().length > 1 ? shown()?.name : null));
    } else {
      stored = null; // only the reply may have been lost
      say(`Nicht gespeichert: ${answer.reason}`, true);
    }
    render();
    result.focus({ preventScroll: true }); // the button that had the focus was disabled
  });

  // The result belongs to the choices it was about.
  form.addEventListener("change", () => say(""));

  reload.addEventListener("click", () => {
    heading.focus({ preventScroll: true }); // the button goes away
    load();
  });
  back.addEventListener("click", () => {
    if (changed() && !confirm("Ohne Speichern zurück? Deine Änderungen gehen verloren.")) return;
    onBack();
  });
  choice.addEventListener("change", () => {
    if (mayLeave()) onPick(choice.value, "#settings-frame");
    else choice.value = shown()?.id ?? "";
  });
  add.addEventListener("click", () => {
    if (mayLeave()) onAdd();
  });
  // A page on the home screen stays open for days, and someone else may have
  // saved since.
  document.addEventListener("visibilitychange", () => {
    if (!document.hidden && !screen.hidden && state === "idle" && !changed()) load({ quietly: true });
  });

  /** @param {string} text */
  function sayAboutFrames(text) {
    sayBelow(text);
    message.focus({ preventScroll: true });
  }

  return {
    render,
    say: sayAboutFrames,
    // Always afresh, also for the same Frame: nothing asked for before can
    // still arrive, so nothing may wait for it.
    open(frame, text) {
      current?.requests.close();
      current = { frame, requests: oneFrame(frame.password) };
      say("");
      sayBelow("");
      if (text) sayAboutFrames(text);
      else heading.focus({ preventScroll: true });
      load();
    },
  };
}
