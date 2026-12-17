"""Check the PC episode order and switch between Wii previews in Dolphin."""

import argparse
from pathlib import Path
import re
import struct

from dolphin_alien_route import check as check_colony, prepare as prepare_colony
from dolphin_camera import pad, write_movie
from dolphin_collision import room
from dolphin_meshes import chunk, instance, mesh


def read_code(path):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(encoding="latin1"), flags=re.S)


def check_catalog():
    source = Path(__file__).resolve().parents[2]
    frontend = source / "3dc" / "avp" / "win95" / "Frontend"
    original = read_code(frontend / "AvP_EnvInfo.c")
    header = read_code(frontend / "AvP_EnvInfo.h")
    catalog = read_code(source / "wii" / "avp_core" / "campaign_catalog.c")
    enums = re.search(r"enum AVP_ENVIRONMENT_ID\s*\{([^}]+)", header)[1]
    environment_ids = re.findall(r"AVP_ENVIRONMENT_[A-Z0-9_]+", enums)
    filenames = re.search(r"RifNamesForEnvironments\[\]\s*=\s*\{([^}]+)", original)[1]
    if environment_ids[-1] != "AVP_ENVIRONMENT_END_OF_MULTIPACK_LIST":
        raise SystemExit("The original environment enumeration changed")
    resolved = dict(zip(environment_ids[:-1], re.findall(r'"([^"]*)"', filenames), strict=True))
    total = 0
    for name in ("Marine", "Predator", "Alien"):
        episodes = re.search(rf"{name}Episodes\[\]\s*=\s*\{{([^}}]+)", original)[1]
        episode_ids = re.findall(r"AVP_ENVIRONMENT_[A-Z0-9_]+", episodes)
        expected = [resolved[episode] for episode in episode_ids[:-1]]
        levels = re.search(rf"{name.lower()}_levels\[\]\s*=\s*\{{(.*?)\n\}};", catalog, re.S)[1]
        actual = re.findall(r'\{"([^"]+)",\s*(AVP_ENVIRONMENT_[A-Z0-9_]+)\}', levels)
        basic = int(re.search(rf"#define MAX_NO_OF_BASIC_{name.upper()}_EPISODES\s+(\d+)", header)[1])
        actual_basic = int(re.search(rf'\[AVP_CAMPAIGN_{name.upper()}\].*?,\s*(\d+)\s*\}}', catalog)[1])
        if (episode_ids[-1] != "AVP_ENVIRONMENT_END_OF_LIST"
                or actual != list(zip(expected, episode_ids[:-1])) or actual_basic != basic):
            raise SystemExit(f"Wii {name} episode catalog differs from the PC tables: {actual}")
        total += len(actual)
        print(f"{name}: {basic} basic, {len(actual) - basic} bonus")
    print(f"Verified {total} original campaign episode paths")


def prepare(profile, cpu, missing):
    if missing:
        data = profile / "sd" / "apps" / "avp-gold" / "data"
        data.mkdir(parents=True, exist_ok=True)
        (data / "empty.txt").touch()
        write_movie(profile, pad() * 160 + pad(buttons=1) * 120, False, cpu)
        return
    prepare_colony(profile, cpu)
    data = profile / "sd" / "apps" / "avp-gold" / "data"
    (data / "wii-level-menu").touch()
    (data / "wii-memory").touch()
    floor = room(17, 41, -5000, 5000, 17, False)
    start = struct.pack("<14i", -1800, -900, 700, 0, 0, -65536, 0, 65536, 0, 65536, 0, 0, 0, 0)
    (data / "avp_rifs" / "fall.rif").write_bytes(
        chunk(b"REBINFF2", floor + chunk(b"REBENVDT", chunk(b"SPECLOBJ", chunk(b"AVPSTART", start)))))
    (data / "avp_rifs" / "temple.rif").write_bytes(
        chunk(b"REBINFF2", mesh(61, 4, None) + instance(62, 61, 0, 0)))
    wait = pad() * 45
    select = pad(buttons=1 << 1) * 6
    start_button = pad(buttons=1) * 6
    right = pad(buttons=1 << 9) * 6
    down = pad(buttons=1 << 7) * 6
    up = pad(buttons=1 << 6) * 6
    samples = (pad() * 130 + select + pad() * 300 + start_button + wait +
               right + wait + select + wait + pad(y=202) * 20 + wait + start_button + wait +
               right + wait + down + wait + select + wait + up + wait + select + wait + start_button + wait +
               start_button + pad() * 120)
    write_movie(profile, samples, False, cpu)


def check(profile, missing):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    if missing:
        if "AVP: volume FAT montado, genshd1.rif ausente" not in log or "AVP: genshd1.rif solto ilegivel" in log:
            raise SystemExit("Missing Colony data was reported as an unreadable asset or unmounted media")
        print("Missing Gold data was reported correctly")
        return
    check_colony(profile)
    events = (
        "AVP fase: Marine 2 genshd1, modo Marine",
        "AVP memoria: ciclo 1 descarregada",
        "AVP fase: Predator 1 fall, modo Predator",
        "perspectiva 4:3 em (-1800,-900,700)",
        "AVP camera: controle GameCube atualizou o quadro",
        "AVP memoria: ciclo 2 descarregada",
        "AVP fase: Alien 2 escape, modo camera livre",
        "AVP: volume FAT montado, escape.rif ausente",
        "AVP memoria: ciclo 3 descarregada",
        "AVP fase: Alien 1 temple, modo camera livre",
        "AVP GX: 2 triangulos",
        "AVP memoria: ciclo 4 descarregada",
        "AVP seletor: pronto",
        "AVP seletor: saiu",
    )
    remaining = log
    for event in events:
        _, found, remaining = remaining.partition(event)
        if not found:
            raise SystemExit(f"Missing phase selection or transition: {event}")
    if log.count("AVP: malhas liberadas, 0 bytes residentes") != 3:
        raise SystemExit("Each available level must release its meshes before a new selection")
    if re.findall(r"AVP memoria: ciclo \d+ pico_amostrado=\d+ saldo=(-?\d+)", log) != ["0"] * 4:
        raise SystemExit("Level selection retained live heap after a transition")
    print("Campaign selector OK across three distinct RIFs and one missing episode")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", nargs="?", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--catalog", action="store_true")
    parser.add_argument("--missing", action="store_true", help="start with an empty game data directory")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if args.catalog:
        check_catalog()
    elif args.profile is None:
        parser.error("a Dolphin profile is required outside catalog validation")
    elif args.check:
        check(args.profile, args.missing)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.missing)
