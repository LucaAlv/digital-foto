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
npx wrangler secret put FRAMES           # paste the list of Frames, below
npm run deploy
```

Use generated keys and family passwords, not words or names: the Upload Page is on a public address. Each phone asks for a Frame's password only once. The Worker also allows only 100 requests a minute from one address (`ratelimits` in `wrangler.jsonc`).

## Frames

The Worker serves every Frame in the secret `FRAMES`, each with its own Photos, Settings and Frame Status (ADR 0004). It is a JSON list, one entry per Frame:

```json
[
  { "id": "nord", "name": "Oma & Opa Nord", "key": "…", "password": "…" },
  { "id": "sued", "name": "Oma & Opa Süd", "key": "…", "password": "…" }
]
```

- `id`: 1 to 32 lowercase letters, digits or `-`, not starting with `-`. Never change it: the Frame's Photos are stored under it (`frames/<id>/`).
- `name`: what the Upload Page shows, at most 40 characters.
- `key`: the Frame's secret key, also in that Frame's settings file (`frame_key`). Printable ASCII without spaces: `openssl rand -hex 24`.
- `password`: the family password for that Frame, shared with its Family Members: `openssl rand -hex 10`.

Keep the whole list in one entry of your password manager; that is its master copy. Every key and password must differ from all the others, keys and passwords alike. If the list is unusable, the Worker lets nobody in and answers `503`; `npx wrangler tail` shows why, without the secrets.

**Adding a Frame:** add an entry in the password manager, paste the whole list into `npx wrangler secret put FRAMES` (it replaces the old one at once, no deploy needed), and flash the new Frame with its own settings file: `python3 tools/flash_settings.py settings-sued.ini`. Only one Frame may be plugged in while flashing. Family Members who have a Frame already add the new one on the Upload Page under Settings, with its password.

**Changing a password:** replace it in the list. The phones ask for the new one. Never give a password to another Frame later: a phone that still has it would then send to that Frame.

**A Frame used for testing:** storage starts empty, so the first Photo sent is Photo 1 again. A Frame that still knows a Photo 1 from testing would take the new one for the old one: it gets the new Crops, but doesn't show it as a New Photo. Flash its new settings, then let it check in once before the first Photo is sent (press R, or wait for its next check-in): it sees an empty list and forgets its old Photos.

## Silence alert

When a Frame hasn't checked in for more than 30 h, its family gets an email, and another one once it is back. The Worker looks once an hour by day (`src/silence.ts`; the details are in [docs/api.md](../docs/api.md#storage)), so a Frame that dies on Monday evening is reported on Wednesday morning. Until it is set up, nothing is sent and everything else works as before.

The emails go through Cloudflare Email Service (Beta), which is free for addresses confirmed once. Cloudflare and the recipients' mail providers see the Frame's name, the time of its last check-in and the addresses. Neither the addresses nor the sender belong in this repository: it is public.

**Setting it up:**

1. Have a domain in the Cloudflare account: buy one there, or move an existing one's DNS. Turn on auto-renewal: without the domain every send fails.
2. In the dashboard, under Compute > Email Service > Email Sending, onboard the domain.
3. Under Compute > Email Service > Email Routing > Destination Addresses, add each family address. Each person clicks the link in the confirmation mail once; until then the address is listed as pending.
4. Set the sender, an address at that domain such as `rahmen@<domain>`:

   ```sh
   npx wrangler secret put ALERT_FROM
   ```

5. Add `alertTo` to each Frame's entry in the password manager, then paste the whole list into `npx wrangler secret put FRAMES`:

   ```json
   { "id": "nord", "name": "Oma & Opa Nord", "key": "…", "password": "…", "alertTo": ["anna@example.com", "ben@example.com"] }
   ```

   Put yourself into every Frame's list: two alerts at once mean the backend, not the Frames.
6. `npm run deploy`. Steps 4 to 6 work in any order.
7. Test it for real before the handover. Let the Frame check in, unplug it (the battery too) and leave it until the alert arrives, at the latest on the morning after next. Plug it in again and wait for the second message. Look in the spam folder too: "sent" only means accepted, not delivered.

**Switching a Frame off on purpose:** take its `alertTo` out first, and put it back only after the Frame has checked in again. Without `alertTo` there is no alert.

**If no alert comes:** the runs are listed in the dashboard (the Worker's Settings > Trigger Events > View events), and its log has the reason if one failed. During a run, `npx wrangler tail` shows it live. The log names the Frame, the address by its place in `alertTo`, and Cloudflare's error code. A mistyped or unconfirmed address never affects the Upload Page or the Frames, and the message is tried again every hour by day. An entry in `alertTo` that isn't an email address at all stops that Frame's alert until it is corrected. If the Worker itself is down, nobody is told.

## The Upload Page

Plain JS modules in `public/js/`, no build step, type-checked through JSDoc (`tsconfig.page.json`):

- `page.js` wires the screens; the logic sits in the tested modules below it.
- `identity.js`: the Family Member's name and the Frames this phone knows, each with its family password, kept in the phone's `localStorage` and asked once. A `401` forgets only the password that was refused; the Frame stays with its name. The single password of a phone from before there were several Frames counts as a Frame without a name until the next answer names it.
- `one-frame.js`: requests tied to one Frame. The password is fixed when a screen is opened, and once another Frame is shown, no answer about the one before arrives any more: every Frame has a Photo 1.
- `deliver.js`: one batch, several Frames: which Photo still has to go to which Frame, what the button does, and what the cards and the summary say.
- `crop-box.js`: the default, drag and zoom geometry of a Crop box.
- `prepare.js`: crop, scale and dither a Crop (ADR 0002).
- `strip.js`: the Caption Strip over each preview, as the firmware draws it.
- `send.js`: sending to one Frame, one `POST /api/photos` per Photo in the order picked, with an upload key so a retry never stores a Photo twice; also checks a password when it is typed in, and learns which Frame it belongs to.
- `album.js`: All Photos and their previews, deleting, restoring, and the Frame Status line. `album-screen.js` wires it to the page.
- `settings.js`: loading and saving the Settings and their choice lists. `settings-screen.js` wires it to the page.
- `decode.js`: the browser decodes the Photo and applies EXIF rotation; HEIC it can't read goes to `heic.js`.
- `heic.js`: decodes HEIC with the vendored [heic-to](public/vendor/heic-to/README.md), loaded only then. Gives up after two minutes, and tells a decoder that didn't load (try again) from a Photo it can't read.

`public/_headers` sets a strict Content-Security-Policy, since the password sits in `localStorage`.

Check by hand on a real phone after changing decoding or the editor: a Photo taken sideways, a HEIC, a 48 MP Photo, pinching a box, and the page saved to the home screen (which keeps its own storage, so it asks for the name and password once more).
