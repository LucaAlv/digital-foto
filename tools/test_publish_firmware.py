"""python3 -m unittest discover tools"""
import hashlib
import json
import unittest
from publish_firmware import objects

SLOT = 0x200000
VERSION = bytes(range(32))


def image(size=4096, magic=b"\xe9", description=bytes.fromhex("3254cdab"), version=VERSION):
    """An ESP32 image: a header, the app description at 32, its SHA-256 at the end."""
    body = bytearray(size - 32)
    body[0:1] = magic
    body[32:36] = description
    body[176:208] = version
    return bytes(body) + hashlib.sha256(body).digest()


class Objects(unittest.TestCase):
    def test_the_file_comes_first_and_then_what_makes_it_current(self):
        built = image()
        (file_key, file), (current_key, current) = objects(built, SLOT)
        self.assertEqual(file_key, f"firmware/{VERSION.hex()}.bin")
        self.assertEqual(file, built)
        self.assertEqual(current_key, "firmware/current.json")
        self.assertEqual(json.loads(current), {"version": VERSION.hex(), "size": 4096})

    def test_one_that_just_fits_the_slot_is_fine(self):
        self.assertEqual(len(objects(image(SLOT), SLOT)), 2)

    def test_one_too_large_for_the_slot_is_refused(self):
        with self.assertRaisesRegex(ValueError, "slot"):
            objects(image(SLOT + 16), SLOT)

    def test_anything_but_a_whole_firmware_is_refused(self):
        damaged = bytearray(image())
        damaged[1000] ^= 1
        for name, bad in {
            "empty": b"",
            "cut off": image()[:-100],
            "damaged": bytes(damaged),
            "not an image": image(magic=b"\x00"),
            "a bootloader": image(description=b"\0\0\0\0"),
            "without a version": image(version=bytes(32)),
        }.items():
            with self.subTest(name), self.assertRaises(ValueError):
                objects(bad, SLOT)


if __name__ == "__main__":
    unittest.main()
