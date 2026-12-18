# Backend

The Cloudflare Worker behind the Frame and the Upload Page. The API is described in [docs/api.md](../docs/api.md).

```sh
npm install
npm test            # runs in the Workers runtime with a local R2
npm run typecheck
cp .dev.vars.example .dev.vars && npm run dev   # local server on :8787
```

`npm run typecheck` regenerates `worker-configuration.d.ts` (not committed) from `wrangler.jsonc` first.

## First deploy

```sh
npx wrangler login
npx wrangler r2 bucket create digital-foto-photos
npx wrangler secret put FRAME_KEY        # a long random string, flashed into the Frame
npx wrangler secret put FAMILY_PASSWORD  # shared with the Family Members
npm run deploy
```
