// What the phone remembers, so the Upload Page asks only once: the Family
// Member's name, and the Frames they send to, each with its family password. A
// home-screen web app keeps its own storage, apart from the browser's.
//
// A password belongs to exactly one Frame (ADR 0004), so the password a request
// was sent with also says which Frame its answer is about. Every change reads
// the storage afresh and changes one Frame, so two open tabs, or an answer that
// comes late, don't undo each other.

import { checkPassword } from "./send.js";

/**
 * @typedef {Pick<Storage, "getItem" | "setItem" | "removeItem">} PhoneStorage
 * @typedef {{ id: string, name: string }} FrameName as the Worker names it
 *
 * A Frame this phone knows. Without a password: the Worker refused it. Without
 * id and name: a phone that has only the single password from before there were
 * several Frames, until the next answer names its Frame.
 * @typedef {{ id: string | null, name: string | null, password: string | null }} KnownFrame
 * @typedef {FrameName & { password: string | null }} NamedFrame
 */

const NAME = "name";
const FRAMES = "frames";
const VIEWED = "viewed";
const OLD_PASSWORD = "password";

/** @param {PhoneStorage} storage @returns {NamedFrame[]} */
function readFrames(storage) {
  try {
    const frames = JSON.parse(storage.getItem(FRAMES) ?? "[]");
    return frames.filter(
      (/** @type {any} */ frame) =>
        typeof frame?.id === "string" &&
        typeof frame.name === "string" &&
        (frame.password === null || typeof frame.password === "string"),
    );
  } catch {
    return []; // damaged: ask for the password again
  }
}

/** @param {PhoneStorage} storage @param {NamedFrame[]} frames */
function writeFrames(storage, frames) {
  storage.setItem(FRAMES, JSON.stringify(frames));
}

/** The single password from before, while no Frame is known by name. @param {PhoneStorage} storage */
const oldPassword = (storage) => (readFrames(storage).length ? null : storage.getItem(OLD_PASSWORD));

/**
 * @param {PhoneStorage} storage
 * @returns {{ name: string | null, frames: KnownFrame[] }}
 */
export function loadIdentity(storage) {
  const old = oldPassword(storage);
  return {
    name: storage.getItem(NAME),
    frames: old === null ? readFrames(storage) : [{ id: null, name: null, password: old }],
  };
}

/**
 * @param {PhoneStorage} storage @param {string} name
 * @returns {boolean} false, and nothing remembered, for a blank name
 */
export function rememberName(storage, name) {
  const trimmed = name.trim();
  if (!trimmed) return false;
  storage.setItem(NAME, trimmed);
  return true;
}

/**
 * A password that was typed in, for the Frame the Worker says it belongs to.
 * @param {PhoneStorage} storage @param {FrameName} frame @param {string} password
 */
export function rememberFrame(storage, { id, name }, password) {
  // It opens only this Frame, so no other one can still have it.
  const frames = readFrames(storage).map((frame) => (frame.password === password ? { ...frame, password: null } : frame));
  const known = frames.findIndex((frame) => frame.id === id);
  if (known === -1) frames.push({ id, name, password });
  else frames[known] = { id, name, password };
  writeFrames(storage, frames);
  if (storage.getItem(OLD_PASSWORD) === password) storage.removeItem(OLD_PASSWORD);
}

/**
 * What any later answer says about the Frame its password belongs to: its name,
 * which the phone may not know yet, or another Frame, if the password was moved.
 * Does nothing once the phone no longer has this password.
 * @param {PhoneStorage} storage @param {FrameName} frame @param {string} password the one the request was sent with
 */
export function nameFrame(storage, frame, password) {
  if (loadIdentity(storage).frames.some((known) => known.password === password)) rememberFrame(storage, frame, password);
}

/**
 * After a 401. A Frame with a name stays, so the page can ask for its new password.
 * @param {PhoneStorage} storage @param {string} password the one that was refused
 */
export function forgetPassword(storage, password) {
  if (storage.getItem(OLD_PASSWORD) === password) storage.removeItem(OLD_PASSWORD);
  const frames = readFrames(storage);
  if (!frames.some((frame) => frame.password === password)) return;
  writeFrames(storage, frames.map((frame) => (frame.password === password ? { ...frame, password: null } : frame)));
}

/** From this phone only. @param {PhoneStorage} storage @param {string} id */
export function removeFrame(storage, id) {
  writeFrames(storage, readFrames(storage).filter((frame) => frame.id !== id));
}

/** @typedef {KnownFrame & { password: string }} UsableFrame */

/**
 * The Frame that All Photos and Settings show.
 * @param {PhoneStorage} storage
 * @returns {UsableFrame | null} null when no Frame has a password
 */
export function viewedFrame(storage) {
  const usable = /** @type {UsableFrame[]} */ (loadIdentity(storage).frames.filter(({ password }) => password !== null));
  return usable.find(({ id }) => id === storage.getItem(VIEWED)) ?? usable[0] ?? null;
}

/** Whose password to ask for when no Frame has one. @param {PhoneStorage} storage */
export function frameToAskFor(storage) {
  const { frames } = loadIdentity(storage);
  return frames.find(({ id }) => id === storage.getItem(VIEWED)) ?? frames[0] ?? null;
}

/** @param {PhoneStorage} storage @param {string} id */
export function rememberViewed(storage, id) {
  storage.setItem(VIEWED, id);
}

/**
 * Checks a password that was typed in and remembers its Frame.
 * @param {PhoneStorage} storage @param {string} password
 * @param {{ send?: import("./send.js").Fetch, stillWanted: () => boolean }} options
 *   stillWanted: false once the person has left the password screen; then nothing is stored
 * @returns {Promise<{ status: "right", frame: FrameName, known: boolean }
 *   | { status: "wrong" | "too many tries" | "no connection" | "cancelled" }>}
 *   known: the phone had a password for this Frame already
 */
export async function addPassword(storage, password, { send = fetch, stillWanted }) {
  // Its Frame must have a name before there are two, or it would be lost.
  const old = oldPassword(storage);
  if (old !== null && old !== password) {
    const first = await checkPassword(old, send);
    if (!stillWanted()) return { status: "cancelled" };
    if (first.status === "right") nameFrame(storage, first.frame, old);
    else if (first.status === "wrong") forgetPassword(storage, old);
    else return first;
  }
  const answer = await checkPassword(password, send);
  if (!stillWanted()) return { status: "cancelled" };
  if (answer.status !== "right") return answer;
  const known = loadIdentity(storage).frames.some(
    (frame) => frame.password !== null && (frame.id === answer.frame.id || frame.password === password),
  );
  rememberFrame(storage, answer.frame, password);
  return { ...answer, known };
}
