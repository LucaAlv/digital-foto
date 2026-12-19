"""Builds the firmware and publishes it for the Frame's nightly update:
python3 tools/publish_firmware.py

At the next 3:00 at night the Frame installs whatever was published last, if it
runs anything else. So to undo a release, check out the older commit and publish
that. A version that failed its trial on three nights is not tried again.

Needs `npx wrangler login` in backend/, as for a deploy. With --local it goes to
the bucket of `wrangler dev` instead.
"""
import argparse
import hashlib
import json
import pathlib
import subprocess
import sys
import tempfile
from upload_data import PLATFORMIO, ROOT, partition

BUCKET = "digital-foto-photos"  # as in backend/wrangler.jsonc
IMAGE = ROOT / ".pio/build/ee04_spectra6/firmware.bin"


def objects(image, slot_size):
    """What to put into the bucket, in this order, as (key, bytes). ValueError if
    the Frame couldn't run the image."""
    if len(image) > slot_size:
        raise ValueError(f"it has {len(image)} bytes, but a slot only {slot_size}")
    # The image header, then the app description, whose SHA-256 of firmware.elf
    # is what the Frame calls its version.
    version = image[176:208]
    if image[:1] != b"\xe9" or image[32:36] != bytes.fromhex("3254cdab") or not any(version):
        raise ValueError("it isn't a firmware image")
    if hashlib.sha256(image[:-32]).digest() != image[-32:]:
        raise ValueError("it is damaged")
    current = {"version": version.hex(), "size": len(image)}
    return [
        (f"firmware/{version.hex()}.bin", image),
        ("firmware/current.json", json.dumps(current).encode()),
    ]


def main():
    parser = argparse.ArgumentParser(description="Publishes the firmware for the Frame's nightly update.")
    parser.add_argument("--local", action="store_true", help="for `wrangler dev` instead of the real server")
    where = "--local" if parser.parse_args().local else "--remote"

    try:
        subprocess.run([str(PLATFORMIO / "penv/bin/pio"), "run"], cwd=ROOT, check=True)
    except subprocess.CalledProcessError:
        sys.exit("The build failed; nothing was published")
    _, slot_size = partition((ROOT / "partitions.csv").read_text(), "app0")
    try:
        uploads = objects(IMAGE.read_bytes(), slot_size)
    except ValueError as error:
        sys.exit(f"This firmware can't be published: {error}")

    with tempfile.TemporaryDirectory() as folder:
        path = pathlib.Path(folder) / "upload"
        for key, data in uploads:
            path.write_bytes(data)
            try:
                subprocess.run(["npx", "wrangler", "r2", "object", "put", f"{BUCKET}/{key}",
                                "--file", str(path), where],
                               cwd=ROOT / "backend", check=True)
            except (subprocess.CalledProcessError, FileNotFoundError):
                sys.exit("Uploading failed; the Frame keeps to the version published before")
    print(f"Published {uploads[0][0]}. The Frame looks for it at 3:00 at night.")


if __name__ == "__main__":
    main()
