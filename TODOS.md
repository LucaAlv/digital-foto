# Implementation Todos

Rough order. Each todo gets planned in detail when it is picked up. Firmware logic is written test-first and runs as native tests without hardware. See [PRODUCT.md](PRODUCT.md) for the design.

✅ = built and merged. Numbers stay fixed, since the code and other todos refer to them, so later additions (19–21) sit out of order.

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

10. **Upload Page: managing.** All Photos, delete with a 30-day trash, Frame Status line. Also two loose ends from sending: a retry after a lost reply stores the Photo twice (send an upload key so the Worker recognises the retry), and an upload that fails partway leaves its Crops in R2, invisible to the Frame (clean them up). *Completes the family side.*

### Loose ends from 6, 8 and 9

19. **Deploy the backend** (from 6). Follow "First deploy" in [backend/README.md](backend/README.md): create the R2 bucket, set `FRAME_KEY` and `FAMILY_PASSWORD`, deploy. Skip if this has already happened; the repo has no record of it. *Needed by 20 and by 13 on the real Frame.*

20. **Check the Upload Page on a real phone** (from 9). The hand checks at the end of [backend/README.md](backend/README.md): a sideways Photo, a HEIC, a 48 MP Photo, pinching a Crop box, and the page saved to the home screen.

21. **Tune the palette on the panel** (from 8). Compare prepared Crops on the real panel with their previews and adjust the palette colours in `backend/public/js/prepare.js`. *Photos already sent keep their old dithering, so do this before the family starts sending.*

## Phase 4: Frame on real hardware

11. ✅ **Drawing a Photo.** Draw a ready-to-draw Crop plus the Caption Strip (name, Caption, notices) in both Orientations. *First visible end-to-end result.*

12. ✅ **Buttons and deep sleep.** Wake from deep sleep on any of the three keys (see SPECS.md). Short press vs 5 s hold. The answer to a press is the panel's flicker plus the LED, and presses during a redraw are ignored (see PRODUCT.md). Keep the Slideshow's state and the Orientation across sleep. Buttons redraw at night too: the Schedule's `mayRedraw` only limits automatic redraws. *Connects the logic from Phase 2 to the hardware.*

13. **Wi-Fi, check-in and Local Stock.** Connect, check in, download Crops into flash, keep about 50, remove deleted ones, and keep working from the Local Stock when offline. Remember the Orientation and the Back history across sleep and power loss. Get the time (NTP or the check-in) and convert it to German local time, summer time included, before passing it to the Schedule's `planWake`, which works in local seconds. The Slideshow's state already survives sleep (`Slideshow::save` into 6 KB of RTC memory, enough for roughly 700 Photos; beyond that it starts afresh), but not power loss, so save it to flash too. Keep the last check and last change times the Schedule needs as well. Add the timer wake-up for `planWake`: so far only the keys wake the Frame. Replace the sample Photos in `src/main.cpp`. Only sync the Slideshow with the server's full Photo list: a sync with just the Local Stock would treat every missing Photo as deleted. *Makes the Frame self-running.*

14. **Power source detection.** Tell mains from battery via the battery voltage pin, switch to the battery schedule, and show the low-battery icon. *Uses the schedule from todo 5.*

## Phase 5: Remote care

15. **Setup Mode.** Hotspot with a Wi-Fi form. Entered by holding ⟳ for 5 s (already recognised as `Press::Hold`, but it does nothing yet), or automatically after about 1 h without Wi-Fi, while the Slideshow continues. Caption Strip notice with QR code. *Lets a visitor fix the Wi-Fi.*

16. **Firmware updates over Wi-Fi.** Nightly check, install into the second slot, roll back if the new version doesn't boot and reach the server. The Schedule sleeps from 22:00 to 07:00, so the nightly check needs its own wake-up added to `planWake`. *Must work before the Frame is handed over.*

## Phase 6: Handover

17. **Case.** 3D-printed case that stands in both Orientations, buttons on one edge with ◀ ▶ ⟳ labels, room for the battery if it fits, and a light hole for the board's LED, which shows that a press was noticed.

18. **Flashing and handover checklist.** Per-Frame secret key, the grandparents' Wi-Fi, a final test of every button, the Upload Page link sent to the family.

## Later

- **Settings page in the Upload Page.** Let the family change the Slideshow interval, check interval and quiet hours. For now these are fixed values on the server.
- **Face-aware default Crops.** A better starting position for the two Crops on upload.
- **Silence alert.** Email or push notification to the family when the Frame hasn't checked in for 24 h.
- **Tilt switch.** Optional hardware to detect the Orientation automatically.
