"""Generate two adjacent RIF modules and a replay for gravity, walking, and jumping."""

import argparse
from pathlib import Path
import re
import struct

from dolphin_camera import chunk, pad, write_movie


def room(index, shape_id, low, high, destination, has_wall, tunnel=False):
    positions = (low, 0, -5000, high, 0, -5000, high, 0, 5000, low, 0, 5000)
    normals = (0, -1, 0)
    polygons = (0, 0, 0, 0, 0, 1, 2, 3, -1)
    if has_wall:
        positions += (high, -4000, -5000, high, -4000, 5000, high, 0, 5000, high, 0, -5000)
        normals += (-1, 0, 0)
        polygons += (0, 1, 0, 0, 4, 5, 6, 7, -1)
    if tunnel:
        first = len(positions) // 3
        normal = len(normals) // 3
        positions += (0, -4000, -5000, 0, -4000, 5000, 0, -1600, 5000, 0, -1600, -5000,
                      1600, -1600, 5000, 1600, -1600, -5000)
        normals += (-1, 0, 0, 0, 1, 0)
        polygons += (0, normal, 0, 0, first, first + 1, first + 2, first + 3, -1,
                     0, normal + 1, 0, 0, first + 3, first + 2, first + 4, first + 5, -1)
    header = struct.pack("<20x i 12x 6i 8x", shape_id, high, low, 0, -4000, 5000, -5000)
    children = chunk(b"SHPHEAD1", header)
    children += chunk(b"SHPRAWVT", struct.pack(f"<{len(positions)}i", *positions))
    children += chunk(b"SHPPOLYS", struct.pack(f"<{len(polygons)}i", *polygons))
    children += chunk(b"SHPPNORM", struct.pack(f"<{len(normals)}f", *normals))
    shape = chunk(b"REBSHAPE", children)
    fields = struct.pack("<20x3i4f3i", 0, 0, 0, 0, 0, 0, 1, index, 0, shape_id)
    links = chunk(b"VMDARRAY", struct.pack("<5i", 1, destination, 0, 0, 0))
    module = chunk(b"RBOBJECT", chunk(b"OBJHEAD1", fields + b"ROOM\0") +
                   chunk(b"MODULEDT", links))
    return module + shape


def prepare(profile, cpu, crouch):
    root = profile / "sd" / "apps" / "avp-gold" / "data" / "avp_rifs"
    root.mkdir(parents=True, exist_ok=True)
    rooms = room(17, 41, -4000, 0, 53, False) + room(53, 99, 0, 4000, 17, True, tunnel=crouch)
    start = struct.pack("<14i", -2600, -1500, 0, 0, 0, -65536, 0, 65536, 0, 65536, 0, 0, 0, 0)
    environment = chunk(b"REBENVDT", chunk(b"SPECLOBJ", chunk(b"AVPSTART", start)))
    (root / "genshd1.rif").write_bytes(chunk(b"REBINFF2", rooms + environment))
    if crouch:
        samples = (pad() * 100 + pad(y=202) * 64 + pad(buttons=1 << 3, y=202) * 10 +
                   pad() * 10 + pad(buttons=1 << 4) * 4 + pad() * 50 +
                   pad(y=202) * 54 + pad() * 30 + pad(buttons=1) * 120)
    else:
        samples = (pad() * 100 + pad(y=202) * 80 + pad() * 20 +
                   pad(buttons=1 << 4) * 20 + pad() * 150 + pad(buttons=1) * 120)
    write_movie(profile, samples, False, cpu)


def check_crouch(profile):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    expected = (
        (r"AVP colisao: contato [23] em \((-\d+),-\d+,0\)", -490, -450),
        (r"AVP postura: agachado em X=(-\d+), olhos -1200", -490, -450),
        (r"AVP modulo: 17 -> (53)", 53, 53),
        (r"AVP postura: sem espaco em X=(\d+), olhos -1200", 450, 1300),
        (r"AVP colisao: contato [45] em \(\d+,(-\d+),0\)", -400, -380),
        (r"AVP postura: em pe em X=(\d+), olhos -1950", 2051, 2300),
        (r"AVP: malhas liberadas, (0) bytes residentes", 0, 0),
    )
    for pattern, low, high in expected:
        match = re.search(pattern, log)
        if match is None or not low <= int(match[1]) <= high:
            raise SystemExit(f"Crouch replay event missing or out of range: {pattern} ({low} to {high})")
        log = log[match.end():]
    print("Crouch replay OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    test = parser.add_mutually_exclusive_group()
    test.add_argument("--crouch", action="store_true", help="generate a replay through a low passage")
    test.add_argument("--check-crouch", action="store_true", help="check the log of the low passage replay")
    args = parser.parse_args()
    if args.check_crouch:
        check_crouch(args.profile)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.crouch)
