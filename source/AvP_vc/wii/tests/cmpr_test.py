"""Check GX block layout and qualify the converter's fallback decisions."""

from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from convert_cmpr import decode_monochrome_bmp, encode_texture


class CmprTests(unittest.TestCase):
    def test_tile_order_and_padding(self):
        image = Image.new("RGB", (9, 9))
        for rectangle, color in (
            ((0, 0, 4, 4), "red"), ((4, 0, 8, 4), "lime"),
            ((0, 4, 4, 8), "blue"), ((4, 4, 8, 8), "white"),
            ((8, 0, 9, 9), "yellow"), ((0, 8, 8, 9), "cyan"),
        ):
            image.paste(color, rectangle)
        data, rms, peak = encode_texture(image)
        self.assertEqual((rms, peak), (0, 0))
        self.assertEqual(len(data), 64 + 4 * 32)
        self.assertEqual(struct.unpack_from(">IIIII", data), (0x0020AF30, 1, 12, 20, 0))
        self.assertEqual(struct.unpack_from(">HHII", data, 20), (9, 9, 14, 64))
        words = [struct.unpack_from(">HHI", data, i) for i in range(64, len(data), 8)]
        expected = [0xF800, 0x07E0, 0x001F, 0xFFFF] + [0xFFE0] * 4 + [0x07FF] * 4 + [0xFFE0] * 4
        self.assertEqual(words, [(color, color, 0) for color in expected])

    def test_endpoint_and_interpolation_selectors(self):
        image = Image.new("RGB", (4, 4))
        row = [(255, 0, 0), (0, 0, 255), (159, 0, 95), (95, 0, 159)]
        image.putdata(row * 4)
        data, rms, peak = encode_texture(image)
        self.assertEqual((rms, peak), (0, 0))
        self.assertEqual(struct.unpack_from(">HHI", data, 64), (0xF800, 0x001F, 0x1B1B1B1B))

    def test_rejects_alpha_and_excessive_error(self):
        with self.assertRaisesRegex(ValueError, "opaque"):
            encode_texture(Image.new("RGBA", (4, 4), (255, 255, 255, 128)))
        image = Image.new("RGB", (4, 4))
        image.putdata([(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)] * 4)
        with self.assertRaisesRegex(ValueError, "color error"):
            encode_texture(image)

    def test_two_color_indexed_bmp_preserves_texels(self):
        for bits, row in ((4, b"\0\x11\0\0"), (8, b"\0\0\1\1")):
            with self.subTest(bits=bits), TemporaryDirectory() as directory:
                source = Path(directory) / "edge.bmp"
                header = struct.pack("<2sIHHI", b"BM", 62 + len(row), 0, 0, 62)
                dib = struct.pack("<IiiHHIIiiII", 40, 4, 1, 1, bits, 0, len(row), 0, 0, 2, 0)
                source.write_bytes(header + dib + b"\0\0\0\0\xff\xff\xff\0" + row)
                with Image.open(source) as image:
                    decoded = decode_monochrome_bmp(source, image).convert("RGB")
                    self.assertEqual([decoded.getpixel((x, 0)) for x in range(4)],
                                     [(0, 0, 0)] * 2 + [(255, 255, 255)] * 2)


if __name__ == "__main__":
    unittest.main()
