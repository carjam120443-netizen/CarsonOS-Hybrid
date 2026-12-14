import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import carsondisk


class CarsonDiskTests(unittest.TestCase):
    def test_formats_regular_image_as_fat32(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "vm-disk.img"
            image.write_bytes(bytes(40 * 1024 * 1024))
            result = carsondisk.format_image(image, confirmed=True)
            with image.open("rb") as stream:
                boot = stream.read(512)
                stream.seek(512)
                fsinfo = stream.read(512)
                stream.seek(32 * 512)
                fat = stream.read(512)
            self.assertEqual(boot[510:512], b"\x55\xAA")
            self.assertEqual(boot[82:87], b"FAT32")
            self.assertEqual(fsinfo[0:4], b"RRaA")
            self.assertEqual(int.from_bytes(fat[8:12], "little"), 0x0FFFFFFF)
            self.assertGreaterEqual(result["clusters"], 65525)

    def test_requires_explicit_confirmation(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "vm-disk.img"
            original = bytes(40 * 1024 * 1024)
            image.write_bytes(original)
            with self.assertRaises(carsondisk.CarsonDiskError):
                carsondisk.format_image(image)
            self.assertEqual(image.read_bytes(), original)

    def test_rejects_small_image(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "small.img"
            image.write_bytes(bytes(8 * 1024 * 1024))
            with self.assertRaises(carsondisk.CarsonDiskError):
                carsondisk.format_image(image, confirmed=True)

    def test_create_never_overwrites_existing_file(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "existing.img"
            image.write_bytes(b"keep")
            with self.assertRaises(carsondisk.CarsonDiskError):
                carsondisk.create_image(image, 64)
            self.assertEqual(image.read_bytes(), b"keep")


if __name__ == "__main__":
    unittest.main()
