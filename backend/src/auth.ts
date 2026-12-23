// Compares a request's bearer token with a secret without leaking, through
// timing, how many leading characters were right.
// A secret that isn't configured lets nobody in: unset and empty would
// otherwise both match a request with no token.
export function hasBearer(req: Request, secret: string | undefined): boolean {
  if (!secret) return false;
  const header = req.headers.get("authorization") ?? "";
  if (!header.startsWith("Bearer ")) return false;
  const given = new TextEncoder().encode(header.slice("Bearer ".length));
  const wanted = new TextEncoder().encode(secret);
  if (given.byteLength !== wanted.byteLength) return false;
  return crypto.subtle.timingSafeEqual(given, wanted);
}

// The family password is typed by people and may hold any character, so it
// arrives percent-encoded: headers only carry Latin-1.
export function hasPassword(req: Request, password: string | undefined): boolean {
  return hasBearer(req, password && encodeURIComponent(password));
}
