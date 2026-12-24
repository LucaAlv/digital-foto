# Digitales Foto

## Set up a new Frame board

Run the commands from this repository with PlatformIO (`pio`), Python 3, and `uv` installed.

1. If you don't already have a `settings.ini`, copy [settings.example.ini](settings.example.ini) to `settings.ini`. Check that it has the intended Wi-Fi name and password, the photo server URL, and as `frame_key` the `key` of this Frame's entry in the Worker's `FRAMES` list (see [Frames](backend/README.md#frames)). Git ignores `settings.ini`.
2. Connect the board by USB and close any serial monitor. To enter bootloader mode, hold **B (BOOT)** on the XIAO, press and release **R (RESET)**, then release **B**.
3. If the board still needs the Frame firmware, upload it with `pio run -e ee04_spectra6 -t upload`. Enter bootloader mode again before the next step if the board restarted.
4. **Flash the settings on every new board**, even if it already has the firmware. This writes the server address and credentials from `settings.ini` into the board's settings partition.

   ```sh
   python3 tools/flash_settings.py
   ```

5. Press **R** if the board hasn't restarted. Open **Alle Fotos** on the Upload Page and look for a recent check-in under **Der Rahmen hat sich … gemeldet**. Give the Frame a couple of minutes to download and display its first Photo. If the album is empty, send a test Photo and press **R** to check in again.

Use the Frame's Setup Mode to change Wi-Fi later. See [the software notes](SPECS.md#software) for flash layout and Setup Mode details.
