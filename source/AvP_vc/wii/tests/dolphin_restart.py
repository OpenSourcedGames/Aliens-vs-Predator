"""Exercise RIF damage volumes and a full in-place restart on Wii."""

import argparse
from pathlib import Path
import re
import struct

from dolphin_camera import chunk, pad, write_movie
from dolphin_combat import prepare_scene
from dolphin_door import event_time


def volume(name, limits, flags, rate):
    padded_name = name + bytes(4 - len(name) % 4)
    properties = bytes(16) + padded_name + struct.pack("<4I", len(name), 0, 0, 0)
    strategy = struct.pack("<5I6i3I", 0, 0, 77, 0, 0, *limits, flags, rate, 0)
    return chunk(b"VIOBJECT", chunk(b"AVPSTRAT", strategy) + chunk(b"VOBJPROP", properties))


def prepare(profile, cpu, instant):
    inactive = volume(b"inactive", (-4000, -4000, -1000, -2000, 1000, 1000), 0, 0)
    lethal = volume(b"hazard", (1200, -50, -1000, 6500, 100, 1000), 3 if instant else 1, 0 if instant else 160)
    prepare_scene(profile, cpu, inactive + lethal)
    shoot = pad(buttons=1 << 11)
    operate = pad(buttons=1 << 1)
    samples = (pad() * 100 + shoot * 4 + pad() * 60 + operate * 4 + pad() * 160 +
               pad(y=202) * 125 + pad(buttons=(1 << 11) | (1 << 3), y=202) * 80 +
               operate * 4 + pad() * 100 + shoot * 4 + pad() * 60 +
               operate * 4 + pad() * 160 + pad(buttons=1) * 120)
    write_movie(profile, samples, False, cpu)


def check(profile, instant):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    events = (
        "AVP dano: 2 volumes, 0 omitidos",
        "AVP combate: near destruido",
        "AVP combate: rajada 4, 1 bloqueados, 95 cartuchos",
        "AVP interacao: painel panel ligado, porta door",
        "AVP interacao: porta door aberta",
        "AVP modulo: 17 -> 53",
        "AVP dano: volume 1, saude " + ("0" if instant else "97"),
        "AVP vida: morreu no modulo 53",
        "AVP vida: tela 240,240,240 sobre 12,24,36",
        "AVP interacao: 1 portas e 1 paineis restaurados",
        "AVP combate: restaurado, 99 cartuchos, 4 carregadores",
        "AVP vida: reinicio em (-2600,-1500,0), modulo 17, saude 100, armadura 20",
        "AVP fisica: apoio em",
        "AVP combate: near destruido",
        "AVP combate: rajada 4, 1 bloqueados, 95 cartuchos",
        "AVP interacao: painel panel ligado, porta door",
        "AVP interacao: porta door aberta",
        "AVP: malhas liberadas, 0 bytes residentes",
    )
    remaining = log
    for event in events:
        location = remaining.find(event)
        if location < 0:
            raise SystemExit(f"Restart event missing or out of order: {event}")
        remaining = remaining[location + len(event):]
    stamp = r"(?m)^(\d+):(\d+):(\d+)[^\n]*"
    entered = re.search(stamp + "AVP dano: volume 1,", log)
    dead = re.search(stamp + "AVP vida: morreu", log)
    reset = re.search(stamp + "AVP vida: reinicio", log)
    elapsed = (event_time(dead) - event_time(entered)) % 3600000
    if not (elapsed <= 8 if instant else 530 <= elapsed <= 615):
        raise SystemExit(f"Unexpected time inside the hazard: {elapsed} ms")
    frozen = log[dead.end():reset.start()]
    if "AVP postura:" in frozen or "AVP combate: rajada" in frozen or "AVP interacao: porta door" in frozen:
        raise SystemExit("Gameplay continued while the death screen was active")
    if "AVP dano: volume 0" in log or log.count("AVP vida: morreu") != 1:
        raise SystemExit("Unexpected damage from the inactive volume or repeated death")
    print(f"Restart replay OK ({elapsed} ms in damage volume)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--instant", action="store_true", help="use the original zero-rate instant death rule")
    parser.add_argument("--check", action="store_true", help="check the log after the replay")
    args = parser.parse_args()
    if args.check:
        check(args.profile, args.instant)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.instant)
