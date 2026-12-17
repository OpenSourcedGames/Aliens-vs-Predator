"""Replay a burst, wall occlusion, and a full Pulse Rifle reload on Wii."""

import argparse
from pathlib import Path
import re
import struct

from dolphin_camera import chunk, pad, write_movie
from dolphin_door import event_time, placed, prepare as prepare_door, quad


def prop(name, index, shape, x, integrity):
    strategy = struct.pack("<13I", 0, 0, 62, 0, 0, 0, 0, 10, 0x80000000 | integrity, 0, 0, 0, 0)
    return (placed(name, index, shape, (x, -1950, 0), strategy) +
            chunk(b"REBSHAPE", quad(shape, -600, 600, 600)))


def prepare_scene(profile, cpu, virtual_objects=b""):
    prepare_door(profile, cpu, pause=False, audio=None, virtual_objects=virtual_objects)
    rif = profile / "sd" / "apps" / "avp-gold" / "data" / "avp_rifs" / "genshd1.rif"
    props = prop(b"near", 201, 121, -700, 2) + prop(b"behind", 202, 122, 1000, 1)
    rif.write_bytes(chunk(b"REBINFF2", rif.read_bytes()[12:] + props))


def prepare(profile, cpu, tail=b""):
    prepare_scene(profile, cpu)
    trigger = pad(buttons=1 << 11)
    samples = (pad() * 100 + trigger * 4 + pad() * 60 + pad(buttons=1 << 1) * 4 +
               pad() * 160 + trigger * 930 + pad() * 40 + tail + pad(buttons=1) * 120)
    write_movie(profile, samples, False, cpu)


def check(profile):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    events = (
        r"AVP combate: 2 objetos estaticos, 99 cartuchos, 4 carregadores",
        r"AVP combate: impacto em near, integridade 12",
        r"AVP combate: impacto em near, integridade 3",
        r"AVP combate: impacto em near, integridade 0",
        r"AVP combate: near destruido",
        r"AVP GX: apos destruicao, 5 lotes",
        r"AVP combate: rajada 4, 1 bloqueados, 95 cartuchos",
        r"AVP interacao: porta door aberta",
        r"AVP combate: impacto em behind, integridade 2",
        r"AVP combate: behind destruido",
        r"AVP GX: apos destruicao, 4 lotes",
        r"AVP combate: rajada 95, 93 bloqueados, 0 cartuchos",
        r"AVP combate: recarregando",
        r"AVP combate: recarga completa, 99 cartuchos, 3 carregadores",
        r"AVP combate: rajada ([1-9][0-9]*), \1 bloqueados, (\d+) cartuchos",
        r"AVP: malhas liberadas, 0 bytes residentes",
    )
    remaining = log
    for event in events:
        match = re.search(event, remaining)
        if match is None:
            raise SystemExit(f"Combat event missing or out of order: {event}")
        if len(match.groups()) == 2 and int(match[1]) + int(match[2]) != 99:
            raise SystemExit("Rounds after the reload do not match the rounds fired")
        remaining = remaining[match.end():]
    if log.count("impacto em near") != 3 or log.count("impacto em behind") != 2:
        raise SystemExit("Unexpected repeated hit on a destroyed object")
    stamp = r"(?m)^(\d+):(\d+):(\d+)[^\n]*AVP combate: "
    load = re.search(stamp + "recarregando", log)
    ready = re.search(stamp + "recarga completa", log)
    elapsed = (event_time(ready) - event_time(load)) % 3600000
    if not 980 <= elapsed <= 1050:
        raise SystemExit(f"Unexpected reload duration: {elapsed} ms")
    print(f"Combat replay OK (reload {elapsed} ms)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--check", action="store_true", help="check the log after the replay")
    args = parser.parse_args()
    if args.check:
        check(args.profile)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu])
