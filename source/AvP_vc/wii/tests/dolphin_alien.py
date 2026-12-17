"""Replay combat against an Alien spawned by an AVPGENER record."""

import argparse
from pathlib import Path
import struct

from dolphin_camera import pad, write_movie
from dolphin_door import prepare as prepare_door
from dolphin_hierarchy import section
from dolphin_meshes import bmp, chunk


def spawn(name, x, flags, kind=1):
    data = struct.pack("<3i4I", x, -4, 0, 3072, kind, flags, 0)
    return chunk(b"AVPGENER", data + name + bytes(4 - len(name) % 4))


def track(sequence, sub, duration, *keys):
    return (struct.pack("<4I", len(keys), sequence, sub, duration) +
            b"".join(struct.pack("<4f3i2I", 0, 0, 0, 1, 0, y, 0, phase, flags)
                     for y, phase, flags in keys))


def model():
    stand = track(2, 0, 1000, (-1050, 0, 0))
    run = track(0, 0, 400, (-1050, 0, 0), (-1100, 32768, 0))
    swipe = track(2, 2, 500, (-1050, 0, 0), (-1080, 32768, 2), (-1050, 65534, 0))
    body = section(b"body", sequences=chunk(b"OBANALLS", struct.pack("<I", 3) + stand + run + swipe))
    hierarchy = chunk(b"OBJCHIER", chunk(b"OBHIERNM", b"alien\0\0\0") + body)
    points = struct.pack("<12i", -400, -1050, 0, 400, -1050, 0, 400, 1050, 0, -400, 1050, 0)
    polygon = struct.pack("<9i", 7, 0, 0, 0, 0, 1, 2, 3, -1)
    shape = chunk(b"REBSHAPE", chunk(b"SHPHEAD1", struct.pack("<20x i 44x", 121)) +
                  chunk(b"SHPRAWVT", points) + chunk(b"SHPPOLYS", polygon) +
                  chunk(b"SHPUVCRD", struct.pack("<II8f", 1, 4, *([0] * 8))) +
                  chunk(b"SHPTEXFN", struct.pack("<I", 1) + b"textures/alien_test.bmp\0"))
    header = struct.pack("<20x3i4f3i", 0, 0, 0, 0, 0, 0, 1, 126, 0, 121)
    return chunk(b"REBINFF2", hierarchy + shape + chunk(b"RBOBJECT", chunk(b"OBJHEAD1", header + b"body\0")))


def prepare(profile, cpu, death):
    spawns = spawn(b"Scout", 2400, 0) + spawn(b"Dormant", -1200, 0x80000000) + spawn(b"Other", 2000, 0, 2)
    prepare_door(profile, cpu, pause=False, audio=None, virtual_objects=spawns)
    data = profile / "sd" / "apps" / "avp-gold" / "data"
    (data / "avp_huds").mkdir(exist_ok=True)
    (data / "avp_huds" / "hnpcalien.rif").write_bytes(model())
    (data / "textures").mkdir(exist_ok=True)
    (data / "textures" / "alien_test.bmp").write_bytes(bmp(211, 29, 104))
    trigger = pad(buttons=1 << 11)
    interact = pad(buttons=1 << 1)
    samples = pad() * 100 + trigger * 4 + pad() * 60 + interact * 4
    if death:
        samples += pad() * 1450 + interact * 4 + pad() * 115 + trigger * 4 + pad() * 60
    else:
        samples += pad() * 205 + trigger * 4 + pad() * 90
    write_movie(profile, samples + pad(buttons=1) * 120, False, cpu)


def check(profile, death):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    events = [
        "AVP alien: hnpcalien.rif solto, 1 formas, 1 hierarquias",
        "AVP alien: 1 ativos, 2 registros, impacto 16384 de 32768",
        "AVP combate: rajada 4, 4 bloqueados, 95 cartuchos",
        "AVP interacao: painel panel ligado, porta door",
        "AVP alien: Scout persegue",
        "AVP alien: Scout ataque",
        "AVP alien: pixel em ataque 211,29,104",
        "AVP alien: Scout atingiu Marine, saude 97, armadura 17",
    ]
    if death:
        events += ["AVP vida: morreu no modulo 17", "AVP alien: 1 restaurados",
                   "AVP vida: reinicio em (-2600,-1500,0), modulo 17, saude 100, armadura 20",
                   "AVP combate: rajada 4, 4 bloqueados, 95 cartuchos"]
    else:
        events += ["AVP alien: Scout levou tiro, saude 21", "AVP alien: Scout levou tiro, saude 12",
                   "AVP alien: Scout levou tiro, saude 3", "AVP alien: Scout levou tiro, saude 0",
                   "AVP alien: Scout morreu", "AVP combate: rajada 4, 0 bloqueados, 91 cartuchos"]
    remaining = log
    for event in events:
        location = remaining.find(event)
        if location < 0:
            raise SystemExit(f"Alien replay event missing or out of order: {event}")
        remaining = remaining[location + len(event):]
    if "Dormant " in log or "Scout atingiu Marine" in remaining or "AVP: malhas liberadas, 0 bytes residentes" not in remaining:
        raise SystemExit("Alien runtime state did not match the replay")
    print("Alien encounter OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--death", action="store_true", help="wait for the Alien to kill the Marine and restart")
    parser.add_argument("--check", action="store_true", help="check the replay log")
    args = parser.parse_args()
    if args.check:
        check(args.profile, args.death)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.death)
