"""python3 -m unittest discover tools"""
import csv
import io
import pathlib
import tempfile
import unittest
from unittest import mock
import flash_settings
from flash_settings import nvs_csv, read_settings, settings_path
from upload_data import ROOT

GOOD = """
[frame]
wifi_name = Oma & Opa
wifi_password = geheim123
server = https://foto.example.workers.dev
frame_key = 0123abcd
"""


def rows(text):
    return list(csv.reader(io.StringIO(nvs_csv(read_settings(text)))))


class FlashSettings(unittest.TestCase):
    def test_every_setting_is_a_text_in_the_frame_namespace(self):
        self.assertEqual(rows(GOOD), [
            ["key", "type", "encoding", "value"],
            ["frame", "namespace", "", ""],
            ["wifi_name", "data", "string", "Oma & Opa"],
            ["wifi_password", "data", "string", "geheim123"],
            ["server", "data", "string", "https://foto.example.workers.dev"],
            ["frame_key", "data", "string", "0123abcd"],
        ])

    def test_special_characters_in_a_password_survive(self):
        for password in ['a,b"c', "100%sicher;#1", "Grüße=ok"]:
            with self.subTest(password):
                text = GOOD.replace("geheim123", password)
                self.assertEqual(rows(text)[3][3], password)

    def test_a_missing_or_empty_value_is_refused_by_name(self):
        for line in ["wifi_password = geheim123\n", "frame_key = 0123abcd\n"]:
            name = line.split()[0]
            for text in [GOOD.replace(line, ""), GOOD.replace(line, f"{name} =\n")]:
                with self.subTest(text), self.assertRaisesRegex(ValueError, name):
                    read_settings(text)

    def test_a_file_without_the_section_is_refused(self):
        with self.assertRaises(ValueError):
            read_settings("")

    def test_http_works_for_a_laptop(self):
        text = GOOD.replace("https://foto.example.workers.dev", "http://192.168.1.20:8787/")
        self.assertEqual(read_settings(text)["server"], "http://192.168.1.20:8787")

    def test_a_bad_address_is_refused(self):
        for address in ["foto.example.workers.dev", "ftp://foto.example", "https://",
                        "https://foto.example/api", "http://192.168.1.20:port"]:
            with self.subTest(address), self.assertRaisesRegex(ValueError, "server"):
                read_settings(GOOD.replace("https://foto.example.workers.dev", address))


class SettingsPath(unittest.TestCase):
    def test_without_an_argument_it_is_settings_ini(self):
        self.assertEqual(settings_path([]), ROOT / "settings.ini")

    def test_each_frame_can_have_a_file_of_its_own(self):
        self.assertEqual(settings_path(["settings-sued.ini"]), pathlib.Path("settings-sued.ini"))

    def test_more_than_one_file_is_refused(self):
        with self.assertRaises(SystemExit):
            settings_path(["settings-nord.ini", "settings-sued.ini"])

    def test_the_file_named_is_the_one_flashed(self):
        # Otherwise a Frame would silently get another Frame's key.
        built = []

        def generator(command, **_):
            built.append(pathlib.Path(command[-3]).read_text(encoding="utf-8"))

        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder) / "settings-sued.ini"
            path.write_text(GOOD.replace("0123abcd", "key-of-sued"), encoding="utf-8")
            with mock.patch("sys.argv", ["flash_settings.py", str(path)]), \
                    mock.patch("subprocess.run", generator), \
                    mock.patch("builtins.print"), \
                    mock.patch.object(flash_settings, "wait_for_port", return_value="port"), \
                    mock.patch.object(flash_settings, "esptool") as esptool:
                flash_settings.main()

        self.assertEqual(len(built), 1)
        self.assertIn("frame_key,data,string,key-of-sued", built[0])
        esptool.assert_called_once()


if __name__ == "__main__":
    unittest.main()
