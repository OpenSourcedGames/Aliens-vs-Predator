"""Generate a synthetic AVPSTART scene and a GameCube replay for Dolphin."""

import argparse
from pathlib import Path
import struct


def chunk(tag, payload):
    return tag + struct.pack("<I", 12 + len(payload)) + payload


def pad(buttons=0, y=128, connected=True, c_x=128, c_y=128, x=128):
    return struct.pack("<H6B", buttons | ((1 << 14) if connected else 0), 0, 0, x, y, c_x, c_y)


def write_movie(profile, samples, widescreen, cpu, progressive=True):
    # Dolphin matches the movie's six-byte game ID against boot.dol.
    count = len(samples) // len(pad())
    header = bytearray(256)
    struct.pack_into("<4s6s3BQQ", header, 0, b"DTM\x1a", b"ID-boo", 1, 1, 0, count, count)
    header[81:84] = b"D3D"
    header[137] = 1  # Save config
    header[140] = int(progressive)
    header[141] = 1  # DSP HLE
    header[143] = cpu
    header[144] = 1  # CPU access to EFB
    header[162] = int(widescreen)
    header[163] = 49  # US locale
    struct.pack_into("<Q", header, 237, 10**12)
    (profile / "camera.dtm").write_bytes(header + samples)


def prepare(profile, widescreen, cpu):
    root = profile / "sd" / "apps" / "avp-gold" / "data" / "avp_rifs"
    root.mkdir(parents=True, exist_ok=True)
    panel = (0, -3, 4, 0, -3, -4, 0, 3, -4, 0, 3, 4)
    shape = chunk(b"REBSHAPE", chunk(b"SHPRAWVT", struct.pack("<12i", *panel)) +
                  chunk(b"SHPPOLYS", struct.pack("<9i", 0, 0, 0, 0, 0, 1, 2, 3, -1)))
    start = struct.pack("<14i", -10, 0, 0, 0, 0, -65536, 0, 65536, 0, 65536, 0, 0, 0, 0)
    environment = chunk(b"REBENVDT", chunk(b"SPECLOBJ", chunk(b"AVPSTART", start)))
    (root / "genshd1.rif").write_bytes(chunk(b"REBINFF2", shape + environment))
    samples = (pad() * 50 + pad(y=202) * 25 + pad(connected=False) * 25 +
               pad() * 65 + pad(y=202) * 25 + pad() * 20 + pad(buttons=1) * 120)
    write_movie(profile, samples, widescreen, cpu)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--widescreen", action="store_true")
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    args = parser.parse_args()
    prepare(args.profile, args.widescreen, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu])
