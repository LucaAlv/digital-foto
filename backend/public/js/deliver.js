// One batch, several Frames: which Photo still has to go to which Frame, and
// what the page says about it. A Photo sent to two Frames is two Photos, one on
// each (ADR 0004). What is known about sending is kept once, in each Photo's
// delivery; everything shown is worked out from that and from the Frames the
// phone knows right now.

import { sendAll, sentSummary, sizeWarning, whatHappensNext } from "./send.js";

/**
 * @typedef {import("./identity.js").KnownFrame} KnownFrame
 * @typedef {KnownFrame["id"]} FrameId null for the one Frame of a phone that doesn't know its name yet
 *
 * @typedef {object} Delivery
 * @property {FrameId[] | null} targets where the Photo goes; null, and up to the
 *   rows, until it has arrived somewhere
 * @property {Set<FrameId>} arrived
 * @property {Map<FrameId, string>} failed why the last try failed
 *
 * One picked Photo, as far as sending is concerned.
 * @typedef {object} Item
 * @property {File} file
 * @property {string} key the same for every try and every Frame
 * @property {"preparing" | "ready" | "too-large" | "unreadable" | "offline"} state of preparing it
 *   "offline": the HEIC decoder it needs didn't load, so preparing can be tried again
 * @property {{ landscape: Uint8Array<ArrayBuffer>, portrait: Uint8Array<ArrayBuffer> }} [crops]
 * @property {string} [caption] its own Caption; left out, it has the batch's
 * @property {Delivery} delivery
 */

/** @returns {Delivery} */
export const newDelivery = () => ({ targets: null, arrived: new Set(), failed: new Map() });

/** Its Frames, Caption and Crops stand, so every Frame gets the same. @param {Pick<Item, "delivery">} item */
export const locked = (item) => item.delivery.arrived.size > 0;

/**
 * The Frames the rows stand for. The only Frame needs no choosing; but once
 * something is chosen, only that counts: when the chosen Frame is removed from
 * the phone, the batch must not go to the other side of the family instead.
 * @param {KnownFrame[]} frames @param {ReadonlySet<FrameId>} chosen
 */
export function targetsOf(frames, chosen) {
  if (chosen.size === 0 && frames.length === 1) return frames;
  return frames.filter(({ id }) => chosen.has(id));
}

/** Where a Photo still has to go. @param {Item} item @param {KnownFrame[]} frames @param {ReadonlySet<FrameId>} chosen */
function missing({ delivery: { targets, arrived } }, frames, chosen) {
  if (!targets) return targetsOf(frames, chosen);
  return frames.filter(({ id }) => targets.includes(id) && !arrived.has(id));
}

/**
 * Whether the Photo can leave the batch: it arrived, and there is no other Frame
 * on this phone it still has to reach.
 * @param {Item} item @param {KnownFrame[]} frames
 */
export const isThrough = (item, frames) => locked(item) && missing(item, frames, new Set()).length === 0;

/** The rows decide about it. @param {Item} item */
const isOpen = (item) => !locked(item) && (item.state === "ready" || item.state === "preparing");

/**
 * Whether the rows keep their ticks after a send: only for a Photo of that send
 * that arrived nowhere and can be tried again.
 * @param {Item[]} sentItems
 */
export const keepChoice = (sentItems) => sentItems.some((item) => item.state === "ready" && !locked(item));

/**
 * What a tap on the button does, and everything that announces it.
 * @template {Item} [T=Item]
 * @typedef {object} SendPlan
 * @property {T[]} items the Photos that go out
 * @property {{ frame: KnownFrame, items: T[] }[]} deliveries what goes where, one Frame after another
 * @property {boolean} several whether the page has to say which Frame it means
 * @property {boolean} rows whether the rows to choose Frames are shown
 * @property {string} to the line above the button
 * @property {boolean} partly whether a Photo has reached only some of its Frames
 * @property {{ text: string, disabled: boolean, choose: boolean }} button choose: it leads to the rows instead of sending
 */

/**
 * @template {Item} T
 * @param {T[]} items @param {KnownFrame[]} frames @param {ReadonlySet<FrameId>} chosen
 * @param {SendPlan<T> | null} sending the plan being carried out, if one is
 * @returns {SendPlan<T>}
 */
export function sendPlan(items, frames, chosen, sending) {
  if (sending) return { ...sending, partly: false, button: { text: "Wird gesendet…", disabled: true, choose: false } };

  const deliveries = frames
    .map((frame) => ({
      frame,
      items: items.filter((item) => item.state === "ready" && missing(item, frames, chosen).includes(frame)),
    }))
    .filter((delivery) => delivery.items.length > 0);
  const going = items.filter((item) => deliveries.some((delivery) => delivery.items.includes(item)));

  const several = frames.length > 1 || chosen.size > 0;
  const open = items.some(isOpen);
  const rows = several && open;
  const partly = items.some((item) => locked(item) && !isThrough(item, frames));
  const destinations = open ? targetsOf(frames, chosen) : deliveries.map(({ frame }) => frame);
  const to = several && destinations.length ? `${open && partly ? "Neue Fotos an" : "An"}: ${shortList(destinations)}` : "";

  const button =
    rows && destinations.length === 0
      ? { text: "Rahmen auswählen", disabled: false, choose: true }
      : items.some((item) => item.state === "preparing")
        ? { text: "Wird vorbereitet…", disabled: true, choose: false }
        : { text: `Alle senden (${going.length})`, disabled: going.length === 0, choose: false };
  return { items: going, deliveries, several, rows, to, partly, button };
}

// Two lines of the footer on a small phone; it must leave the cards in view.
const TWO_LINES = 70;

/** @param {KnownFrame[]} frames */
function shortList(frames) {
  const names = frames.map(({ name }) => name ?? "");
  let shown = names.length;
  while (shown > 1 && names.slice(0, shown).join(", ").length > TWO_LINES) shown--;
  const rest = names.length - shown;
  return names.slice(0, shown).join(", ") + (rest === 0 ? "" : rest === 1 ? " und 1 weiteren" : ` und ${rest} weitere`);
}

/**
 * Carries out a plan, one Frame after another. A Frame that refuses its password
 * ends only its own part, so the others always get their Photos; the page asks
 * for the password afterwards.
 * @template {Item} T
 * @param {SendPlan<T>} plan
 * @param {{ from: string, caption: string, fetch?: import("./send.js").Fetch, onProgress?: (frame: KnownFrame, item: T | null) => void }} options
 *   onProgress: which Photo is on its way to which Frame; null when that Frame's part is over
 * @returns {Promise<{ refused: KnownFrame[] }>} the Frames whose password is wrong or missing
 */
export async function sendToFrames(plan, { from, caption, fetch: send = fetch, onProgress = () => {} }) {
  /** @type {KnownFrame[]} */
  const refused = [];
  for (const { frame, items } of plan.deliveries) {
    if (frame.password === null) {
      refused.push(frame);
      continue;
    }
    const photos = items.map((item) => ({
      key: item.key,
      .../** @type {NonNullable<Item["crops"]>} */ (item.crops),
      original: item.file,
      ...(item.caption === undefined ? {} : { caption: item.caption }),
    }));
    const { wrongPassword } = await sendAll(photos, {
      from,
      password: frame.password,
      caption,
      fetch: send,
      onProgress(index, status) {
        const item = items[index];
        const { delivery } = item;
        if (status.status === "sending") {
          delivery.failed.delete(frame.id);
          delivery.failed.delete(null); // from before the only Frame had a name
          return onProgress(frame, item);
        }
        if (status.status === "failed") delivery.failed.set(frame.id, status.reason);
        if (status.status === "sent") {
          delivery.targets ??= plan.deliveries.filter((other) => other.items.includes(item)).map((other) => other.frame.id);
          delivery.arrived.add(frame.id);
          item.caption ??= caption;
        }
      },
    });
    onProgress(frame, null);
    if (wrongPassword) refused.push(frame);
  }
  return { refused };
}

/** Which Photo is on its way to which Frame; null once that Frame's part is over. @typedef {{ frame: KnownFrame, item: Item | null }} Now */

/** @type {Record<Exclude<Item["state"], "ready">, (item: Item) => string>} */
const NOT_READY = {
  preparing: () => "Wird vorbereitet…",
  "too-large": (item) => sizeWarning(item.file) ?? "",
  unreadable: () => "Dieses Foto lässt sich nicht lesen. Entferne es und versuch ein anderes.",
  offline: () => "Keine Verbindung. Für dieses Foto muss erst etwas geladen werden, bevor es gezeigt werden kann.",
};

/**
 * What a Photo's card says, a line for each Frame when there are several.
 * @param {Item} item @param {KnownFrame[]} frames @param {ReadonlySet<FrameId>} chosen @param {Now | null} now
 * @returns {{ text: string, bad: boolean }[]}
 */
export function cardLines(item, frames, chosen, now) {
  if (item.state !== "ready") return [{ text: NOT_READY[item.state](item), bad: item.state !== "preparing" }];
  const { targets, arrived, failed } = item.delivery;
  const sendingTo = now?.item === item ? now.frame.id : undefined;

  // One Frame, and never another one: it needs no name.
  if (frames.length < 2 && (!locked(item) || isThrough(item, frames))) {
    if (sendingTo !== undefined) return [{ text: "Wird gesendet…", bad: false }];
    if (locked(item)) return [{ text: "Gesendet", bad: false }];
    // Failed before the phone knew the Frame's name.
    const reason = failed.get(frames[0]?.id) ?? failed.get(null);
    return reason === undefined ? [] : [{ text: `Nicht gesendet: ${reason}`, bad: true }];
  }

  const lines = [];
  const before = targets ? undefined : failed.get(null); // when this phone had one Frame, without a name yet
  if (before !== undefined && sendingTo === undefined) lines.push({ text: `Nicht gesendet: ${before}`, bad: true });
  // Until it arrives somewhere: the chosen Frames, and those where it failed.
  const goesTo = targets ?? [...targetsOf(frames, chosen).map(({ id }) => id), ...failed.keys()];
  for (const { id, name, password } of frames.filter(({ id }) => goesTo.includes(id))) {
    const reason = failed.get(id);
    if (arrived.has(id)) lines.push({ text: `Gesendet an „${name}“`, bad: false });
    else if (id === sendingTo) lines.push({ text: `Wird an „${name}“ gesendet…`, bad: false });
    else if (password === null) lines.push({ text: `Noch nicht an „${name}“: Passwort fehlt`, bad: true });
    else if (reason !== undefined) lines.push({ text: `Nicht gesendet an „${name}“: ${reason}`, bad: true });
  }
  return lines;
}

/** For the footer, which reads out where the send has got to. @param {Now | null} now @param {boolean} several */
export const sendingText = (now, several) => (now && several ? `Wird an „${now.frame.name}“ gesendet…` : "");

/**
 * What the summary needs of a plan that was carried out.
 * @typedef {object} SentPlan
 * @property {Pick<Item, "delivery">[]} items
 * @property {{ frame: KnownFrame, items: Pick<Item, "delivery">[] }[]} deliveries
 * @property {boolean} several
 */

/**
 * Lets go of the Photos: it is kept until the next send, and their cards hold a
 * lot of canvas memory (MAX_BATCH in send.js).
 * @param {SendPlan} plan @returns {SentPlan}
 */
export function sentPlan({ items, deliveries, several }) {
  /** @param {Item} item */
  const only = ({ delivery }) => ({ delivery });
  return { items: items.map(only), deliveries: deliveries.map(({ frame, items }) => ({ frame, items: items.map(only) })), several };
}

/**
 * What the footer says after a send. Worked out from what the phone knows now,
 * so a password typed in since, or a Frame removed since, is taken into account.
 * @param {SentPlan} plan the one that was carried out @param {KnownFrame[]} frames
 * @returns {{ lines: string[], next: string }}
 */
export function summaryOf({ items, deliveries, several }, frames) {
  if (!several) {
    // About this Frame only: a Photo may have reached, or failed on, one removed since.
    const { id } = deliveries[0].frame;
    const sent = items.filter(({ delivery }) => delivery.arrived.has(id)).length;
    const failed = items.filter(({ delivery: { arrived, failed } }) => !arrived.has(id) && (failed.has(id) || failed.has(null))).length;
    return {
      lines: [sentSummary(sent, failed)],
      next: whatHappensNext(sent),
    };
  }

  const results = deliveries.flatMap(({ frame, items }) => {
    const known = frames.find(({ id }) => id === frame.id);
    if (!known) return [];
    const sent = items.filter((item) => item.delivery.arrived.has(frame.id)).length;
    return [{ name: known.name, noPassword: known.password === null, all: items.length, sent, not: items.length - sent }];
  });
  const complete = results.every(({ not }) => not === 0);
  const arrived = items.filter(locked).length;
  const next = complete ? whatHappensNext(arrived, results.length > 1) : "„Alle senden“ versucht nur, was noch fehlt.";

  if (complete && results.length === deliveries.length && results.every(({ all }) => all === items.length)) {
    const names = results.map(({ name }) => `„${name}“`);
    const list = names.length > 1 ? `${names.slice(0, -1).join(", ")} und ${names.at(-1)}` : names[0];
    return { lines: [`${items.length} ${items.length === 1 ? "Foto" : "Fotos"} gesendet an ${list}.`], next };
  }
  const lines = results.map(({ name, noPassword, sent, not }) => {
    if (sent === 0) return `${name}: ${noPassword ? "Passwort fehlt" : `${not} nicht gesendet`}`;
    return `${name}: ${sent} gesendet${not ? `, ${not} nicht` : ""}`;
  });
  return { lines, next };
}
