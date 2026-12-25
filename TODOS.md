# Implementation Todos

Rough order. Each todo gets planned in detail when it is picked up. Firmware logic is written test-first and runs as native tests without hardware. See [PRODUCT.md](PRODUCT.md) for the design.

✅ = built and merged. Numbers stay fixed, since the code and other todos refer to them, so later additions (19–24) sit out of order.

## Phase 1: Foundation

1. ✅ **Fix the board configuration.** Switch `platformio.ini` to `seeed-xiao-esp32-s3-plus` with a 16 MB partition table that has room for two firmware slots (for later updates) and the Local Stock. Check that the test pattern still draws. *Everything else builds on this.*

2. ✅ **Native test environment.** Add a PlatformIO `native` environment and a test framework, so the Frame's logic can be tested on the laptop. *Needed by every firmware logic todo.*

## Phase 2: Frame logic (no hardware, test-first)

3. ✅ **Slideshow and New Photo Queue.** The rules for which Photo comes next: the New Photo Queue (oldest first), then a shuffled Slideshow with no repeats until every Photo has been shown, handling Photos that are added or deleted. *Core of Next and of the automatic changes.*

4. ✅ **Back history.** The list of Photos actually shown, which Back steps through. *Completes the button behaviour together with 3.*

5. ✅ **Schedule.** Given the time, the power source and the server's schedule values, decide when to check, when to change the Slideshow and when to stay still at night. *Drives the main wake/sleep loop in Phase 4.*

## Phase 3: Backend and Upload Page

6. ✅ **Cloudflare setup.** Worker (also serving the Upload Page) and R2 bucket. The family password for the Upload Page, and a per-Frame secret key. *The API that todos 7–10 and Phase 4 talk to.*

7. ✅ **API for the Frame.** The Frame checks in (sending Frame Status), gets the list of Photos and the schedule values, and downloads a Crop for its Orientation. *Contract between the backend and the firmware.*

8. ✅ **Browser-side preparation.** Crop and dither a Photo to the 6-colour palette in the browser, producing the ready-to-draw 192,000-byte format. *Heart of the Upload Page; see ADR 0002.*

9. ✅ **Upload Page: sending.** Ask the name once, pick several Photos, two crop boxes each with one-tap default, Caption, "Send all". The preview must show the Caption Strip: the Frame paints it white over the bottom 56 px of each Crop (`caption_strip::kHeight`), in portrait along the portrait's own bottom edge. Works when saved to the home screen. *What the family uses.*

10. ✅ **Upload Page: managing.** All Photos, delete with a 30-day trash, Frame Status line. Also two loose ends from sending: a retry after a lost reply stores the Photo twice (send an upload key so the Worker recognises the retry), and an upload that fails partway leaves its Crops in R2, invisible to the Frame (clean them up). *Completes the family side.*

### Loose ends from 6, 8 and 9

19. ✅ **Deploy the backend** (from 6). Follow "First deploy" in [backend/README.md](backend/README.md): create the R2 bucket, set `FRAMES` (the list of Frames with their keys and family passwords), deploy. *Needed by 20 and by 13 on the real Frame.* Deployed with `FRAMES` on 2026-12-23. The version before it, with one Frame, had been live since 2026-12-19 or earlier.

20. **Check the Upload Page on a real phone** (from 9). The hand checks at the end of [backend/README.md](backend/README.md): a sideways Photo, a HEIC, a 48 MP Photo, pinching a Crop box, and the page saved to the home screen.

21. ✅ **Tune the palette on the panel** (from 8). Compare prepared Crops on the real panel with their previews and adjust the palette colours in `backend/public/js/prepare.js`. The values and how they were chosen are in [SPECS.md](SPECS.md). *Photos already sent keep their old dithering, so do this before the family starts sending.*

22. **Look at the tuned palette on the panel once more** (from 21). After the mixing gamma was chosen by eye, the dithering changed (`clamp` in `backend/public/js/prepare.js`): dark greys no longer turn green, and vivid pinks no longer turn pale. That dithering was chosen on the panel on 2026-12-20, but the gamma was not compared again. Make the charts again with `tools/palette_chart/`, with a Photo that has dark areas, and check that 1.9 is still the best column. Also judge vivid turquoise (0, 200, 220), which comes out as plain blue, where the old dithering mixed in some green: a better match would need the colour moved into the inks' range before dithering. *Photos already sent keep their dithering, so do this before the family starts sending.*

### Before the family starts sending

23. ✅ **Upload Page in German.** All text on the page in German, informal ("du"). The Frame's own text already is. Only German, without a language switch or a translation layer. Code, docs and the API stay English. *Do it before 24, so the text 24 adds is written in German once.*

    - Settle the German word for each visible term first (Frame, Photo, Caption, All Photos, trash, Settings, quiet hours) and add it to [GLOSSARY.md](GLOSSARY.md), so the page uses one word for each thing.
    - The text is in `index.html` (also `lang`, the `aria-label`s and placeholders), `manifest.webmanifest`, `page.js`, `album-screen.js`, `album.js`, `send.js`, `settings.js` and `settings-screen.js`.
    - Not only words: dates (`en-GB` in `album-screen.js`), decimal commas ("14,2 MB"), and singular and plural forms.
    - `reasonFor` in `send.js` shows the Worker's English reason for a `400`. Show a German sentence instead; the Worker's reasons stay English, for developers.
    - The page tests check the wording, so change the expected text there first. Then look at every screen at phone width, since German is longer, above all on buttons.

24. ✅ **Several Frames, kept apart.** One Frame goes to each side of the family, and perhaps more later. Photos of one side mean nothing to the other, so each Frame gets its own Photos, trash, Settings, Frame Status, family password and secret key. One Worker, one bucket and one Upload Page serve them all. *Do it before the family starts sending: afterwards, stored Photos have to be moved and new passwords handed out.*

    How it works:

    - ✅ **The token picks the Frame.** A Frame's key or a family password belongs to exactly one Frame, so the API paths stay as they are and the firmware doesn't change. A request can only reach the Frame its token belongs to.
    - ✅ **The list of Frames is one Worker secret**, `FRAMES`, instead of `FRAME_KEY` and `FAMILY_PASSWORD`: for each Frame an id that never changes, a name for the page ("Oma & Opa Nord"), a key and a password. Another gift is another entry, without new code. If the list is unusable, or two entries share an id, or any two keys or passwords are the same, the Worker lets nobody in. Keys and passwords are compared with each other too, in the form they are sent (a password URL-encoded), so one Frame's key can never open another Frame's Photos.
    - ✅ **Storage:** everything except `firmware/` moves under `frames/<id>/`, including the Photo counter and the upload keys. The functions in `photos.ts`, `settings.ts` and `frame-status.ts` already take the bucket as a parameter, so they can get one that adds the prefix. The daily clean-up runs for every Frame in the list, and a failure for one must not stop the others.
    - ✅ **On the phone:** it remembers one password per Frame, and Settings gets "add another Frame". Most Family Members have one and see no difference, except that the status line names it. A `401` forgets only that Frame's password. A phone with the old single password keeps working.
    - ✅ **Sending:** with several Frames, the Family Member chooses one or more for each batch. Nothing is chosen beforehand, so no Photo goes to the wrong side by accident. The page sends the batch once per Frame, with the same upload keys. The result is shown per Frame, and a retry goes only where it failed. *A Photo that reached at least one Frame keeps its Frames, Caption and Crops.*
    - ✅ **A Photo sent to two Frames is two Photos.** Deleting it from one leaves the other, and the page says so.
    - ✅ **All Photos, Settings and Frame Status** are shown for one Frame at a time, always with its name, and a switch when the phone knows several.

    Also part of it:

    - ✅ `tools/flash_settings.py` reads only `settings.ini`. Let it take another file, so each Frame keeps its own, and make git ignore those too: they hold secrets.
    - ✅ If the Worker already holds Photos worth keeping, move them under the first Frame's prefix with their ids, and the Photo counter with them, so no id is handed out twice. Otherwise start empty: only then do ids start at 1 again. Let a Frame that was used for testing check in once before the first Photo is sent, or it would take a new Photo with an id it knows for an old one. *An earlier version had been deployed and its bucket held objects, but none were worth moving, so storage starts empty (decided 2026-12-23). The old objects outside `frames/` and `firmware/` are still in the bucket, unused; `backend/README.md` says to let a tested Frame check in first.*
    - ✅ Test above all that nothing crosses over: with one Frame's password or key, no request can list, load, delete or restore another Frame's Photos, or change its Settings.
    - ✅ Update PRODUCT.md, GLOSSARY.md (Frame, Family Member, the family password), `docs/api.md` and `backend/README.md`, and record the decision as ADR 0004. The alternative was a separate Worker for each family: hardly any code, but shared Photos would have to be sent twice by hand, and every deploy and firmware update repeated.

    Found while landing the Worker half, settled with the page:

    - ✅ The "Upload Page" section of `backend/README.md` described one password in `identity.js`.
    - ✅ Todo 19 said to set `FRAME_KEY` and `FAMILY_PASSWORD`; it now says `FRAMES`.
    - ✅ `hasBearer` (`backend/src/auth.ts`) also took a token sent without `Bearer `. It refuses one now.
    - An unusable `FRAMES` writes one log line per request; fine for a typo noticed at once, noisy if it stays. *Stays as it is: logging once per isolate would hide the reason from someone who starts `npx wrangler tail` later.*
    - ✅ After a tested Frame has checked in to the empty Worker, it still reports its old test picture as Photo 1 (`onPanel` in `lib/frame_logic/src/wake_up.cpp` stays while there is nothing else to draw). So once the first real Photo 1 was sent, the page said the Frame shows it. *The status line now leaves out a Photo sent after the last check-in; the firmware is unchanged.*

    Found while landing the page half, for later:

    - No test loads `page.js`, `album-screen.js` or `settings-screen.js`: the drop-down, the locks during a delete or a save, "Später" and "Abbrechen", and asking for a password after a send were only checked by hand in a browser. The "Photo 1" test in `one-frame.test.ts` builds its own view, so it wouldn't notice if All Photos shared its cards between Frames again. A few browser tests would cover both.
    - If another tab already has a Frame's new password, a delete that is refused with the old one opens All Photos again without a word. The Photo is still there; deleting it again works.
    - The test "sends each Photo as its own request" in `send.test.ts` ran into its 5 s limit twice while the Mac was overloaded.

## Phase 4: Frame on real hardware

11. ✅ **Drawing a Photo.** Draw a ready-to-draw Crop plus the Caption Strip (name, Caption, notices) in both Orientations. *First visible end-to-end result.*

12. ✅ **Buttons and deep sleep.** Wake from deep sleep on any of the three keys (see SPECS.md). Short press vs 5 s hold. The answer to a press is the panel's flicker plus the LED, and presses during a redraw are ignored (see PRODUCT.md). Keep the Slideshow's state and the Orientation across sleep. Buttons redraw at night too: the Schedule's `mayRedraw` only limits automatic redraws. *Connects the logic from Phase 2 to the hardware.*

13. ✅ **Wi-Fi, check-in and Local Stock.** Connect, check in, download Crops into flash, keep 30, remove deleted ones, and keep working from the Local Stock when offline (`wake_up`). Everything the Frame remembers is in flash (`frame_state`), so it survives sleep and power loss. The time comes from the check-in. The Wi-Fi, the server and the secret key are flashed separately (see SPECS.md). *Makes the Frame self-running.*

14. ✅ **Power source detection.** Tell mains from battery, switch to the battery schedule, and show the low-battery icon (`power_source`). The pin only sees the battery, so the Frame looks how far its hotspot pulls the voltage down; measured values in SPECS.md. No firmware on a low battery, and a power cut that takes the router with it doesn't start Setup Mode. Still to see on the real Frame: the reading in the final firmware, the icon on the panel, and a real power cut with the router. *Uses the schedule from todo 5.*

## Phase 5: Remote care

15. ✅ **Setup Mode.** Hotspot with a Wi-Fi form. Entered by holding ⟳ for 5 s, or automatically after about 1 h without Wi-Fi, while the Slideshow continues. Caption Strip notice with QR code. The form and the notice are in German (see SPECS.md). Still to see on the real Frame with real phones: scanning the QR code, the form opening by itself, joining a new network beside the hotspot, and a power cut while saving. *Lets a visitor fix the Wi-Fi.* Open points from the review:
    - **See on the real Frame first:** the check-in that proves new details starts right after the hotspot goes off, and doesn't wait if that drops the new Wi-Fi for a moment (`network::checkInOver`). The form would then say that the server doesn't answer, although the details are right.
    - A protected network chosen without a password is tried anyway, and the form then only says that it didn't work. It could say at once that the password is missing.
    - A phone that stays on the hotspot keeps the Frame from looking for the old Wi-Fi, without a limit.
    - A form from an older list of networks comes back without saying that the list has changed.
    - A Photo that is missing in flash shows as a white picture in Setup Mode, also after a key or a Slideshow change (`Board::draw`). Only a redraw for the notice needs that; otherwise the Photo should be skipped, as outside Setup Mode.
    - If a redraw was cut short, a hold right afterwards shows the notice on a white picture until the next check, although there are Photos.
    - The form's 1 KB limit is checked only after the whole form is in memory, and a phone that sends very slowly can hold the page longer than `hotspot::stop()` waits (30 s). Both need the hotspot's password.
    - If the power goes during the 30 min of a session started by a hold and comes back at night, the panel can flicker once at night when the notice goes, as the clock is only estimated. A check-in first would prevent that if the Wi-Fi works (`checkNow` in `setup_session.cpp`).
    - While the Frame looks for the old Wi-Fi beside the hotspot, the form can also be reached from that Wi-Fi for a moment.

16. ✅ **Firmware updates over Wi-Fi.** Nightly check at 3:00, install into the second slot, roll back if the new version doesn't boot and reach the server (see SPECS.md). Tested on the real Frame on 2026-12-19 against a server on the laptop: a good update, versions that crash, hang and can't reach the server, the limit of three tries, and power cuts during the download and the trial. Still to see once the Worker is deployed: an update over https from the real server, at 3:00 by itself. *Must work before the Frame is handed over.*

## Phase 6: Handover

17. **Case.** 3D-printed case that stands in both Orientations, buttons on one edge with ◀ ▶ ⟳ labels, room for the battery if it fits, and a light hole for the board's LED, which shows that a press was noticed.

18. **Flashing and handover checklist.** Once per Frame: its entry in the list of Frames (24), its secret key, the grandparents' Wi-Fi, a final test of every button, the Upload Page link and this Frame's password sent to its side of the family.

## Later

- ✅ **Settings page in the Upload Page.** Let the family change the Slideshow interval, check interval and quiet hours.
- **Face-aware default Crops.** A better starting position for the two Crops on upload.
- ✅ **Silence alert.** Email to a Frame's own family when it hasn't checked in for 30 h, and again once it is back. The handover (18) needs the set-up in `backend/README.md` and `alertTo` in each Frame's entry.
- **Tilt switch.** Optional hardware to detect the Orientation automatically.
- **Try firmware on one Frame first.** A published firmware reaches every Frame the same night, and the trial doesn't cover drawing or the keys (see SPECS.md). With several Frames given away (24), let one Frame get a new version before the others.
