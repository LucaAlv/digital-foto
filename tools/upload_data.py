"""Uploads data/ to the Frame's flash: python3 tools/upload_data.py

Use this instead of `pio run -t uploadfs`. That sends the whole 12 MB image,
mostly blank. Compressed, one small packet makes the chip write about 1 MB of
blank flash, which takes so long that the connection times out. This erases the
partition once, writes only the parts with data, and verifies all of it.

Close the Serial Monitor first: it blocks the port. If the Frame is asleep, its
port is gone: hold B (BOOT) on the XIAO, press and release R, let go of B.
"""
import glob
import os
import pathlib
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
PLATFORMIO = pathlib.Path.home() / ".platformio"
BLOCK = 4096
LONGEST_GAP = 8 * BLOCK  # blank blocks inside a part, to avoid many tiny parts


def used_parts(image):
    """The parts of the image with data, as (offset, bytes)."""
    parts = []
    for start in range(0, len(image), BLOCK):
        end = start + BLOCK
        if image[start:end].count(b"\xff") == BLOCK:
            continue
        if parts and start - parts[-1][1] <= LONGEST_GAP:
            parts[-1][1] = end
        else:
            parts.append([start, end])
    return [(start, image[start:end]) for start, end in parts]


def partition(table, name):
    """Offset and size of a partition in partitions.csv."""
    for line in table.splitlines():
        fields = [field.strip() for field in line.split(",")]
        if fields[0] == name:
            return int(fields[3], 0), int(fields[4], 0)
    raise ValueError(f"no partition {name}")


def wait_for_port():
    ports = glob.glob("/dev/cu.usbmodem*")
    if not ports:
        print("Waiting for the Frame: hold B, press and release R, let go of B", flush=True)
    while not ports:
        time.sleep(0.5)
        ports = glob.glob("/dev/cu.usbmodem*")
    if len(ports) > 1:  # one Frame's settings must never end up in another
        sys.exit("Several Frames are connected; unplug all but one")
    return ports[0]


def esptool(port, after, *args):
    env = dict(os.environ, PYTHONPATH=str(PLATFORMIO / "packages/tool-esptoolpy"))
    python = str(PLATFORMIO / "penv/bin/python")
    subprocess.run(
        [python, "-m", "esptool", "--chip", "esp32s3", "--port", port, "--after", after,
         *map(str, args)],
        env=env, check=True)


def main():
    subprocess.run([str(PLATFORMIO / "penv/bin/pio"), "run", "-t", "buildfs"],
                   cwd=ROOT, check=True)
    image_path = ROOT / ".pio/build/ee04_spectra6/littlefs.bin"
    image = image_path.read_bytes()
    offset, size = partition((ROOT / "partitions.csv").read_text(), "spiffs")
    if len(image) != size:
        sys.exit(f"The image has {len(image)} bytes, the partition {size}")

    with tempfile.TemporaryDirectory() as folder:
        files = []
        for start, data in used_parts(image):
            path = pathlib.Path(folder) / f"{offset + start:08x}.bin"
            path.write_bytes(data)
            files += [hex(offset + start), path]
        port = wait_for_port()
        try:
            esptool(port, "no-reset", "erase-region", hex(offset), hex(size))
            esptool(port, "no-reset", "write-flash", *files)
            esptool(port, "hard-reset", "verify-flash", hex(offset), image_path)
        except subprocess.CalledProcessError:
            sys.exit("Upload failed; the Photos on the Frame may be erased. If the port is "
                     "busy, close the Serial Monitor. Then run this again.")
    print("Done. If the Frame does not start to draw, press R.")


if __name__ == "__main__":
    main()
