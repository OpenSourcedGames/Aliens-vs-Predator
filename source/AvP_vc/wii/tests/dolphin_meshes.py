"""Generate a synthetic RIF with three meshes, four objects, and two textures."""

import argparse
from pathlib import Path
import struct


def chunk(tag, payload):
    return tag + struct.pack("<I", 12 + len(payload)) + payload


def mesh(shape_id, half_width, texture, copies=1):
    w = half_width
    header = bytes(20) + struct.pack("<i", shape_id) + bytes(44)
    positions = struct.pack("<12i", -w, -4, 0, w, -4, 0, w, 4, 0, -w, 4, 0)
    polygon = struct.pack("<9i", 7 if texture else 0, 0, 0, 0, 0, 1, 2, 3, -1)
    data = chunk(b"SHPHEAD1", header) + chunk(b"SHPRAWVT", positions) + chunk(b"SHPPOLYS", polygon * copies)
    if not texture:
        return chunk(b"REBSHAPE", data)
    uv = struct.pack("<II8f", 1, 4, 0, 0, 0, 0, 0, 0, 0, 0)
    names = struct.pack("<I", 1) + texture.encode("ascii") + b"\0"
    return chunk(b"REBSHAPE", data + chunk(b"SHPUVCRD", uv) + chunk(b"SHPTEXFN", names))


def instance(index, shape_id, x, z):
    header = bytes(20) + struct.pack("<3i4f3i", x, 0, z, 0, 0, 0, 1, index, 0, shape_id)
    return chunk(b"RBOBJECT", chunk(b"OBJHEAD1", header + b"obj\0"))


def bmp(r, g, b):
    return (struct.pack("<2sIHHI", b"BM", 58, 0, 0, 54) +
            struct.pack("<IiiHHIIiiII", 40, 1, 1, 1, 24, 0, 4, 0, 0, 0, 0) +
            bytes((b, g, r, 0)))


def prepare(sd, mixed, lists=False):
    root = sd / "apps" / "avp-gold" / "data"
    (root / "avp_rifs").mkdir(parents=True, exist_ok=True)
    (root / "textures").mkdir(exist_ok=True)
    (root / "textures" / "green.bmp").write_bytes(bmp(32, 192, 64))
    (root / "textures" / "rose.bmp").write_bytes(bmp(224, 48, 96))
    copies = 20 if lists else 1
    scene = (instance(100, 41, -5, 1) + mesh(55, 3, "textures/rose.bmp", copies) +
             instance(101, 55, 5, 0) + mesh(41, 4, "textures/green.bmp", copies) +
             instance(102, 41, -5, 0))
    if mixed:
        scene += mesh(88, 2, None, copies) + instance(104, 88, 0, 1)
    scene += mesh(99, 2, "Textures\\GREEN.BMP", copies) + instance(103, 99, -5, -1)
    (root / "avp_rifs" / "genshd1.rif").write_bytes(chunk(b"REBINFF2", scene))


def check(log_path, mixed, lists=False):
    log = log_path.read_text(encoding="utf-8", errors="replace")
    instances = 5 if mixed else 4
    expected = [
        f"AVP GX: 2 texturas, {120 if lists else 6} triangulos com textura, {instances} lotes",
        f"AVP GX: {instances} instancias; pixels 32,192,64 e 224,48,96",
    ]
    if mixed:
        expected += ["estado por quadro, 3 modos, 2 texturas, 4 vetores, 5 matrizes, 1 cores",
                     "pixel central 240,156,64"]
    else:
        expected.append("estado por quadro, 1 modos, 2 texturas, 3 vetores, 4 matrizes, 0 cores")
    if lists:
        expected.append(f"AVP GX: {instances} listas reutilizadas")
    for line in expected:
        if line not in log:
            raise SystemExit(f"GX result missing: {line}")
    print("GX mesh and state checks OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sd", type=Path)
    parser.add_argument("--mixed", action="store_true", help="insert a solid batch between batches using the same texture")
    parser.add_argument("--lists", action="store_true", help="expand the geometry to exercise cached GX display lists")
    parser.add_argument("--check", action="store_true", help="check the log in the parent Dolphin profile")
    args = parser.parse_args()
    if args.check:
        check(args.sd.parent / "Logs" / "dolphin.log", args.mixed, args.lists)
    else:
        prepare(args.sd, args.mixed, args.lists)
