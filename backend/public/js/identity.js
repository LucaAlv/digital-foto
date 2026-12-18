// Who is sending, remembered on the phone so the Upload Page asks only once:
// the Family Member's name and the family password. A home-screen web app
// keeps its own storage, apart from the browser's.

/** @typedef {Pick<Storage, "getItem" | "setItem" | "removeItem">} PhoneStorage */

const NAME = "name";
const PASSWORD = "password";

/**
 * @param {PhoneStorage} storage
 * @returns {{ name: string | null, password: string | null }}
 */
export function loadIdentity(storage) {
  return { name: storage.getItem(NAME), password: storage.getItem(PASSWORD) };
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

/** @param {PhoneStorage} storage @param {string} password */
export function rememberPassword(storage, password) {
  storage.setItem(PASSWORD, password);
}

// After a 401: the password was changed or mistyped, so ask for it again.
/** @param {PhoneStorage} storage */
export function forgetPassword(storage) {
  storage.removeItem(PASSWORD);
}
