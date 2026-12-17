"""Replay Predator movement through a low two-module passage."""

import argparse
from pathlib import Path
import re
import struct

from dolphin_camera import pad, write_movie
from dolphin_collision import chunk, room


def prepare(profile, cpu):
    data = profile / "sd" / "apps" / "avp-gold" / "data"
    (data / "avp_rifs").mkdir(parents=True, exist_ok=True)
    (data / "wii-level-menu").touch()
    rooms = room(17, 41, -4000, 0, 53, False) + room(53, 99, 0, 6500, 17, True, tunnel=True)
    start = struct.pack("<14i", -2600, -1500, 0, 0, 0, -65536, 0, 65536, 0, 65536, 0, 0, 0, 0)
    environment = chunk(b"REBENVDT", chunk(b"SPECLOBJ", chunk(b"AVPSTART", start)))
    (data / "avp_rifs" / "fall.rif").write_bytes(chunk(b"REBINFF2", rooms + environment))
    wait = pad()
    exit_button = pad(buttons=1) * 6
    samples = (wait * 120 + pad(buttons=1 << 9) * 6 + wait * 45 + pad(buttons=1 << 1) * 6 +
               wait * 100 + pad(y=202) * 80 + pad(y=202, buttons=1 << 3) * 30 +
               pad(y=202) * 30 + wait * 70 + pad(buttons=1 << 4) * 6 +
               wait * 75 + exit_button + wait * 45 + exit_button + wait * 120)
    write_movie(profile, samples, False, cpu)


def check(profile):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    patterns = (
        r"AVP fase: Predator 1 fall, modo Predator",
        r"AVP fisica: apoio em -\d+, modulo 17",
        r"AVP colisao: contato [23] em \(-4\d\d,-\d+,0\)",
        r"AVP postura: agachado em X=-4\d\d, olhos -1309",
        r"AVP modulo: 17 -> 53",
        r"AVP postura: sem espaco em X=\d+, olhos -1309",
        r"AVP postura: em pe em X=2\d\d\d, olhos -2098",
        r"AVP fisica: salto em -\d+",
        r"AVP fisica: apoio em -\d+, modulo 53",
        r"AVP: malhas liberadas, 0 bytes residentes",
        r"AVP seletor: saiu",
    )
    if "AVP arma:" in log or "AVP combate:" in log:
        raise SystemExit("Predator preview activated the Marine's equipment")
    for pattern in patterns:
        match = re.search(pattern, log)
        if match is None:
            raise SystemExit(f"Missing or unordered Predator movement event: {pattern}")
        log = log[match.end():]
    print("Predator locomotion OK: collision, crouch, module crossing, jump and landing")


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
