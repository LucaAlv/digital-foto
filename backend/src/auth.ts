// Compares a request's bearer token with a secret without leaking, through
// timing, how many leading characters were right.
export function hasBearer(req: Request, secret: string): boolean {
  const header = req.headers.get("authorization") ?? "";
  const given = new TextEncoder().encode(header.replace(/^Bearer /, ""));
  const wanted = new TextEncoder().encode(secret);
  if (given.byteLength !== wanted.byteLength) return false;
  return crypto.subtle.timingSafeEqual(given, wanted);
}
