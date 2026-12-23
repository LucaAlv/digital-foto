# Backend API

The Worker in [`backend/`](../backend/) is the only way in to the Photos. Every request carries a bearer token: the Frame's secret key for `/api/frame/*`, the family password for everything else. The password is sent percent-encoded (`encodeURIComponent`), since a header can't carry every character; the Frame's key is sent as it is. A wrong or missing token gets `401`. More than 100 requests a minute with a family password from one address, right or wrong and whichever Frame it is for, get `429`.

**The token picks the Frame.** One Worker serves several Frames (ADR 0004), each with its own key, family password, Photos, trash, Settings and Frame Status. Every key and password belongs to exactly one Frame, so the paths below are the same for all of them, and a request only ever sees the Frame its token belongs to: another Frame's Photo is `404`, as if it didn't exist. A Frame's key is no family password and the other way round. The Frames are the Worker secret `FRAMES` ([backend/README.md](../backend/README.md)). If it is unusable, every request to `/api/` gets `503` (never `401`, so no phone forgets its password) and the reason goes to the Worker's log.

## For the Frame

### `POST /api/frame/check-in`

One request per wake-up. The Frame reports its Frame Status and gets everything it needs back.

Request:

```json
{ "power": "mains", "showing": 12, "firmware": "9e94…" }
```

- `power`: `"mains"` or `"battery"`.
- `showing`: the id of the Photo on screen, or `null`.
- `firmware`: the version the Frame runs, 64 hex digits. Optional.

Anything else gets `400`, and the last good Frame Status is kept.

Response:

```json
{
  "photos": [{ "id": 12, "from": "Luca", "caption": "Christmas at home", "version": "0b6e…" }],
  "schedule": {
    "mains": { "checkEveryMinutes": 15, "slideshowEveryMinutes": 180 },
    "battery": { "checkEveryMinutes": 120, "slideshowEveryMinutes": 0 },
    "quietHours": { "from": "22:00", "to": "07:00" },
    "timezone": "CET-1CEST,M3.5.0,M10.5.0/3"
  },
  "time": 1797500000
}
```

- `photos`: every Photo, **oldest first**. Ids are positive integers that fit a `uint32`, and a newer Photo always has a higher id. This is the list `Slideshow::sync` takes. A Photo missing from the list has been deleted. One that comes back was restored, and counts as a New Photo. A Photo deleted and restored between two check-ins never went missing, so nothing changes for the Frame.
- `caption` is `""` when there is none.
- `version` changes when the Photo is sent again, and its Crops with it, while the id stays. The Frame then downloads the Crops again. It can be `""`.
- `schedule`: the values from PRODUCT.md. `mains` and `quietHours` are the family's [settings](#get-apisettings), or the defaults when none are saved or the stored ones are unusable; `battery` and `timezone` are fixed in the Worker (`src/schedule.ts`). If the bucket can't be read, the check-in fails with `500` rather than send the defaults, and the Frame keeps its last values. `slideshowEveryMinutes: 0` means the Slideshow is paused. `timezone` is a POSIX TZ string for `configTzTime()`.
- The Frame refuses the whole reply, as if it were offline, if a value it uses is missing or makes no sense. So `checkEveryMinutes` must be at least 1. `quietHours` can't start after midnight: `"22:00"` to `"07:00"` and `"00:00"` to `"07:00"` work, `"01:00"` to `"07:00"` doesn't. `timezone` can't be a name like `Europe/Berlin`, and summer time needs both its dates. Those must have the form `M3.5.0` or `M3.5.0/3` (month, week, weekday, and the hour it changes, from 0 to 24); the other POSIX forms, `J60` and `59`, and hours outside that range, such as `/-1`, don't work.
- `time`: the server's clock in Unix seconds, so the Frame needs no separate NTP request.

### `GET /api/frame/photos/{id}/{landscape|portrait}`

The ready-to-draw Crop: exactly 192,000 bytes of `application/octet-stream`. `404` if the Photo doesn't exist. A Photo in the trash still answers, so a delete between the check-in and the download does no harm.

The bytes are the panel's frame buffer, so the Frame can `pushImage(0, 0, 800, 480, …)` them without converting:

- 800 × 480 pixels, rows from the top-left, 400 bytes per row.
- Two pixels per byte, the **left pixel in the high nibble**.
- Each nibble is a Seeed_GFX colour code: `0x0` white, `0x2` green, `0x6` red, `0xB` yellow, `0xD` blue, `0xF` black.
- A **portrait** Crop (480 × 800) is turned **clockwise** onto the panel: its top edge runs down the panel's right edge. If the case stands the other way in portrait, flip `PORTRAIT_CLOCKWISE` in `backend/public/js/prepare.js`.

The Upload Page makes these bytes on the phone (ADR 0002) with `prepareCrop`, which crops, scales and Floyd-Steinberg-dithers the Photo against the panel's palette.

### `GET /api/frame/firmware`

The firmware the Frame should run: the one published last with `tools/publish_firmware.py`.

```json
{ "version": "9e94…", "size": 1297456 }
```

`version` is the SHA-256 of the build's `firmware.elf`, which is also part of the image, and `size` is in bytes. `404` if none was published yet. The Frame installs any version other than its own, so an older one works too.

### `GET /api/frame/firmware/{version}`

That version's `firmware.bin` as `application/octet-stream`, or `404`. Older versions stay available.

The firmware is the same for every Frame, so both firmware routes take any Frame's key.

## For the Upload Page

### `POST /api/photos`

`multipart/form-data` with:

- `key`: the upload key, 16 to 64 letters, digits, `_` or `-`. The Upload Page makes one per picked Photo and sends the same one on every try, so a retry after a lost reply or a half-finished upload replaces the first try, all of it or nothing, and returns the same id. It also takes the Photo out of the trash. Optional: without it, every request adds a Photo.
- `from`: the Family Member's name (required, at most 40 characters; surrounding spaces are trimmed).
- `caption`: optional, at most 100 characters.
- `landscape`, `portrait`: the two Crops, each exactly 192,000 bytes.
- `original`: the original image file, at most 10 MB. The Upload Page warns about a larger one when it is picked.

`201 { "id": 13 }`, or `400` with a short reason as text. Nothing is stored on `400`.

### `GET /api/photos`

All Photos and the trash, both **newest first**. Times are Unix seconds.

```json
{
  "photos": [{ "id": 12, "from": "Luca", "caption": "Christmas at home", "sent": 1797500000, "version": "0b6e…" }],
  "trash": [{ "id": 11, "from": "Anna", "caption": "", "sent": 1797400000, "version": "93fa…", "deleted": 1797490000 }]
}
```

`version` changes when the Photo is sent again, and its Crops with it.

### `GET /api/photos/{id}/{landscape|portrait}`

The same bytes the Frame gets, for the preview; also for a Photo in the trash. The phone may keep them for a day, so the Upload Page adds `?v=<version>`, which the Worker ignores. Every Frame has a Photo 1, so the reply carries `Vary: authorization`: a phone that knows two passwords keeps each Frame's copy apart. Each counts towards the 100 requests a minute, so the Upload Page loads 12 at a time.

### `DELETE /api/photos/{id}`

Moves the Photo to the trash, where it stays for 30 days. `204`, also if it is there already, or `404` if there is no such Photo.

### `POST /api/photos/{id}/restore`

Takes it out again. `204`, also if it wasn't in the trash, or `404` if it is gone for good: its 30 days are over, even if the clean-up hasn't run yet.

### `GET /api/frame-status`

The Frame the password belongs to, and its Frame Status. `status` is `null` before the first check-in, otherwise:

```json
{
  "frame": { "id": "nord", "name": "Oma & Opa Nord" },
  "status": { "power": "battery", "showing": 12, "firmware": "9e94…", "lastCheckIn": 1797500000 }
}
```

`frame` is the Frame's entry in `FRAMES`: `id` never changes, `name` is for the page. The Upload Page also calls this to check a password when it is typed in.

`lastCheckIn` is Unix seconds. `firmware` is `null`, or missing, if the Frame didn't report it. The Upload Page doesn't show it.

### `GET /api/settings`

What the family has chosen for the Frame's schedule on mains power, and its quiet hours. The defaults (PRODUCT.md, "Schedule") until someone saves:

```json
{
  "slideshowEveryMinutes": 180,
  "checkEveryMinutes": 15,
  "quietHours": { "from": "22:00", "to": "07:00" }
}
```

### `PUT /api/settings`

Replaces all of them, with the same JSON. `204`, or `400` with the reason as text and nothing stored. Only these fields are kept; the rest of the body is ignored. Limits, which keep every reply one the Frame accepts (see the check-in above):

| Field | Allowed |
|---|---|
| `slideshowEveryMinutes` | `0` (paused), or a whole number from 30 to 1440 |
| `checkEveryMinutes` | a whole number from 5 to 240 |
| `quietHours.from` | `HH:MM` from `18:00` to `23:59`, or `00:00` |
| `quietHours.to` | `HH:MM` from `04:00` to `12:00` |

The Upload Page offers only some of these (`public/js/settings.js`). Two people saving within moments don't merge: the last save wins. `timezone` and the battery values aren't settings.

## Storage

One private R2 bucket. Everything of a Frame is under `frames/<id>/`, with `<id>` from `FRAMES`; only the firmware is shared, under `firmware/`. So a Frame's Photo 12 is at `frames/nord/photos/0000000012/original`. Within `frames/<id>/`:

| Key | What |
|---|---|
| `photos/<id, 10 digits>/<crops>/landscape` | landscape Crop; `<crops>` is a new name for every try |
| `photos/<id, 10 digits>/<crops>/portrait` | portrait Crop |
| `photos/<id, 10 digits>/original` | the original; the name and Caption are its custom metadata, and so is `crops`: which Crops are the Photo's. Written last, so it switches the whole Photo at once. Photos from before that have no `crops`, and their Crops right in the folder |
| `trash/<id, 10 digits>` | empty; its Photo is in the trash since this was written |
| `uploads/<upload key>` | the id given to that upload |
| `next-photo-id` | the next id, advanced with a conditional write so two uploads at once never share an id |
| `frame-status.json` | the last Frame Status |
| `silence-alert.json` | who was told about a silence, and the check-in it began with; removed once the Frame is back and they were told so |
| `settings.json` | the family's settings; missing or unusable, the defaults apply |

Shared, at the top of the bucket:

| Key | What |
|---|---|
| `firmware/<version>.bin` | a published firmware |
| `firmware/current.json` | the version the Frames should run, and its size; written after its file |

Two jobs run by themselves (`triggers` in `wrangler.jsonc`, in UTC), each in runs of its own, so neither stops the other. Both go through every Frame in `FRAMES`. A Frame a job fails for doesn't stop the others; the run is reported as failed afterwards, naming that Frame.

**Clean-up,** once a day (`0 2 * * *`). It removes Photos that have been in the trash for 30 days, Crops older than a day that no original names (an upload that failed partway, or Crops a retry replaced), and upload keys older than 30 days.

**Silence check,** once an hour from 7:00 to 19:00 UTC (`0 7-19 * * *`), by day in Germany. If a Frame's last check-in is more than 30 h ago, each address in its `alertTo` gets one email. Once the Frame has checked in again, those who were told get a second one, if they are still in `alertTo`. A message that could not be sent is tried again at the next run. A Frame that never checked in, or has no `alertTo`, causes none. 30 h is more than any healthy Frame needs: the widest settings above allow 22 h without a check-in, 26 h if one check fails, and 27 h when the clocks go back. The check only reads `frame-status.json`. Setting it up: [backend/README.md](../backend/README.md#silence-alert).
