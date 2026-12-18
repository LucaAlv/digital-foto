// Secrets are not in wrangler.jsonc, so `wrangler types` can't see them.
// The generated file declares Env twice (global and Cloudflare.Env); extend both.
interface Secrets {
  FRAME_KEY: string;
  FAMILY_PASSWORD: string;
}
interface Env extends Secrets {}
declare namespace Cloudflare {
  interface Env extends Secrets {}
}
