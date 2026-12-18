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
- Battery voltage: reads on A0 / GPIO1. Set A5 / GPIO6 high to enable the measurement and wait about 10 ms. Voltage = `raw / 4096 * 7.16`.
- Seeed claims about 3 months per charge with default settings. They publish no deep-sleep current figure.
- Our battery: 2000 mAh 3.7 V LiPo. It's a backup only, and may be left out if too large for the case.

## Software

- **The USB port disappears in deep sleep.** To upload firmware, press the reset button first: the Frame then stays awake for about 35 s while it redraws. To keep it awake for longer, hold B (BOOT) on the XIAO, press and release R, then let go of B; press R afterwards to start the Frame. The serial monitor has to reconnect after each wake-up, and while it is open no upload can use the port.

- **Uploading the filesystem:** use `python3 tools/upload_data.py`, not `pio run -t uploadfs`. The 12 MB LittleFS image is mostly blank, and the chip takes so long to write the blank parts that the connection times out, even with `--no-stub`. The script erases the partition, writes only the parts with data and verifies the result (about 30 s). Firmware uploads work normally.

- **Seeed_GFX** (https://github.com/Seeed-Studio/Seeed_GFX): currently used. It has no JPEG decoding and no built-in dithering. The example `examples/ePaper/reTerminal_SDcard_Bitmap/reTerminal_E1002_SDcard_Color6/dither.{h,cpp}` converts RGB888 to the E6 palette with Floyd-Steinberg, Atkinson, Jarvis or Bayer dithering.
- **Seeed_GFX2** (https://github.com/Seeed-Studio/Seeed_GFX2): the successor, and where new features go. It lists the 7.3" Spectra 6 panel.
- **SenseCraft Seeedash** (https://wiki.seeedstudio.com/EE04_with_hmi/): Seeed's no-code firmware with a Gallery slideshow. Useful only as a reference for dithering quality (see ADR 0001).
