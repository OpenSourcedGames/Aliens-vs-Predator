"""Play the combat replay with a synthetic weapon from the MarineWeapons library."""

import argparse
from pathlib import Path
import re
import struct

from dolphin_combat import check as check_combat, prepare as prepare_combat
from dolphin_camera import pad
from dolphin_hierarchy import section
from dolphin_meshes import bmp, chunk


def frame(x, y, z, time=0):
    return struct.pack("<4f3i2I", 0, 0, 0, 1, x, y, z, time, 0)


def sequence(subnumber, duration, *frames):
    return struct.pack("<4I", len(frames), 10, subnumber, duration) + b"".join(frames)


def weapon_rif():
    stationary = sequence(0, 1000, frame(1550, -390, 2800))
    reload = sequence(1, 1000, frame(1550, -140, 2800), frame(1550, -390, 2800, 65534))
    fire = sequence(2, 140, frame(1850, -390, 2800), frame(1550, -390, 2800, 65534))
    camera = section(b"Camera Root", sequences=chunk(b"OBANALLS", struct.pack("<I", 1) +
                                                     sequence(0, 1000, frame(1200, -600, 2000))))
    gun = section(b"Gun", camera, chunk(b"OBANALLS", struct.pack("<I", 3) + stationary + reload + fire))
    model = chunk(b"OBJCHIER", chunk(b"OBHIERNM", b"Pulse Rifle\0") + gun)
    positions = struct.pack("<12i", -90, -85, 0, 90, -85, 0, 90, 85, 0, -90, 85, 0)
    polygon = struct.pack("<9i", 7, 0, 0, 0, 0, 1, 2, 3, -1)
    shape = chunk(b"REBSHAPE", chunk(b"SHPHEAD1", struct.pack("<20x i 44x", 77)) +
                  chunk(b"SHPRAWVT", positions) + chunk(b"SHPPOLYS", polygon) +
                  chunk(b"SHPUVCRD", struct.pack("<II8f", 1, 4, *([0] * 8))) +
                  chunk(b"SHPTEXFN", struct.pack("<I", 1) + b"textures/gun.bmp\0"))
    header = struct.pack("<20x3i4f3i", 0, 0, 0, 0, 0, 0, 1, 25, 0, 77)
    obj = chunk(b"RBOBJECT", chunk(b"OBJHEAD1", header + b"Gun\0"))
    return chunk(b"REBINFF2", model + obj + shape)


def prepare(profile, cpu, archive):
    prepare_combat(profile, cpu, tail=pad(c_x=210) * 45 + pad() * 12)
    root = profile / "sd" / "apps" / "avp-gold" / "data"
    weapon = weapon_rif()
    if archive:
        archive_dir = root / "fastfile"
        archive_dir.mkdir(exist_ok=True)
        name = b"avp_huds\\marwep.rif\0"
        directory = struct.pack("<2I", 0, len(weapon)) + name + bytes(-len(name) % 4)
        header = struct.pack("<4s4I", b"RFFL", 0, 1, len(directory), len(weapon))
        (archive_dir / "marine.ffl").write_bytes(header + directory + weapon)
        (archive_dir / "ffinfo.txt").write_bytes(b"avp_huds;marine.ffl\r\n")
    else:
        (root / "avp_huds").mkdir(exist_ok=True)
        (root / "avp_huds" / "marwep.rif").write_bytes(weapon)
    (root / "textures").mkdir(exist_ok=True)
    (root / "textures" / "gun.bmp").write_bytes(bmp(223, 71, 32))


def check(profile, archive):
    check_combat(profile)
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    events = (
        rf"AVP arma: marwep.rif {'FastFile' if archive else 'solto'}, 1 formas, 1 hierarquias",
        r"AVP arma: Pulse Rifle na camera, 1 partes, 64 bytes de posicoes",
        r"AVP HUD: saude 100, armadura 20, municao 99/4, recarga 0, pixel 12,24,36, arma 223,71,32",
        r"AVP arma: sequencia 2",
        r"AVP HUD: saude 100, armadura 20, municao 98/4, recarga 0, pixel 240,240,240, arma (?!223,71,32)",
        r"AVP arma: sequencia 1",
        r"AVP HUD: saude 100, armadura 20, municao 0/4, recarga 1",
        r"AVP HUD: saude 100, armadura 20, municao 99/3, recarga 0",
        r"AVP arma: pixel ao virar 223,71,32",
    )
    for event in events:
        match = re.search(event, log)
        if match is None:
            raise SystemExit(f"HUD event missing or out of order: {event}")
        log = log[match.end():]
    print("Marine weapon and HUD replay OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--archive", action="store_true", help="put the weapon model in a FastFile")
    parser.add_argument("--check", action="store_true", help="check the replay log")
    args = parser.parse_args()
    if args.check:
        check(args.profile, args.archive)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.archive)
