"""Writes the Wi-Fi, the server and the secret key to the Frame's flash:
python3 tools/flash_settings.py [settings file]

It reads settings.ini (copy settings.example.ini), or the file given, such as
settings-nord.ini when each Frame has one of its own; git ignores them all. It
replaces only the nvs partition, so the firmware, the Local Stock and the
Frame's state stay. The settings are never part of a firmware image.

Needs uv (https://docs.astral.sh/uv/) for Espressif's generator. Close the
Serial Monitor first: it blocks the port. If the Frame is asleep, its port is
gone: hold B (BOOT) on the XIAO, press and release R, let go of B.
"""
import configparser
import csv
import io
import pathlib
import subprocess
import sys
import tempfile
import urllib.parse
from upload_data import ROOT, esptool, partition, wait_for_port

NAMES = ["wifi_name", "wifi_password", "server", "frame_key"]  # as src/settings.cpp reads them
GENERATOR = "esp-idf-nvs-partition-gen==0.4.0"  # it gets to see the secrets, so no unknown version


def read_settings(text):
    """The settings in the text of settings.ini. ValueError if one is unusable."""
    parser = configparser.ConfigParser(interpolation=None)  # a password may have a %
    parser.read_string(text)
    if not parser.has_section("frame"):
        raise ValueError("there is no [frame] section")
    settings = {name: parser.get("frame", name, fallback="") for name in NAMES}
    for name, value in settings.items():
        if not value:
            raise ValueError(f"{name} is missing")
    settings["server"] = settings["server"].rstrip("/")
    try:
        address = urllib.parse.urlsplit(settings["server"])
        usable = (address.scheme in ("http", "https") and address.hostname
                  and address.netloc == settings["server"].partition("://")[2]
                  and address.port != 0)
    except ValueError:  # the port isn't a number
        usable = False
    if not usable:
        raise ValueError("server must look like https://name.example or http://192.168.1.20:8787")
    return settings


def settings_path(args):
    """The settings file named on the command line, or settings.ini."""
    if len(args) > 1:
        sys.exit("Usage: python3 tools/flash_settings.py [settings file]")
    return pathlib.Path(args[0]) if args else ROOT / "settings.ini"


def nvs_csv(settings):
    """The input of Espressif's NVS partition generator."""
    out = io.StringIO()
    writer = csv.writer(out, lineterminator="\n")
    writer.writerow(["key", "type", "encoding", "value"])
    writer.writerow(["frame", "namespace", "", ""])
    for name in NAMES:
        writer.writerow([name, "data", "string", settings[name]])
    return out.getvalue()


def main():
    path = settings_path(sys.argv[1:])
    try:
        settings = read_settings(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        sys.exit(f"There is no {path}; copy settings.example.ini and fill it in")
    except (ValueError, configparser.Error) as error:
        sys.exit(f"{path}: {error}")
    offset, size = partition((ROOT / "partitions.csv").read_text(), "nvs")

    with tempfile.TemporaryDirectory() as folder:  # holds secrets, deleted at the end
        table = pathlib.Path(folder) / "settings.csv"
        image = pathlib.Path(folder) / "nvs.bin"
        table.write_text(nvs_csv(settings), encoding="utf-8")
        try:
            subprocess.run(["uv", "run", "--no-project", "--with", GENERATOR,
                            "python", "-m", "esp_idf_nvs_partition_gen", "generate",
                            str(table), str(image), hex(size)],
                           check=True, stdout=subprocess.DEVNULL)
        except FileNotFoundError:
            sys.exit("This needs uv: https://docs.astral.sh/uv/")
        except subprocess.CalledProcessError:
            sys.exit("Could not build the image")
        try:
            esptool(wait_for_port(), "hard-reset", "write-flash", hex(offset), image)
        except subprocess.CalledProcessError:
            sys.exit("Writing failed. If the port is busy, close the Serial Monitor. "
                     "Then run this again.")
    print("Done. If the Frame does not start, press R.")


if __name__ == "__main__":
    main()
