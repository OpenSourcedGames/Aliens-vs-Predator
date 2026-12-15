"""Check frame timing for the synthetic Alien pursuit in Dolphin."""

import argparse
from pathlib import Path
import re

from dolphin_alien_route import check as check_route, prepare as prepare_route
from dolphin_camera import pad, prepare as prepare_camera, write_movie


def prepare(profile, cpu, idle, dense):
    if idle:
        prepare_camera(profile, False, cpu)
        write_movie(profile, pad() * 290 + pad(buttons=1) * 120, False, cpu)
    else:
        prepare_route(profile, cpu, grid=30 if dense else 1)
    (profile / "sd" / "apps" / "avp-gold" / "data" / "wii-profile").touch()


def check(profile, idle, dense):
    if not idle:
        check_route(profile)
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    if dense and "AVP colisao: 4 modulos, 3602 poligonos" not in log:
        raise SystemExit("Dense profiling fixture did not load all collision polygons")
    if "AVP: malhas liberadas, 0 bytes residentes" not in log:
        raise SystemExit("Preview did not release its meshes on exit")
    limits = re.search(r"AVP perfil: orcamento (\d+) us, limite (\d+) quadros", log)
    totals = re.search(r"AVP perfil: (\d+) quadros, (\d+) desenhos, (\d+) com leitura EFB, limite (\d+)",
                       log)
    if limits is None or totals is None:
        raise SystemExit("Frame profiling header or summary missing")
    budget, limit = map(int, limits.groups())
    frames, draws, diagnostics, capped = map(int, totals.groups())
    if budget != 16667 or limit != 4096 or not 50 <= frames < limit or capped:
        raise SystemExit(f"Unexpected timing budget or sample count: {limits.groups()}, {totals.groups()}")
    if idle and (draws or diagnostics):
        raise SystemExit("Idle camera unexpectedly redrew")
    if not idle and not (diagnostics > 0 and 0 < draws <= frames - diagnostics):
        raise SystemExit("Expected both normal redraws and isolated EFB probes")

    expected = {"simulacao": frames, "trabalho": frames - diagnostics}
    if draws:
        expected.update(submissao=draws, espera_gx=draws)
    metrics = {}
    for key, count, median, p95, maximum, over in re.findall(
            r"AVP perfil: (\w+) n=(\d+) p50=(\d+) p95=(\d+) max=(\d+) acima=(\d+) us", log):
        count, median, p95, maximum, over = map(int, (count, median, p95, maximum, over))
        if key in metrics or count != expected.get(key) or not (0 <= median <= p95 <= maximum):
            raise SystemExit(f"Invalid profiling data for {key}")
        if not (0 <= over <= count) or (maximum > budget) != (over > 0):
            raise SystemExit(f"Invalid over-budget count for {key}")
        metrics[key] = (median, p95, maximum, over)
    if metrics.keys() != expected.keys():
        raise SystemExit(f"Missing profiling metrics: {expected.keys() - metrics.keys()}")
    if idle and metrics["simulacao"] != metrics["trabalho"]:
        raise SystemExit("Only simulation time should contribute to idle work")
    for key in ("submissao", "espera_gx") if draws else ():
        if metrics["trabalho"][2] < metrics[key][2]:
            raise SystemExit(f"Maximum total work is smaller than {key}")
    print(f"Frame profile OK for {frames} simulation frames, {draws} normal redraws, {diagnostics} probes")
    return metrics


def compare_dense(profile, baseline, metrics, metric):
    reference = check(baseline, False, True)
    pattern = r"AVP alien: Scout (?:rota [^\r\n]+|ataque|atingiu Marine[^\r\n]+)"
    for field in ("camera.dtm", "sd/apps/avp-gold/data/avp_rifs/genshd1.rif"):
        if (profile / field).read_bytes() != (baseline / field).read_bytes():
            raise SystemExit(f"Dense replay input changed: {field}")
    old_log = (baseline / "Logs/dolphin.log").read_text(encoding="utf-8", errors="replace")
    new_log = (profile / "Logs/dolphin.log").read_text(encoding="utf-8", errors="replace")
    if re.findall(pattern, old_log) != re.findall(pattern, new_log):
        raise SystemExit("Alien navigation or damage differed in the dense replay")
    old_p95, new_p95 = reference[metric][1], metrics[metric][1]
    if new_p95 >= old_p95:
        raise SystemExit(f"Dense {metric} p95 did not improve: {old_p95} to {new_p95} us")
    print(f"Dense {metric} p95: {old_p95} to {new_p95} us with identical route and damage")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--check", action="store_true")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--idle", action="store_true")
    modes.add_argument("--dense", action="store_true")
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--metric", choices=("simulacao", "submissao"), default="simulacao")
    args = parser.parse_args()
    if args.baseline and not (args.check and args.dense):
        parser.error("--baseline requires --check and --dense")
    if args.check:
        metrics = check(args.profile, args.idle, args.dense)
        if args.baseline:
            compare_dense(args.profile, args.baseline, metrics, args.metric)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.idle, args.dense)
