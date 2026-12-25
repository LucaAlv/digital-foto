# Digital Foto: Product Design

A colour e-ink picture frame for the Grandparents. A few Family Members send Photos from their phones; the Frame shows them automatically. The Grandparents only look and, if they want, press a button. Terms are defined in [GLOSSARY.md](GLOSSARY.md); key decisions are recorded in [docs/adr/](docs/adr/).

## Goals

- **Zero effort for the Grandparents.** No setup, no charging, no app. If something breaks, the family notices first.
- **Personal.** Every Photo says who sent it. New Photos appear by themselves.
- **Fixable from afar.** Firmware updates, settings and Wi-Fi recovery work without a visit.

## The Frame

- Plugged into USB; a small LiPo bridges power cuts. E-ink keeps its picture without power.
- Stands in landscape or portrait (3D-printed case with feet on two sides, buttons on one edge, labelled ◀ ▶ ⟳).
- Each Photo fills the screen with a **Caption Strip** along the bottom: "From Luca · Christmas at home". No clock or date.

### Buttons

| Button | Short press | Hold 5 s |
|---|---|---|
| ◀ Back | Step back through the Photos actually shown, like a browser's back button | — |
| ▶ Next | Show the oldest waiting New Photo; if none, the next Slideshow Photo | — |
| ⟳ Orientation | Toggle landscape / portrait (remembered, also across power loss) | Start Setup Mode, or end it |

A redraw takes about 35 s and the panel can't update a part of itself, so no icon can appear quickly. Instead the redraw starts at once, which makes the panel flicker, and an LED stays on until it is done. Only when ⟳ is held does the LED go off sooner, as soon as the 5 s are over: that tells the person to let go. Presses during a redraw are ignored, so an impatient second press never skips a Photo.

### Schedule

| | On mains | On battery |
|---|---|---|
| Check for New Photos | every 15 min, 07:00–22:00 | every 2 h |
| Slideshow change | every 3 h, 07:00–22:00 | paused |
| Night (22:00–07:00) | no automatic redraws or checks; buttons still redraw | no automatic redraws or checks; buttons still redraw |
| New Photo arrives | shown automatically at the next check | shown at the next check |

- The Slideshow shuffles: every Photo once, in random order, before any repeats.
- The numbers above are the defaults. Family Members change the mains intervals and the quiet hours on the Upload Page (Settings); the battery values stay fixed.
- The schedule values live on the server; the Frame fetches them with each check.
- A battery icon appears in the Caption Strip only when the battery is low. If no other redraw is due, the Frame redraws the same Photo for it: once by day when the battery gets low, and once by day when the power is back.
- The Frame notices that the power is gone or back at its next wake-up. On battery that can take 2 h by day, and until the morning at night; a key press makes it look at once. It answers the press first, so if that redraws the picture, the battery icon comes or goes only with the next redraw, at the latest at the next wake-up by day. If a measurement is unclear, it stays with what it knew, and right after the power comes on it assumes mains. A Frame without a battery always runs on mains.

### Resilience

- **Local Stock:** 30 ready-to-show Photos in both Orientations in flash. Slideshow, Next and Back work offline.
- **Wi-Fi lost for about 1 h:** the Slideshow continues from the Local Stock. The Caption Strip says "WLAN weg – Luca anrufen" (Wi-Fi gone, call Luca), and above it stands a QR code. The Frame opens a hotspot (Setup Mode). Scanning the code joins it and opens a German form, where a visitor enters the new Wi-Fi details; the hotspot's name, password and address stand under the code for phones that can't scan it. The Frame takes the new details only once it has checked in with them. If the old Wi-Fi comes back, Setup Mode ends by itself, but the Frame only looks for it while no phone is on the hotspot. Only time in which the Frame looks for the Wi-Fi counts, so a router that is off at night doesn't start it, and with checks more than an hour apart it starts at the second failed one. The notice waits for the morning if this happens at night, except after a power cut: until the server has told the time, the Frame can't know whether it is night, so it draws the notice at once. Removing it waits for the day as far as the Frame knows the time, unless somebody ended Setup Mode.
- **Power cut:** the router is usually off as well, so on battery the Frame never starts Setup Mode by itself, and that time doesn't count towards the hour without Wi-Fi. A session that started by itself ends within about 5 min, or once no phone is on the hotspot. One started by hand goes on.
- **Low battery:** the Frame installs no firmware. If a redraw is too much for the battery and the Frame restarts, it doesn't try again by itself until the power is back; a key still redraws.
- **Setup Mode by hand:** holding ⟳ for 5 s starts it at any time, with the notice "WLAN einrichten" (set up the Wi-Fi). It ends after 30 min without a form, or when ⟳ is held again.
- **Firmware updates:** at night, over Wi-Fi. A new version must boot and reach the server, or the Frame rolls back.
- **Frame Status:** the Frame reports with every check when it last checked in, mains or battery, and the current Photo.

## The Upload Page

A web page that can be saved to the phone's home screen, protected by a family password (changeable by Luca). Each Frame has its own, and the password decides which Frame a phone reaches. Most Family Members have one Frame; a phone can also know several, added with their passwords under Settings.

1. On first open, it asks „Wer bist du?“ and remembers the name on that phone.
2. The Family Member picks one or several Photos.
3. For each Photo, it shows two **Crops** side by side, landscape 800×480 and portrait 480×800, both centred automatically and both already dithered to the panel's 6 colours. This preview is the Crop as the Frame will show it, seen from a few steps away, where the single dots blend. If both look fine, one tap is enough; otherwise the Family Member drags or zooms a crop box.
4. An optional Caption, shared across the batch and editable per Photo.
5. On a phone that knows several Frames, „An welche Rahmen?“ asks where the batch goes. Nothing is ticked beforehand, so no Photo reaches the wrong side of the family by accident.
6. „Alle senden“ uploads both ready-to-draw Crops plus the original, once for each chosen Frame. The result is shown per Frame, and trying again sends only what is still missing. A Photo that reached one Frame keeps its Caption and Crops, so the others get the same.

It also shows:

- **All Photos**, where any Family Member can delete any Photo. A Photo sent to two Frames is two Photos: deleting it from one leaves the other, and the page says so. Deleted Photos go to a trash that keeps them for 30 days; until then, any Family Member can restore them. A restored Photo appears on the Frame as a New Photo, unless it was restored before the Frame noticed it was gone.
- **Frame Status**: „Der Rahmen „Oma & Opa Nord“ hat sich vor 12 Min. gemeldet · am Stromnetz · zeigt: Weihnachten zu Hause“.
- **Settings**: how often the Frame checks and changes its Photo, and its quiet hours. Below them, the Frames this phone knows can be added and removed.

All Photos, Settings and Frame Status show one Frame at a time, always with its name. With several, a drop-down switches between them. When a Frame's password was changed, the phone asks for the new one by the Frame's name and keeps the others.

## Backend

Cloudflare: Pages hosts the Upload Page, R2 stores the Photos privately, and a Worker provides the API between them.

- **Family Member access:** each Frame has its own family password.
- **Frame access:** each Frame has its own secret key, set when it is flashed.
- **Schedule values and the firmware for updates:** both are served from here.
- **Silence alert:** when a Frame hasn't checked in for more than 30 h, its own family gets an email, and another one once it is back. Only by day, and only to the addresses set for that Frame.

## Out of scope for now

See the "Later" section in [TODOS.md](TODOS.md).
