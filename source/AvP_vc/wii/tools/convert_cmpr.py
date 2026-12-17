"""Convert extracted opaque textures to single-image Wii CMPR TPLs."""

import argparse
from itertools import combinations
from math import sqrt
from pathlib import Path
import struct

from PIL import Image


def rgb565(rgb):
    red, green, blue = rgb
    return ((red * 31 + 127) // 255 << 11
            | (green * 63 + 127) // 255 << 5
            | (blue * 31 + 127) // 255)


def unpack565(value):
    red, green, blue = value >> 11, (value >> 5) & 63, value & 31
    return (red << 3 | red >> 2, green << 2 | green >> 4, blue << 3 | blue >> 2)


def distance_squared(color, candidate):
    red, green, blue = color
    cr, cg, cb = candidate
    return (red - cr) ** 2 + (green - cg) ** 2 + (blue - cb) ** 2


def encode_block(block):
    decoded = {value: unpack565(value) for value in dict.fromkeys(map(rgb565, block))}
    if len(decoded) == 1:
        value = next(iter(decoded))
        return struct.pack(">HHI", value, value, 0), [decoded[value]] * 16

    a, b = max(combinations(decoded, 2), key=lambda pair: distance_squared(decoded[pair[0]], decoded[pair[1]]))
    high, low = max(a, b), min(a, b)
    first, second = decoded[high], decoded[low]
    palette = (
        first, second,
        tuple((5 * x + 3 * y) >> 3 for x, y in zip(first, second)),
        tuple((3 * x + 5 * y) >> 3 for x, y in zip(first, second)),
    )
    selectors = 0
    approximation = []
    for pixel in block:
        index = min(range(4), key=lambda i: distance_squared(pixel, palette[i]))
        selectors = (selectors << 2) | index
        approximation.append(palette[index])
    return struct.pack(">HHI", high, low, selectors), approximation


def encode_texture(image, max_rms=12.0, max_peak=56):
    width, height = image.size
    if not (1 <= width <= 512 and 1 <= height <= 512):
        raise ValueError("texture dimensions must be between 1 and 512")
    rgba = image.convert("RGBA")
    if rgba.getextrema()[3] != (255, 255):
        raise ValueError("CMPR conversion requires an opaque texture")
    rgb = rgba.convert("RGB")
    pixels = rgb.load()
    data = bytearray()
    squared_error = 0
    peak_error = 0
    for tile_y in range(0, height, 8):
        for tile_x in range(0, width, 8):
            for dy, dx in ((0, 0), (0, 4), (4, 0), (4, 4)):
                x, y = tile_x + dx, tile_y + dy
                block = [pixels[min(x + col, width - 1), min(y + row, height - 1)]
                         for row in range(4) for col in range(4)]
                encoded, approximation = encode_block(block)
                data.extend(encoded)
                for index, (original, reconstructed) in enumerate(zip(block, approximation)):
                    if x + index % 4 < width and y + index // 4 < height:
                        errors = [abs(a - b) for a, b in zip(original, reconstructed)]
                        squared_error += sum(error * error for error in errors)
                        peak_error = max(peak_error, *errors)
    rms = sqrt(squared_error / (3 * width * height))
    if rms > max_rms or peak_error > max_peak:
        raise ValueError(f"color error RMS {rms:.2f}, peak {peak_error} exceeds limits {max_rms:g}/{max_peak}")

    descriptor = struct.pack(">HHIIIIIIfBBBB", height, width, 14, 64, 0, 0, 0, 0, 0.0, 0, 0, 0, 0)
    header = struct.pack(">IIIII", 0x0020AF30, 1, 12, 20, 0)
    return (header + descriptor).ljust(64, b"\0") + data, rms, peak_error


def decode_monochrome_bmp(source, image):
    # Pillow identifies a two-color black/white palette as mode 1, even for
    # a BMP that stores the palette index in each 4- or 8-bit texel.
    if image.format != "BMP" or image.mode != "1":
        return image
    with source.open("rb") as stream:
        header = stream.read(34)
        if len(header) < 26:
            raise ValueError("truncated BMP header")
        offset, dib = struct.unpack_from("<II", header, 10)
        core = dib == 12
        bits, = struct.unpack_from("<H", header, 24 if core else 28)
        if bits == 1:
            return image
        if bits not in (4, 8) or (not core and (len(header) < 34 or any(header[30:34]))):
            raise ValueError("unsupported black and white BMP layout")
        width, height = image.size
        if not (1 <= width <= 512 and 1 <= height <= 512):
            raise ValueError("texture dimensions must be between 1 and 512")
        stride = (width * bits + 31) // 32 * 4
        orientation = 1 if not core and struct.unpack_from("<i", header, 22)[0] < 0 else -1
        stream.seek(offset)
        pixels = stream.read(stride * height)
    raw_mode = "P;4" if bits == 4 else "P"
    decoded = Image.frombytes("P", image.size, pixels, "raw", raw_mode, stride, orientation)
    if decoded.getextrema()[1] > 1:
        raise ValueError("BMP index outside the two-color palette")
    decoded.putpalette([0, 0, 0, 255, 255, 255])
    return decoded


def convert_file(source, target, max_rms, max_peak):
    with Image.open(source) as image:
        data, rms, peak = encode_texture(decode_monochrome_bmp(source, image), max_rms, max_peak)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    print(f"{target}: {len(data) - 64} GX bytes, RMS {rms:.2f}, peak {peak}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="root of the extracted textures, preserving their data paths")
    parser.add_argument("output", type=Path, help="destination wii-textures directory")
    parser.add_argument("--max-rms", type=float, default=12)
    parser.add_argument("--max-peak", type=int, default=56)
    args = parser.parse_args()
    if not args.source.is_dir():
        parser.error("source must be a directory")
    if not 0 <= args.max_rms <= 255 or not 0 <= args.max_peak <= 255:
        parser.error("error limits must be in the interval 0 through 255")

    converted = skipped = 0
    for source in sorted(args.source.rglob("*")):
        if source.suffix.lower() not in (".bmp", ".ppm", ".pnm") or not source.is_file():
            continue
        relative = source.relative_to(args.source)
        target = args.output / relative.parent / (relative.name + ".tpl")
        try:
            convert_file(source, target, args.max_rms, args.max_peak)
        except ValueError as exc:
            print(f"{relative}: skipped ({exc})")
            skipped += 1
        else:
            converted += 1
    print(f"Converted {converted}, skipped {skipped}")


if __name__ == "__main__":
    main()
