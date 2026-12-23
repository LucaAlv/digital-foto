// Small helpers the screens share.

/** @template {Element} [E=HTMLElement] @param {string} selector @param {ParentNode} [root] @returns {E} */
export function $(selector, root = document) {
  const found = root.querySelector(selector);
  if (!found) throw new Error(`Missing ${selector}`);
  return /** @type {E} */ (found);
}

/** A copy of a template's one list item. @param {string} selector @returns {HTMLLIElement} */
export function cloneCard(selector) {
  const template = /** @type {HTMLTemplateElement} */ ($(selector));
  const content = /** @type {DocumentFragment} */ (template.content.cloneNode(true));
  return /** @type {HTMLLIElement} */ (content.firstElementChild);
}

/**
 * The drop-down that says which Frame a screen shows, there only when the phone
 * knows several.
 * @param {HTMLSelectElement} select @param {import("./identity.js").KnownFrame[]} frames @param {string | null} shown
 */
export function fillFrameChoice(select, frames, shown) {
  /** @type {HTMLElement} */ (select.closest(".frame-choice")).hidden = frames.length < 2;
  select.replaceChildren(
    ...frames.map(({ id, name, password }) => new Option(password === null ? `Passwort fehlt: ${name}` : (name ?? ""), id ?? "")),
  );
  select.value = shown ?? "";
}

/** A message over the list, so it goes away by itself. @param {HTMLElement} message @returns {(text: string) => void} */
export function fleeting(message) {
  /** @type {ReturnType<typeof setTimeout> | undefined} */
  let timer;
  return function say(text) {
    clearTimeout(timer);
    message.textContent = text;
    if (text) timer = setTimeout(() => say(""), 8000);
  };
}
