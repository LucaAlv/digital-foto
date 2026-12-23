// The Frames this Worker serves, from the secret FRAMES (backend/README.md).
// The token of a request picks its Frame: each Frame's key and family password
// belong to it alone, and its Photos, trash, Settings and Frame Status are
// stored under frames/<id>/ (ADR 0004).

import { hasBearer, hasPassword } from "./auth";

export interface Frame {
  id: string; // never changes: it names the Frame's storage
  name: string; // for the Upload Page, such as "Oma & Opa Nord"
  key: string; // the Frame's secret key, as in its settings.ini
  password: string; // the family password, as typed
  alertTo?: unknown; // who gets the silence alert; checked in silence.ts, so a mistake there stops only that
}

// Part of a storage key, so no "/" and never empty.
const ID = /^[a-z0-9][a-z0-9-]{0,31}$/;
const MAX_NAME = 40;
// The firmware sends its key as it is (src/network.cpp), so printable ASCII.
const KEY = /^[\x21-\x7e]+$/;

const isText = (value: unknown): value is string => typeof value === "string";

// The password as a request carries it, or null if it can't be sent: a lone
// surrogate makes encodeURIComponent throw.
function sent(password: string): string | null {
  try {
    return encodeURIComponent(password);
  } catch {
    return null;
  }
}

// The list, checked, with only the known fields copied. Returns what is wrong
// as text, naming entries by position or id and never a secret.
export function readFrames(text: string | undefined): Frame[] | string {
  if (text === undefined || text === "") return "FRAMES is not set";
  let list: unknown;
  try {
    list = JSON.parse(text);
  } catch {
    return "FRAMES is not JSON";
  }
  if (!Array.isArray(list) || list.length === 0) return "FRAMES must be a list of at least one Frame";

  const frames: Frame[] = [];
  const ids = new Set<string>();
  // Every key and password as it is sent, and whose it is.
  const tokens = new Map<string, string>();
  for (const [index, entry] of list.entries()) {
    const position = `Frame ${index + 1}`;
    if (typeof entry !== "object" || entry === null || Array.isArray(entry)) return `${position} is not an object`;
    const { id, name, key, password, alertTo } = entry as Record<string, unknown>;
    if (!isText(id) || !ID.test(id)) {
      return `${position}: id must be 1 to 32 lowercase letters, digits or -, starting with a letter or digit`;
    }
    if (ids.has(id)) return `${position}: the id ${id} is taken by an earlier Frame`;
    ids.add(id);
    if (!isText(name) || !name.trim() || name.length > MAX_NAME) {
      return `${id}: name must be text of 1 to ${MAX_NAME} characters`;
    }
    if (!isText(key) || !KEY.test(key)) return `${id}: key must be printable ASCII without spaces`;
    if (!isText(password) || !password) return `${id}: password must be text`;
    const sentPassword = sent(password);
    if (sentPassword === null) return `${id}: password holds a character that can't be sent`;
    for (const [token, whose] of [[key, `${id}'s key`], [sentPassword, `${id}'s password`]] as const) {
      const taken = tokens.get(token);
      if (taken) return `${whose} is the same as ${taken}, as sent`;
      tokens.set(token, whose);
    }
    frames.push({ id, name, key, password, ...(alertTo !== undefined && { alertTo }) });
  }
  return frames;
}

// The Frame whose key the request carries, or null. Every key is compared, so
// the time taken doesn't tell which one came close.
export function frameWithKey(req: Request, frames: Frame[]): Frame | null {
  let found: Frame | null = null;
  for (const frame of frames) if (hasBearer(req, frame.key)) found = frame;
  return found;
}

// The Frame whose family password the request carries, or null.
export function frameWithPassword(req: Request, frames: Frame[]): Frame | null {
  let found: Frame | null = null;
  for (const frame of frames) if (hasPassword(req, frame.password)) found = frame;
  return found;
}

// The bucket as one Frame sees it: every key under frames/<id>/, and keys in
// what comes back without that prefix, so photos.ts, settings.ts and
// frame-status.ts work as they would on a bucket of their own. It has only the
// methods they use, so nothing can reach past the prefix.
export function frameBucket(bucket: R2Bucket, id: string): R2Bucket {
  if (!ID.test(id)) throw new Error(`Not a Frame id: ${id}`);
  const prefix = `frames/${id}/`;

  // The object as R2 returned it, with its key as the Frame knows it. A copy
  // would lose what workerd keeps on the prototype (uploaded, text(), body…).
  function seen<T extends R2Object | null>(obj: T): T {
    if (obj === null) return obj;
    return new Proxy(obj, {
      get(target, name) {
        if (name === "key") return target.key.slice(prefix.length);
        const value = Reflect.get(target, name, target);
        return typeof value === "function" ? value.bind(target) : value;
      },
    });
  }

  const frameBucket = {
    async head(key: string) {
      return seen(await bucket.head(prefix + key));
    },
    async get(key: string, options?: R2GetOptions) {
      return seen(await bucket.get(prefix + key, options as R2GetOptions & { onlyIf: R2Conditional }));
    },
    async put(key: string, value: Parameters<R2Bucket["put"]>[1], options?: R2PutOptions) {
      return seen(await bucket.put(prefix + key, value, options as R2PutOptions & { onlyIf: R2Conditional }));
    },
    async delete(keys: string | string[]) {
      await bucket.delete(Array.isArray(keys) ? keys.map((key) => prefix + key) : prefix + keys);
    },
    async list(options: R2ListOptions = {}): Promise<R2Objects> {
      // Unused so far; refused, so a later use can't list past the prefix.
      if (options.startAfter !== undefined || options.delimiter !== undefined) {
        throw new Error("A Frame's bucket lists without startAfter or delimiter");
      }
      const page = await bucket.list({ ...options, prefix: prefix + (options.prefix ?? "") });
      const objects = page.objects.map(seen);
      return page.truncated
        ? { objects, truncated: true, cursor: page.cursor, delimitedPrefixes: [] }
        : { objects, truncated: false, delimitedPrefixes: [] };
    },
  };
  return frameBucket as unknown as R2Bucket;
}
