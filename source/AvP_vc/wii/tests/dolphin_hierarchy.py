"""Generate a RIF with nested model sections and a placed hierarchy."""

import argparse
from pathlib import Path
import struct

from dolphin_camera import chunk, pad, write_movie


def section(name, children=b"", sequences=b""):
    data = struct.pack("<I", 0) + name + bytes(4 - len(name) % 4)
    return chunk(b"OBJCHIER", chunk(b"OBJHIERD", data) + children + sequences)


def quad(shape_id):
    header = struct.pack("<20x i 44x", shape_id)
    points = struct.pack("<12i", -140, -120, 0, 140, -120, 0, 140, 120, 0, -140, 120, 0)
    polygon = struct.pack("<9i", 0, 0, 0, 0, 0, 1, 2, 3, -1)
    return chunk(b"REBSHAPE", chunk(b"SHPHEAD1", header) + chunk(b"SHPRAWVT", points) + chunk(b"SHPPOLYS", polygon))


def prepare(profile, cpu):
    root = profile / "sd" / "apps" / "avp-gold" / "data" / "avp_rifs"
    root.mkdir(parents=True, exist_ok=True)
    frames = (struct.pack("<5I", 1, 2, 4, 1, 800) +
              struct.pack("<4f3i2I", 0, 0, 0, 1, -400, 0, 0, 0, 0x07000002) +
              struct.pack("<4f3i2I", 0, 0, 0, 1, 400, 0, 0, 32768, 0))
    pivot = struct.pack("<5I4f3i2I", 1, 1, 4, 1, 800, 0, 0, 0, 1, 400, 0, 0, 0, 0)
    tree = section(b"root", section(b"", section(b"arm"), chunk(b"OBANALLS", pivot)) + section(b"missing"),
                   chunk(b"OBANALLS", frames))
    model = chunk(b"OBJCHIER", tree + chunk(b"OBHIERNM", b"Test rig\0\0\0\0"))
    placed = (b"dropship\0\0\0\0" + struct.pack("<i3i4f3I", 0, -1200, 2400, 0, 0, 0, 0, 1, 70, 19, 0))
    env = chunk(b"REBENVDT", chunk(b"SPECLOBJ", chunk(b"PLACHIER", chunk(b"PLACHIDT", placed))))
    for index, name, position in ((100, b"root", -400), (101, b"arm", 0)):
        header = struct.pack("<20x3i4f3i", position, 0, 0, 0, 0, 0, 1, index, 0, 41)
        model += chunk(b"RBOBJECT", chunk(b"OBJHEAD1", header + name + b"\0"))
    (root / "genshd1.rif").write_bytes(chunk(b"REBINFF2", model + quad(41) + env))
    write_movie(profile, pad() * 240 + pad(buttons=1) * 120, False, cpu)


def check(profile):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    for expected in ("AVP hierarquia: 1 modelos, 4 secoes, 2 sequencias, 3 quadros, 1 instancias externas",
                     "AVP hierarquia: 2 referencias resolvidas, 1 ausentes, 0 ambiguas, 1 sem objeto",
                     "2 triangulos; pixel central 240,156,64",
                     "AVP modelo: 2 partes desenhadas, 800 ms, ciclo 1, 64 bytes de posicoes",
                     "AVP modelo: saida da animacao",
                     "AVP: malhas liberadas, 0 bytes residentes"):
        if expected not in log:
            raise SystemExit(f"Hierarchy result missing: {expected}")
    for event, color in (("metade", "12,24,36"), ("repeticao", "240,156,64")):
        line = next((line for line in log.splitlines() if f"AVP modelo: {event} fase " in line), "")
        if f"pixel central {color}" not in line:
            raise SystemExit(f"Hierarchy {event} did not display the expected pixel: {line}")
    print("Hierarchy load, animation and shared vertex array OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--check", action="store_true", help="check the replay log")
    args = parser.parse_args()
    if args.check:
        check(args.profile)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu])
