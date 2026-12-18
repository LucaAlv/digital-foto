import { reset } from "cloudflare:test";
import { afterEach } from "vitest";

// Every test starts with an empty bucket.
afterEach(async () => {
  await reset();
});
