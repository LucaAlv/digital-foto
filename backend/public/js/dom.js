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
