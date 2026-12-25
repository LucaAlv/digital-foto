# Hardware Specs

Reference for the hardware. Collected 2026-12-18 from Seeed's wiki, product pages and the Seeed_GFX source.

## Kit

- **Seeed Studio XIAO ePaper DIY Kit 7.3"** (bought at openelab.de): EE04 driver board, 7.3" Spectra 6 panel, 2.4 GHz FPC antenna. No battery included.
- Product page: https://openelab.io/de/products/seeed-studio-xiao-epaper-7-3-inch-diy-kit
- EE04 wiki: https://wiki.seeedstudio.com/epaper_ee04/

## Microcontroller: XIAO ESP32-S3 Plus

| | |
|---|---|
| Flash | 16 MB |
| PSRAM | 8 MB OPI |
| PlatformIO board | `seeed-xiao-esp32-s3-plus` (variant `XIAO_ESP32S3_Plus`) |
| Partition table | the board file defaults to `default_8MB.csv`, so set a 16 MB table explicitly |
| Memory type | `qio_opi` |

The Sense board id (`seeed-xiao-esp32-s3-sense`) builds, but it uses only 8 MB of flash and the wrong pin variant.

## Display: 7.3" Spectra 6 (E6)

| | |
|---|---|
| Resolution | 800 × 480 |
| Colours | 6: black, white, red, yellow, blue, green |
| Connector | 50-pin FPC |
| Seeed_GFX combo | `BOARD_SCREEN_COMBO 509`, ED2208 driver, `EPD_COLOR_DEPTH 4`, `USE_COLORFULL_EPAPER` |
| Pixel format | 4 bits per pixel, 2 pixels per byte |
| Colour codes | `0x0` white, `0x2` green, `0x6` red, `0xB` yellow, `0xD` blue, `0xF` black |
| Frame size | 800 × 480 / 2 = **192,000 bytes** |
| Full refresh | about 12–15 s (Seeed); users measured over 20 s; slower in the cold. **Ours: `epaper.update()` takes 34.5 s** (wake, sending the buffer, refresh, sleep; measured 2026-12-18 at room temperature) |
| Partial refresh | not supported (forcing it makes the whites drift blue) |

### How the inks look

Tuned on our panel on 2026-12-19 for the dithering in `backend/public/js/prepare.js`. Eyes adapt to the panel, so its own white counts as 255 and its black as 0:

| Ink | sRGB |
|---|---|
| White | 255, 255, 255 |
| Green | 37, 139, 94 |
| Red | 222, 0, 0 |
| Yellow | 255, 253, 0 |
| Blue | 0, 92, 212 |
| Black | 0, 0, 0 |

- **Where they come from:** phone photos in daylight of the six plain inks and of 100 dithered patches whose mixture is known. The two agree to within about 25 of 255, and these are the averages. Seeed's own dither palette is much too vivid, above all its green.
- **Mixing gamma 1.9:** dots are averaged as `(value / 255) ^ 1.9`. Averaging sRGB numbers (1) came out too bright in the photos, averaging light (2.2) too dark. Between 1.3, 1.6 and 1.9 the difference is small; 1.9 was chosen by eye, with 1.3 looking too red in the dark areas.
- **Dithering error below 0:** kept down to -255 (`clamp` in `prepare.js`). Cut off at 0, dark greys turn green and vivid pinks pale. Compared on the panel on 2026-12-20 with -64, which gives duller grass; -255 was chosen by eye, although a dark area right below a vivid green one then starts too dark, for about 25 rows, and stays faintly green to about row 60.
- The mixing gamma was chosen before that change and not compared again since (todo 22).
- **Out of reach:** no mix of the inks gives vivid turquoise or pink. Turquoise comes out as plain blue, magenta as plain red.
- To try other values on the panel: `tools/palette_chart/`.

## Buttons (EE04)

| Key | GPIO | XIAO pin |
|---|---|---|
| KEY1 | GPIO2 | D1 |
| KEY2 | GPIO3 | D2 |
| KEY3 | GPIO5 | D4 |

There is also a reset button. All three keys are RTC GPIOs (GPIO0–21), so they can wake the ESP32-S3 from deep sleep through ext1, with the internal pull-ups kept on (`src/keys.cpp`). Seeed doesn't document this; tested by hand on our board on 2026-12-18. A redraw starts about 0.5 s after the key wakes the Frame.

The XIAO's own LED is on GPIO21 (`LED_BUILTIN`) and lights when the pin is low.

## Power

- LiPo connector: JST 2.0 mm, 3.7 V. Charging IC on board (charges over USB-C). Power switch on board.
- **Check the battery's polarity** against the board's markings before connecting. JST batteries are sold wired both ways.
- Battery voltage: reads on A0 / GPIO1, through a divider that halves it. Set A5 / GPIO6 high to enable the measurement and wait about 10 ms. The firmware uses `analogReadMilliVolts(1) * 2`. Not `BAT_VOLT_PIN`: in the board's variant that is GPIO10, the panel's DC pin.
- Seeed claims about 3 months per charge with default settings. They publish no deep-sleep current figure.
- Our battery: 2000 mAh 3.7 V LiPo. It's a backup only, and may be left out if too large for the case.
- The board's green LED, seen on ours: steady while charging, off when full, blinking without a battery.

### Mains or battery

The pin sees only the battery, never the USB power, and a battery on the charger has the same voltage as a full one off it. But load pulls the voltage down only when the battery has to supply it. So the Frame compares the voltage at rest with the voltage while a hotspot is on (`src/battery.cpp`, judged in `power_source`).

Measured on our board and battery at room temperature, 23 to 25 December 2026. Averages of five measurements, each at rest and 0.5 s and 2 s after the hotspot came on:

| | At rest | Drop with the hotspot on |
|---|---|---|
| Laptop, charging | 4.01–4.13 V | −3.4 to 2.2 mV |
| Charger, battery nearly empty to nearly full | 3.58–4.17 V | −1.8 to 2.4 mV |
| Charger, battery full | 4.13 V | −2.0 to −1.3 mV |
| Charger, no battery | jumps between 2.6 and 4.2 V | anything; samples differ by 880 mV and more |
| Battery only, full | 4.11 V | 10.1 to 14.8 mV |
| Battery only, running down to 3.35 V | 4.11–3.35 V | 12.8 to 26.4 mV |

A single measurement isn't enough: on mains it reached 9 mV, on battery it went down to 9 mV. The noise on mains lasts longer than 40 ms, so the samples have to be spread out. Two cores of busy CPU instead of the hotspot pull the voltage down by only 5 mV, which is too little.

The Frame's own reading takes about 3 s: 8 samples at rest, 8 with the hotspot on, 8 at rest, 100 ms apart. Tried on the board: −2.2 to −0.5 mV on mains (54 readings), 11.4 to 14.1 mV on battery (27), also right after a redraw.

| Judgement | When |
|---|---|
| Mains | the drop is 4 mV or less, or the samples differ by more than 200 mV (no battery) |
| Battery | the drop is 8.5 mV or more, and going from mains to battery takes two such readings in a row |
| As before | in between; mains after a power-on or reset |
| Low | on battery with 3.55 V or less at rest. Stays until the mains are back, or until a power-on or reset |

- **Low:** the run-down with the hotspot and both cores busy took 23 h to 3.3 V under load, and a quarter of that was left at 3.55 V. The Frame rests longer between readings and so reads a little higher: about a fifth. A redraw pulled the voltage down by up to 35 mV and still worked at 3.35 V.
- **A different battery** needs new measurements. One with less internal resistance drops less and could pass for mains. Cold and age make the drop larger.
- **When it reads:** at every wake-up before the Wi-Fi, but after the redraw if a key woke it. Not after a crash, which the load may have caused, and not while Setup Mode's hotspot is on.

To test by hand, `-D TEST_BATTERY_LOW` in `PLATFORMIO_BUILD_FLAGS` makes every battery count as low. Never publish such a version.

## Software

- **The USB port disappears in deep sleep**, and the Frame sleeps nearly all the time. A reset doesn't keep it awake for long either: often it only checks in. So before anything that writes to the flash, hold B (BOOT) on the XIAO, press and release R, then let go of B; press R afterwards to start the Frame. The serial monitor has to reconnect after each wake-up, and while it is open no upload can use the port.

- **Settings:** the Wi-Fi, the server's address and the Frame's secret key are not in the firmware. Copy `settings.example.ini` to `settings.ini` (git ignores it), fill it in and run `python3 tools/flash_settings.py`, or keep one file per Frame, such as `settings-nord.ini`, and pass it: `python3 tools/flash_settings.py settings-nord.ini`. It replaces only the `nvs` partition (namespace `frame`). Needs [uv](https://docs.astral.sh/uv/). For `wrangler dev` the address can be `http://` and the laptop's. Without settings the Frame behaves as if it were offline.

- **Flash layout** (`partitions.csv`): `nvs` holds the settings, `app0` and `app1` one firmware each, `spiffs` a LittleFS with everything the Frame keeps. A blank LittleFS partition is formatted at the first start.

| Path | What |
|---|---|
| `/state` | Slideshow, Back history, Orientation, the Photo on the panel, last check and last change, Schedule values and time zone (`frame_state`) |
| `/update` | when the Frame last looked for new firmware, and which version it tried how often (`firmware_update`) |
| `/setup` | whether Setup Mode runs, its hotspot's password, whether its notice is on the panel, and since when the Wi-Fi is gone (`setup_mode`) |
| `/power` | mains or battery, whether the battery is low, and whether its icon is on the panel (`power_source`) |
| `/photos/<id>/` | a stocked Photo: `landscape.bin`, `portrait.bin` and `info` (version, name, Caption) |
| `/photos/<id>.part/`, `/photos/<id>.old/` | a download under way, a Photo being deleted or replaced; after a power cut a replacement is finished at the next start, and anything else left over is deleted at the next check |

  30 Photos and one download take about 2,980 of the 3,040 blocks, so there is no room for other files. Before each check-in the Frame deletes anything else it finds in its flash, such as the sample Photos that earlier firmware needed.

- **Firmware updates:** `python3 tools/publish_firmware.py` builds the firmware and publishes it. After 3:00 at night the Frame installs it into the other slot, if it runs anything else, and restarts. So a build flashed over USB is replaced that night if another one is published.

  The new version is then on trial. It must read the flash, check in and ask for the next update. If it can't after three attempts, or if it crashes, hangs for 10 minutes or loses power before that, the old version starts again. The Frame tries a version on three nights at most; to try once more, publish another build. After the trial there is no way back except publishing another version, and the trial doesn't cover drawing or the keys, so try a build on a Frame at hand first.

  - New firmware must be able to read the `/state` of the old one, or it fails its trial.
  - The Arduino core approves a new version by itself before `setup()`, unless `verifyRollbackLater()` in `src/update.cpp` says no.
  - Waking from deep sleep doesn't go through the bootloader's choice of version. So the Frame restarts after installing, and ends the trial before it sleeps.

  To test by hand, set `PLATFORMIO_BUILD_FLAGS` for `pio run` or the publish script. `-D TEST_LOOK_ON_RESET` looks for an update after every press of R; as the clock is wrong at that moment, it looks again a second later, so a version that fails uses up two tries. `-D TEST_TRIAL_CRASH` and `-D TEST_TRIAL_HANG` make a version that fails its trial. Never leave such a version published.

- **Setup Mode:** the hotspot is `Bilderrahmen` (WPA2) with a new random password for every session, shown on the panel and on Serial. Every address leads to the form at `http://192.168.4.1`.

  - New Wi-Fi details go into the `nvs` partition as one entry, `wifi`, next to the flashed ones, and win over them. Running `flash_settings.py` again removes them.
  - The Frame never talks to the server while the hotspot is on, as there isn't enough memory for both. So there are no check-ins and no updates in Setup Mode, and new details are proven with the hotspot off for a moment. While a phone is on the hotspot, the Frame doesn't look for the old Wi-Fi either.
  - A session that started because the Wi-Fi was gone ends on battery. To find out, the Frame switches the hotspot off for several seconds every 5 min, unless a phone is on it.
  - It starts only after a new version's trial. If the Frame crashes in Setup Mode, it sleeps once before opening the hotspot again; a second crash ends the session.
  - The form, the notice and the QR panel can be looked at without a Frame: `SETUP_DUMP_DIR=<folder> pio test -e native -f "native/test_setup_form" -f "native/test_caption_strip"` writes them there as HTML and BMP.

  To test by hand, `-D TEST_SETUP_AFTER_S=120` in `PLATFORMIO_BUILD_FLAGS` makes 2 min without Wi-Fi enough. It starts with a failed check, so also set the check interval to 5 min on the Upload Page first.

- **Uploading a filesystem:** use `python3 tools/upload_data.py`, not `pio run -t uploadfs`. The 12 MB LittleFS image is mostly blank, and the chip takes so long to write the blank parts that the connection times out, even with `--no-stub`. The script erases the partition, writes only the parts with data and verifies the result (about 30 s). **It erases the Local Stock and the Frame's state**, and the Frame doesn't need it: it downloads its Photos. Firmware uploads work normally and keep both.

- **Seeed_GFX** (https://github.com/Seeed-Studio/Seeed_GFX): currently used. It has no JPEG decoding and no built-in dithering. The example `examples/ePaper/reTerminal_SDcard_Bitmap/reTerminal_E1002_SDcard_Color6/dither.{h,cpp}` converts RGB888 to the E6 palette with Floyd-Steinberg, Atkinson, Jarvis or Bayer dithering.
- **Seeed_GFX2** (https://github.com/Seeed-Studio/Seeed_GFX2): the successor, and where new features go. It lists the 7.3" Spectra 6 panel.
- **SenseCraft Seeedash** (https://wiki.seeedstudio.com/EE04_with_hmi/): Seeed's no-code firmware with a Gallery slideshow. Useful only as a reference for dithering quality (see ADR 0001).
