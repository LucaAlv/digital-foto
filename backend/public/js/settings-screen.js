// The Settings screen. The logic and the choice lists are in settings.js; this
// wires them to the page.

import { $ } from "./dom.js";
import {
  CHECK_CHOICES,
  choicesWith,
  FROM_CHOICES,
  loadSettings,
  saveSettings,
  SLIDESHOW_CHOICES,
  TO_CHOICES,
} from "./settings.js";

/** @typedef {import("./settings.js").Settings} Settings */

const SAVED = "Gespeichert. Der Rahmen nutzt das ab seinem nächsten Abruf oder sobald seine Ruhezeit vorbei ist.";
const PASSWORD_CHANGED =
  "Einstellungen nicht gespeichert: Das Familienpasswort hat sich geändert. Gib das neue ein und öffne dann die Einstellungen noch mal.";

/**
 * @param {{ password: () => string | null, onWrongPassword: (problem?: string) => void, onBack: () => void }} options
 * @returns {{ open: () => void }}
 */
export function setUpSettings({ password, onWrongPassword, onBack }) {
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
  }

  /**
   * @param {{ quietly?: boolean }} [options] quietly: the screen is showing
   *   already, so a failure is left alone and nothing the person changed is overwritten
   */
  async function load({ quietly = false } = {}) {
    const secret = password();
    if (!secret) return onWrongPassword(); // another tab can have forgotten it
    const mine = ++latest;
    if (!quietly) {
      state = "loading";
      render();
    }
    const answer = await loadSettings(secret);
    // Dropped when the screen was left, or a newer load or a save has started.
    if (mine !== latest || screen.hidden) return;
    if (answer.status === "wrong password") return onWrongPassword();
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
    if (state !== "idle") return;
    const secret = password();
    if (!secret) return onWrongPassword(PASSWORD_CHANGED);
    const settings = read();
    const mine = ++latest; // a load still on its way would undo this
    state = "saving";
    say("");
    render();
    const answer = await saveSettings(settings, secret);
    // "Send all" can ask for the password meanwhile; a late answer must not ask again.
    if (mine !== latest || screen.hidden) return;
    if (answer.status === "wrong password") return onWrongPassword(PASSWORD_CHANGED);
    state = "idle";
    if (answer.status === "ok") {
      stored = settings;
      say(SAVED);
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
  // A page on the home screen stays open for days, and someone else may have
  // saved since.
  document.addEventListener("visibilitychange", () => {
    if (!document.hidden && !screen.hidden && state === "idle" && !changed()) load({ quietly: true });
  });

  return {
    open() {
      say("");
      heading.focus({ preventScroll: true });
      load();
    },
  };
}
