"""Replay an Alien taking a side corridor around a wall."""

import argparse
from pathlib import Path
import struct

from dolphin_alien import model, spawn
from dolphin_camera import pad, write_movie
from dolphin_meshes import bmp, chunk


def room(index, rect, origin, passage=None, wall=False, grid=1):
    left, right, front, back = rect
    shape_id = 200 + index
    side = grid + 1
    points = [(left + (right - left) * x // grid, 0, front + (back - front) * z // grid)
              for z in range(side) for x in range(side)]
    normals = [0, -1, 0]
    polygons = []
    for z in range(grid):
        for x in range(grid):
            i = z * side + x
            polygons += [0, 0, 0, 0, i, i + 1, i + side + 1, i + side, -1]
    if wall:
        i = len(points)
        points += [(left, -4000, back), (left, -4000, front), (left, 0, front), (left, 0, back)]
        normals += [1, 0, 0, -1, 0, 0]
        polygons += [0, 1, 0, 0, i, i + 1, i + 2, i + 3, -1,
                     0, 2, 0, 0, i + 3, i + 2, i + 1, i, -1]
    local = [value - offset for point in points for value, offset in zip(point, origin)]
    x, y, z = origin
    shape = chunk(b"REBSHAPE",
                  chunk(b"SHPHEAD1", struct.pack("<20x i 12x 6i 8x", shape_id, right - x, left - x,
                                               -y, -4000 - y, back - z, front - z)) +
                  chunk(b"SHPRAWVT", struct.pack(f"<{len(local)}i", *local)) +
                  chunk(b"SHPPOLYS", struct.pack(f"<{len(polygons)}i", *polygons)) +
                  chunk(b"SHPPNORM", struct.pack(f"<{len(normals)}f", *normals)))
    header = struct.pack("<20x3i4f3i", *origin, 0, 0, 0, 1, index, 0, shape_id)
    route = b"" if passage is None else chunk(b"ADJMDLEP", struct.pack("<6i", 1, passage[0], 0, *passage[1]))
    obj = chunk(b"RBOBJECT", chunk(b"OBJHEAD1", header + b"ROOM\0") + chunk(b"MODULEDT", route))
    return obj + shape


def prepare(profile, cpu, grid=1):
    data = profile / "sd" / "apps" / "avp-gold" / "data"
    for name in ("avp_rifs", "avp_huds", "textures"):
        (data / name).mkdir(parents=True, exist_ok=True)
    rooms = (room(17, (-5000, 0, -3000, 3000), (-2200, 0, 0), grid=grid) +
             room(53, (0, 5000, -3000, 3000), (2200, 0, 0), (71, (2400, -4, 5400)), wall=True, grid=grid) +
             room(71, (0, 5000, 3000, 6500), (2400, 0, 4800), (83, (-2600, -4, 5400)), grid=grid) +
             room(83, (-5000, 0, 3000, 6500), (-2400, 0, 4800), (17, (-2400, -4, 1600)), grid=grid))
    start = struct.pack("<14i", -2400, -1500, 0, 0, 0, -65536, 0, 65536, 0, 65536, 0, 0, 0, 0)
    objects = chunk(b"AVPSTART", start) + spawn(b"Scout", 2400, 0)
    (data / "avp_rifs" / "genshd1.rif").write_bytes(
        chunk(b"REBINFF2", rooms + chunk(b"REBENVDT", chunk(b"SPECLOBJ", objects))))
    (data / "avp_huds" / "hnpcalien.rif").write_bytes(model())
    (data / "textures" / "alien_test.bmp").write_bytes(bmp(211, 29, 104))
    write_movie(profile, pad() * 290 + pad(buttons=1) * 120, False, cpu)


def check(profile):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    for event in ("AVP alien: Scout rota 53 -> 71", "AVP alien: Scout rota 71 -> 83",
                  "AVP alien: Scout ataque", "AVP alien: Scout atingiu Marine",
                  "AVP: malhas liberadas, 0 bytes residentes"):
        _, found, log = log.partition(event)
        if not found:
            raise SystemExit(f"Alien route event missing or out of order: {event}")
    print("Alien route OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if args.check:
        check(args.profile)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu])
