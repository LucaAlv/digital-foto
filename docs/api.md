# Backend API

The Worker in [`backend/`](../backend/) is the only way in to the Photos. Every request carries a bearer token: the Frame's secret key for `/api/frame/*`, the family password for everything else. A wrong or missing token gets `401`.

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

The ready-to-draw Crop: exactly 192,000 bytes of `application/octet-stream` (800 × 480, 4 bits per pixel, the panel's colour codes; see `crop_format.h`). `404` if the Photo doesn't exist.

## For the Upload Page

### `POST /api/photos`

`multipart/form-data` with:

- `from`: the Family Member's name (required; surrounding spaces are trimmed).
- `caption`: optional.
- `landscape`, `portrait`: the two Crops, each exactly 192,000 bytes.
- `original`: the original image file.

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
