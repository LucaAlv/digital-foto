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
openssl rand -hex 10                     # makes a family password
npx wrangler secret put FAMILY_PASSWORD  # paste it; shared with the Family Members
npm run deploy
```

Use a generated family password, not a word or a name: the Upload Page is on a public address. Each phone asks for it only once. The Worker also allows only 100 requests a minute from one address (`ratelimits` in `wrangler.jsonc`).

## The Upload Page

Plain JS modules in `public/js/`, no build step, type-checked through JSDoc (`tsconfig.page.json`):

- `page.js` wires the screens; the logic sits in the tested modules below it.
- `identity.js`: the name and family password, kept in the phone's `localStorage` and asked once. A `401` forgets the password and asks again.
- `crop-box.js`: the default, drag and zoom geometry of a Crop box.
- `prepare.js`: crop, scale and dither a Crop (ADR 0002).
- `strip.js`: the Caption Strip over each preview, as the firmware draws it.
- `send.js`: "Send all", one `POST /api/photos` per Photo in the order picked, with an upload key so a retry never stores a Photo twice; also checks the password when it is typed in.
- `album.js`: All Photos and their previews, deleting, restoring, and the Frame Status line. `album-screen.js` wires it to the page.
- `settings.js`: loading and saving the Settings and their choice lists. `settings-screen.js` wires it to the page.
- `decode.js`: the browser decodes the Photo and applies EXIF rotation; HEIC it can't read goes to `heic.js`.
- `heic.js`: decodes HEIC with the vendored [heic-to](public/vendor/heic-to/README.md), loaded only then. Gives up after two minutes, and tells a decoder that didn't load (try again) from a Photo it can't read.

`public/_headers` sets a strict Content-Security-Policy, since the password sits in `localStorage`.

Check by hand on a real phone after changing decoding or the editor: a Photo taken sideways, a HEIC, a 48 MP Photo, pinching a box, and the page saved to the home screen (which keeps its own storage, so it asks for the name and password once more).
