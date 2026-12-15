"""Run three load, play and unload cycles in one Wii process."""

import argparse
from pathlib import Path
import re

from dolphin_alien_route import prepare as prepare_route
from dolphin_camera import pad, write_movie
from dolphin_door import prepare as prepare_door


def prepare(profile, cpu, audio):
    if audio:
        prepare_door(profile, cpu, pause=False, audio="left")
        gameplay = (pad() * 100 + pad(y=202) * 55 + pad() * 15 +
                    pad(buttons=1 << 1) * 4 + pad() * 60)
    else:
        prepare_route(profile, cpu)
        gameplay = pad() * 290
    (profile / "sd" / "apps" / "avp-gold" / "data" / "wii-memory").touch()
    exit_preview = pad(buttons=1) * 6
    write_movie(profile, (gameplay + exit_preview) * 3 + pad() * 120, False, cpu)


def check(profile, audio):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    snapshots = re.findall(r"AVP memoria: ciclo (\d+) (\w+) mem1=(\d+) mem2=(\d+) "
                           r"heap_ativo=(\d+) heap_livre=(\d+)", log)
    platform = [(stage, int(mem1), int(mem2)) for cycle, stage, mem1, mem2, _, _ in snapshots if cycle == "0"]
    if [stage for stage, _, _ in platform] != ["entrada", "plataforma"]:
        raise SystemExit("Memory arenas were not recorded at startup")
    for _, mem1, mem2 in platform:
        if not (0 < mem1 < 24 * 1024 * 1024 and 0 < mem2 < 64 * 1024 * 1024):
            raise SystemExit(f"Unexpected arena capacity: {mem1}, {mem2}")

    expected = ["base", "rif", "residentes", "gx", "interativa", "descarregada"]
    summaries = re.findall(r"AVP memoria: ciclo (\d+) pico_amostrado=(\d+) saldo=(-?\d+)", log)
    peak_bytes = []
    for index, peak, delta in summaries:
        phases = [(stage, int(live)) for cycle, stage, _, _, live, _ in snapshots if cycle == index]
        if [stage for stage, _ in phases] != expected:
            raise SystemExit(f"Missing memory checkpoints in cycle {index}: {phases}")
        live_bytes = dict(phases)
        if int(peak) != max(live_bytes.values()) or int(delta) != live_bytes["descarregada"] - live_bytes["base"]:
            raise SystemExit(f"Incorrect memory summary in cycle {index}")
        if live_bytes["interativa"] <= live_bytes["residentes"] or int(delta) != 0:
            raise SystemExit(f"No framebuffer growth or live heap remained in cycle {index}: {phases}")
        peak_bytes.append(int(peak))

    if [index for index, _, _ in summaries] != ["1", "2", "3"]:
        raise SystemExit("All three diagnostic cycles must finish in the same process")
    baselines = {live for cycle, stage, _, _, live, _ in snapshots if cycle != "0" and stage == "base"}
    remaining_arenas = {(mem1, mem2) for _, stage, mem1, mem2, _, _ in snapshots if stage == "descarregada"}
    if len(baselines) != 1 or len(remaining_arenas) != 1:
        raise SystemExit("Live heap or raw arena space drifted between reloads")
    if audio:
        events = ("AVP audio: 3 efeitos de porta de common.ffl", "AVP audio: porta door efeito 61")
        if "AVP interacao: porta door aberta" in log:
            raise SystemExit("Audio test exited after the door finished moving")
    else:
        events = ("AVP alien: Scout rota 71 -> 83", "AVP alien: Scout atingiu Marine, saude 97")
    if any(log.count(event) != 3 for event in (*events, "AVP: malhas liberadas, 0 bytes residentes")):
        raise SystemExit("Preview did not run and release its meshes in every cycle")
    print(f"Memory lifecycle OK: sampled peaks {peak_bytes}, live heap returned to baseline each time")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--audio", action="store_true", help="unload while a door's sound is playing")
    args = parser.parse_args()
    if args.check:
        check(args.profile, args.audio)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.audio)
