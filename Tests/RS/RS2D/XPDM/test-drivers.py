"""Exercise offline driver comparisons without Windows, 7-Zip or driver binaries.
Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
from contextlib import redirect_stdout
from io import BytesIO, StringIO
from pathlib import Path
import runpy
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import MagicMock, patch

root = Path(__file__).resolve().parents[4]
tool = runpy.run_path(str(root / "Scripts/check-rs-win2000-drivers"))
floppy = tool["media"]["floppy"]
references = tool["references"]
installed = tool["installed"]
check = tool["check"]


class DriverTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.driver = Path(tmp.name) / "driver.hdm"
        self.game = Path(tmp.name) / "game.hdm"
        self.rs = {"RS2D.DLL": b"display", "RS2D.SYS": b"miniport"}
        self.np = {"NPDISP.DLL": b"np", "NPDISPM.SYS": b"npM"}
        self.driver.write_bytes(floppy(self.rs))
        self.game.write_bytes(floppy({"GLIDE2X.DLL": b"glide", "RSGTA2.EXE": b"launcher"}))
        self.paths = ["WINNT/system32/rs2d.DLL", "winnt/SYSTEM32/Drivers/RS2D.SYS",
                      "Games/GTa2/gta2.exe", "Games/GTA2/glide2x.dll", "Games/GTA2/RSGTA2.EXE"]

    def test_directory(self):
        expected = references(self.driver, self.game)
        paths = self.paths + ["OLD/RS2D.DLL", "WINNT/system32/GLIDE2X.DLL"]
        self.assertEqual(list(installed(expected, paths)),
                         list(zip(self.paths[:2] + self.paths[3:], (b"display", b"miniport", b"glide", b"launcher"))))
        for n in range(len(self.paths)):
            with self.assertRaises(ValueError):
                list(installed(expected, paths[:n] + paths[n+1:]))
            with self.assertRaises(ValueError):
                list(installed(expected, paths + [paths[n].swapcase()]))

    def test_media(self):
        self.driver.write_bytes(floppy(self.np))
        self.assertEqual(references(self.driver, None),
                         {"WINNT/system32/NPDISP.DLL": b"np", "WINNT/system32/drivers/NPDISPM.SYS": b"npM"})
        with self.assertRaises(ValueError):
            references(self.driver, self.driver)
        for contents in ({"RS2D.SYS": b"1"}, {**self.rs, **self.np}, {**self.rs, "RS2D.SYS": {"A": b"x"}}):
            self.driver.write_bytes(floppy(contents))
            with self.assertRaises(ValueError):
                references(self.driver, None)
        with self.driver.open("ab") as f:
            f.write(b"x")
        with self.assertRaises(ValueError):
            references(self.driver, None)

    def test_content(self):
        expected = references(self.driver, None)
        listing = "".join("Path = " + name + "\n" for name in self.paths).encode()

        def compare(first, status=0):
            def extract(args, **kwargs):
                self.assertIn("-so", args)
                self.assertIn("-spd", args)
                self.assertIn(args[-1], self.paths[:2])
                proc = MagicMock()
                proc.__enter__.return_value = proc
                proc.stdout = BytesIO(first if args[-1] == self.paths[0] else b"miniport")
                proc.wait.return_value = status
                return proc

            with patch("subprocess.check_output", return_value=listing), \
                    patch("subprocess.Popen", side_effect=extract), redirect_stdout(StringIO()):
                check("volume", "7zz", expected)

        compare(b"display")
        for data in (b"", b"displa", b"Display", b"display!"):
            with self.assertRaisesRegex(ValueError, "does not match"):
                compare(data)
        with self.assertRaisesRegex(ValueError, "does not match"):
            compare(b"display", 2)


if __name__ == "__main__":
    unittest.main()
