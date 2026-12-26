"""Regression tests for the standalone OMWS migration tool."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "convert_save.py"


def snapshot(version, value=-2147483648):
    def integer(n):
        return struct.pack("<q" if version == 1 else "<i", n)

    def count(n):
        return struct.pack("<I", n)

    def blob(data):
        return count(len(data)) + data

    tagged = b"\x01" + integer(value)
    # Shells can be emitted out of order. Bodies follow object ID order.
    shells = (count(1) + b"\x02" + blob(b"Actor") + b"\0" + blob(b"recreate")
              + count(0) + b"\x05"
              + count(2) + b"\x04" + blob(b"fn") + integer(-1)
              + count(1) + integer(4) + b"\0")
    frame = b"\0" + integer(-1) + bytes(25) + b"\0"
    thread = (b"\x01\0" + integer(-1) + integer(1) + bytes(4)
              + integer(1) + integer(0) + count(1) + tagged + count(0)
              + count(1) + frame + count(1) + integer(0) * 4 + b"\0")
    instance = count(1) + blob(b"x") + tagged
    native = b"\0" + count(0)
    roots = count(1) + blob(b"actor") + b"\x05" + count(1)
    callbacks = count(1) + count(1) + blob(b"reset")
    return (b"headerOMWS" + count(version) + count(3) + shells + thread
            + instance + native + roots + callbacks + b"footer")


class MigrationTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.source = Path(tmp.name) / "old.dat"
        self.output = Path(tmp.name) / "new.dat"

    def convert(self, data):
        self.source.write_bytes(data)
        result = subprocess.run([sys.executable, "-B", SCRIPT, self.source, self.output],
                                capture_output=True, text=True)
        self.assertEqual(self.source.read_bytes(), data)
        return result

    def test_conversion(self):
        result = self.convert(snapshot(1))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.output.read_bytes(), snapshot(2))

    def test_invalid_input(self):
        for data in (snapshot(2), snapshot(1)[:-10], snapshot(1, 2**31), snapshot(1) * 2):
            with self.subTest(size=len(data)):
                self.assertNotEqual(self.convert(data).returncode, 0)
                self.assertFalse(self.output.exists())

    def test_no_overwrite(self):
        self.output.write_bytes(b"existing save")
        self.assertNotEqual(self.convert(snapshot(1)).returncode, 0)
        self.assertEqual(self.output.read_bytes(), b"existing save")


if __name__ == "__main__":
    unittest.main()
