// Secrets are not in wrangler.jsonc, so `wrangler types` can't see them.
// The generated file declares Env twice (global and Cloudflare.Env); extend both.
interface Secrets {
  FRAMES: string; // JSON, read by readFrames in frames.ts
}
interface Env extends Secrets {}
declare namespace Cloudflare {
  interface Env extends Secrets {}
}
