# Backend API

The Worker in [`backend/`](../backend/) is the only way in to the Photos. Every request carries a bearer token: the Frame's secret key for `/api/frame/*`, the family password for everything else. The password is sent percent-encoded (`encodeURIComponent`), since a header can't carry every character; the Frame's key is sent as it is. A wrong or missing token gets `401`. More than 100 requests a minute with the family password from one address, right or wrong, get `429`.

## For the Frame

### `POST /api/frame/check-in`

One request per wake-up. The Frame reports its Frame Status and gets everything it needs back.

Request:

```json
{ "power": "mains", "showing": 12 }
```

- `power`: `"mains"` or `"battery"`.
- `showing`: the id of the Photo on screen, or `null`.

Anything else gets `400`, and the last good Frame Status is kept.

Response:

```json
{
  "photos": [{ "id": 12, "from": "Luca", "caption": "Christmas at home" }],
  "schedule": {
    "mains": { "checkEveryMinutes": 15, "slideshowEveryMinutes": 180 },
    "battery": { "checkEveryMinutes": 120, "slideshowEveryMinutes": 0 },
    "quietHours": { "from": "22:00", "to": "07:00" },
    "timezone": "CET-1CEST,M3.5.0,M10.5.0/3"
  },
  "time": 1797500000
}
```

- `photos`: every Photo, **oldest first**. Ids are positive integers that fit a `uint32`, and a newer Photo always has a higher id. This is the list `Slideshow::sync` takes. A Photo missing from the list has been deleted.
- `caption` is `""` when there is none.
- `schedule`: the values from PRODUCT.md. `slideshowEveryMinutes: 0` means the Slideshow is paused. `timezone` is a POSIX TZ string for `configTzTime()`.
- `time`: the server's clock in Unix seconds, so the Frame needs no separate NTP request.

### `GET /api/frame/photos/{id}/{landscape|portrait}`

The ready-to-draw Crop: exactly 192,000 bytes of `application/octet-stream`. `404` if the Photo doesn't exist.

The bytes are the panel's frame buffer, so the Frame can `pushImage(0, 0, 800, 480, …)` them without converting:

- 800 × 480 pixels, rows from the top-left, 400 bytes per row.
- Two pixels per byte, the **left pixel in the high nibble**.
- Each nibble is a Seeed_GFX colour code: `0x0` white, `0x2` green, `0x6` red, `0xB` yellow, `0xD` blue, `0xF` black.
- A **portrait** Crop (480 × 800) is turned **clockwise** onto the panel: its top edge runs down the panel's right edge. If the case stands the other way in portrait, flip `PORTRAIT_CLOCKWISE` in `backend/public/js/prepare.js`.

The Upload Page makes these bytes on the phone (ADR 0002) with `prepareCrop`, which crops, scales and Floyd-Steinberg-dithers the Photo against the panel's palette.

## For the Upload Page

### `POST /api/photos`

`multipart/form-data` with:

- `from`: the Family Member's name (required, at most 40 characters; surrounding spaces are trimmed).
- `caption`: optional, at most 100 characters.
- `landscape`, `portrait`: the two Crops, each exactly 192,000 bytes.
- `original`: the original image file, at most 10 MB. The Upload Page warns about a larger one when it is picked.

`201 { "id": 13 }`, or `400` with a short reason as text. Nothing is stored on `400`.

### `GET /api/frame-status`

`{ "status": null }` before the first check-in, otherwise:

```json
{ "status": { "power": "battery", "showing": 12, "lastCheckIn": 1797500000 } }
```

`lastCheckIn` is Unix seconds.

## Storage

One private R2 bucket:

| Key | What |
|---|---|
| `photos/<id, 10 digits>/landscape` | landscape Crop |
| `photos/<id, 10 digits>/portrait` | portrait Crop |
| `photos/<id, 10 digits>/original` | the original; the name and Caption are its custom metadata |
| `next-photo-id` | the next id, advanced with a conditional write so two uploads at once never share an id |
| `frame-status.json` | the last Frame Status |
