"""Compare GameCube C-Stick motion with three Wii camera configurations."""

import argparse
from pathlib import Path
import re

from dolphin_camera import pad, prepare as prepare_camera, write_movie


def prepare(profile, cpu, mode):
    prepare_camera(profile, False, cpu)
    if mode != "default":
        preferences = profile / "sd" / "apps" / "avp-gold" / "data" / "wii-controls.cfg"
        if mode == "inverted":
            preferences.write_bytes(b"avp-camera 1\r\nsensitivity=175\r\ninvert_y=1\r\n")
        else:
            preferences.write_bytes(b"avp-camera 1\nsensitivity=301\ninvert_y=1\n")
    center = pad()
    diagonal = pad(x=188, y=188)
    small = pad(c_x=132, c_y=132)
    aim = pad(c_x=174, c_y=157)
    samples = center * 100 + diagonal * 36 + center * 20 + small * 30 + aim * 36 + center * 20
    write_movie(profile, samples + pad(buttons=1) * 90, False, cpu)


def read_angles(profile, mode):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    options = ("175%, inversao vertical 1" if mode == "inverted" else "100%, inversao vertical 0")
    warning = "wii-controls.cfg invalido, usando padrao"
    if options not in log or (warning in log) != (mode == "invalid"):
        raise SystemExit(f"Unexpected camera options for {mode}")
    match = re.search(r"AVP camera: angulos finais (-?\d+), (-?\d+) mrad, deslocamento XZ (-?\d+), (-?\d+)", log)
    if (match is None or log.count("AVP camera: controle GameCube atualizou o quadro") != 1 or
            "AVP camera: saida da previa" not in log or "AVP: malhas liberadas, 0 bytes residentes" not in log):
        raise SystemExit(f"GameCube aim or exit missing for {mode}")
    yaw, pitch, x, z = (int(value) for value in match.groups())
    if not (x > 75 and z < -75 and abs(x + z) < 12):
        raise SystemExit(f"GameCube left-stick axes mismatch for {mode}: ({x}, {z})")
    return yaw, pitch


def check(root):
    default = read_angles(root / "default", "default")
    inverted = read_angles(root / "inverted", "inverted")
    invalid = read_angles(root / "invalid", "invalid")
    if not (330 <= default[0] <= 375 and 145 <= default[1] <= 185):
        raise SystemExit(f"Unexpected GameCube aim for 36 frames: {default}")
    for expected, actual in zip((1.75 * default[0], -1.75 * default[1]), inverted):
        if abs(expected - actual) > 28:
            raise SystemExit(f"Unexpected sensitivity or inversion: {inverted}, default {default}")
    if any(abs(expected - actual) > 18 for expected, actual in zip(default, invalid)):
        raise SystemExit(f"Invalid preferences did not restore default aim: {invalid}, default {default}")
    print(f"GameCube camera OK in mrad: default {default}, inverted {inverted}, invalid {invalid}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--mode", choices=("default", "inverted", "invalid"))
    args = parser.parse_args()
    if args.mode is None:
        check(args.path)
    else:
        prepare(args.path, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.mode)
