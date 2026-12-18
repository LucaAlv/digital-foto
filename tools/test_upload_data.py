"""python3 -m unittest discover tools"""
import unittest
from upload_data import partition, used_parts

BLOCK = 4096
BLANK = b"\xff" * BLOCK
DATA = b"photo".ljust(BLOCK, b"\xff")


class UsedParts(unittest.TestCase):
    def test_a_blank_image_has_no_used_parts(self):
        self.assertEqual(used_parts(BLANK * 5), [])

    def test_only_the_blocks_with_data_are_used(self):
        image = DATA + BLANK * 100 + DATA * 2 + BLANK * 100
        self.assertEqual(used_parts(image), [(0, DATA), (101 * BLOCK, DATA * 2)])

    def test_a_short_gap_does_not_split_a_part(self):
        image = DATA + BLANK * 3 + DATA
        self.assertEqual(used_parts(image), [(0, image)])


class Partition(unittest.TestCase):
    def test_offset_and_size_come_from_the_partition_table(self):
        table = (
            "# Name,   Type, SubType,  Offset,   Size\n"
            "app1,     app,  ota_1,    0x210000, 0x200000\n"
            "spiffs,   data, spiffs,   0x410000, 0xBE0000\n"
        )
        self.assertEqual(partition(table, "spiffs"), (0x410000, 0xBE0000))


if __name__ == "__main__":
    unittest.main()
