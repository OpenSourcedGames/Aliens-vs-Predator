"""Exercise three color formats and one asset shared by the world and rifle."""

import argparse
from pathlib import Path
import re
import struct
import subprocess
import sys

from dolphin_camera import pad, write_movie
from dolphin_collision import room
from dolphin_hud import weapon_rif
from dolphin_meshes import chunk


COLORS = ((165, 73, 41), (107, 107, 107), (224, 48, 96))


def palette_bmp(color):
    width = height = 128
    pixels = bytes(width * height)
    palette = bytes((color[2], color[1], color[0], 0))
    offset = 14 + 40 + len(palette)
    header = struct.pack("<2sIHHI", b"BM", offset + len(pixels), 0, 0, offset)
    dib = struct.pack("<IiiHHIIiiII", 40, width, height, 1, 8, 0, len(pixels), 0, 0, 1, 1)
    return header + dib + palette + pixels


def panel(index, low, high, texture, last_u=127, last_v=127, bottom=-4600, top=-850):
    positions = (1500, bottom, high, 1500, bottom, low, 1500, top, low, 1500, top, high)
    u_limit, v_limit = last_u * 65536, last_v * 65536
    shape = chunk(b"REBSHAPE", chunk(b"SHPHEAD1", struct.pack("<20x i 44x", index)) +
                  chunk(b"SHPRAWVT", struct.pack("<12i", *positions)) +
                  chunk(b"SHPPOLYS", struct.pack("<9i", 7, 0, 0, 0, 0, 1, 2, 3, -1)) +
                  chunk(b"SHPUVCRD", struct.pack("<II8f", 1, 4, 0, 0, u_limit, 0,
                                               u_limit, v_limit, 0, v_limit)) +
                  chunk(b"SHPTEXFN", struct.pack("<I", 1) + texture + b"\0"))
    header = struct.pack("<20x3i4f3i", 0, 0, 0, 0, 0, 0, 1, index, 0, index)
    return shape + chunk(b"RBOBJECT", chunk(b"OBJHEAD1", header + b"panel\0"))


def pack_assets(root, names):
    files = [b"avp_rifs/genshd1.rif", b"avp_huds/marwep.rif"]
    files += [b"textures/" + name for name in names]
    directory = bytearray()
    payload = bytearray()
    # Entries with empty payloads make directory reads visible without inflating the asset body.
    for i in range(4096):
        name = f"unused\\entry_{i:04d}.bin\0".encode("ascii")
        directory += struct.pack("<2I", 0, 0) + name + bytes(-len(name) % 4)
    for name in files:
        path = root / name.decode("ascii")
        contents = path.read_bytes()
        archive_name = name.replace(b"/", b"\\") + b"\0"
        directory += (struct.pack("<2I", len(payload), len(contents)) +
                      archive_name + bytes(-len(archive_name) % 4))
        payload += contents
        path.unlink()
    archive = root / "fastfile"
    archive.mkdir(exist_ok=True)
    header = struct.pack("<4s4I", b"RFFL", 0, 4096 + len(files), len(directory), len(payload))
    (archive / "shared.ffl").write_bytes(header + directory + payload)
    (archive / "ffinfo.txt").write_bytes(b"avp_rifs;shared.ffl\r\navp_huds;shared.ffl\r\ntextures;shared.ffl\r\n")


def convert_textures(root):
    converter = Path(__file__).resolve().parents[1] / "tools" / "convert_cmpr.py"
    subprocess.run([sys.executable, "-B", str(converter), str(root), str(root / "wii-textures")], check=True)


def prepare_filter(profile, cpu, texture_filter, cmpr, minify, video=None, interlaced=False):
    root = profile / "sd" / "apps" / "avp-gold" / "data"
    for directory in ("avp_rifs", "textures"):
        (root / directory).mkdir(parents=True, exist_ok=True)
    width = 512 if minify else 16
    pixels = ((b"\0" * 128 + b"\1" * 128) if video else
              (b"\0" * 8 + b"\1" * 8) * (width // 16) * 16)
    offset = 14 + 40 + 8
    bmp = struct.pack("<2sIHHI", b"BM", offset + len(pixels), 0, 0, offset)
    bmp += struct.pack("<IiiHHIIiiII", 40, width, 16, 1, 8, 0, len(pixels), 0, 0, 2, 0)
    (root / "textures" / "edge.bmp").write_bytes(bmp + b"\0\0\0\0\xff\xff\xff\0" + pixels)
    room_geometry = room(17, 41, -5000, 5000, 17, False)
    shapes = room_geometry + panel(90, -1700, 1700, b"Textures/EDGE.BMP", width - 1, 15,
                                   bottom=-3300 if video else -4600, top=-600 if video else -850)
    start = struct.pack("<14i", -2500, -1500, 0, 0, 0, -65536, 0, 65536, 0, 65536, 0, 0, 0, 0)
    environment = chunk(b"REBENVDT", chunk(b"SPECLOBJ", chunk(b"AVPSTART", start)))
    (root / "avp_rifs" / "genshd1.rif").write_bytes(chunk(b"REBINFF2", shapes + environment))
    if cmpr:
        convert_textures(root)
    if texture_filter == "nearest":
        (root / "wii-nearest-textures").touch()
    if video:
        (root / "wii-video-probe").touch()
        if "aa" in video:
            (root / "wii-video-aa").touch()
        if "sharp" in video:
            (root / "wii-video-copy-sharp").touch()
    else:
        (root / "wii-texture-probe").touch()
    samples = pad() * 135
    if video:
        samples += pad(y=202, c_x=160) * 25 + pad() * 30
    write_movie(profile, samples + pad(buttons=1) * 120, False, cpu, progressive=not interlaced)


def check_video(profile, video, interlaced):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    event = re.search(r"AVP GX: EFB 640x(\d+) ([\w ]+), XFB 640x480, copia (\d+) linhas (\w+), VI (\d+)", log)
    if event is None:
        raise SystemExit("Missing EFB or XFB setup")
    lines, pixel, copied, copy, vi = event.groups()
    aa = "aa" in video
    expected = ("248" if aa else "480", "RGB565_Z16 AA" if aa else "RGB8_Z24",
                "480", "direta" if "sharp" in video else "filtrada", "0" if interlaced else "2")
    if event.groups() != expected:
        raise SystemExit(f"Unexpected setup for {video}: {(lines, pixel, copied, copy, vi)}")
    counts = re.search(r"AVP GX: XFB escuros (\d+), intermediarios (\d+), claros (\d+), ultima linha (\d+)", log)
    if counts is None or min(int(counts[1]), int(counts[3])) < 30 or int(counts[4]) == 255:
        raise SystemExit(f"The copied frame is missing pixels or left the last row untouched: {counts}")
    if not all(event in log for event in ("controle GameCube atualizou o quadro", "saida da previa",
                                          "malhas liberadas, 0 bytes residentes")):
        raise SystemExit("The scene did not run through movement and exit")
    print(f"{video}: VI {vi}, EFB {lines}, XFB {copied}, black/mixed/white {counts.groups()}")


def check_filter(profile, texture_filter, cmpr, minify):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    records = re.findall(r"AVP GX: filtro (\w+), escuros (\d+), intermediarios (\d+), claros (\d+)", log)
    if len(records) != 1:
        raise SystemExit("Missing GX filter probe")
    mode, black, mixed, white = records[0]
    expected_mode = "vizinho" if texture_filter == "nearest" else "bilinear"
    format_name = "CMPR" if cmpr else "IA8"
    width = 512 if minify else 16
    if mode != expected_mode or f"upload {width}x16 {format_name}" not in log:
        raise SystemExit(f"Unexpected filter or texture format: {records}")
    if min(int(black), int(white)) < 30 or (int(mixed) != 0 if texture_filter == "nearest" else int(mixed) < 5):
        raise SystemExit(f"Unexpected colors for the projected black/white edge: {records}")
    print(f"{format_name} {texture_filter}: {black} black, {mixed} transition, {white} white")


def prepare(profile, cpu, repeat, archive, cmpr):
    root = profile / "sd" / "apps" / "avp-gold" / "data"
    for directory in ("avp_rifs", "avp_huds", "textures"):
        (root / directory).mkdir(parents=True, exist_ok=True)
    names = (b"gun.bmp", b"gray.bmp", b"rose.bmp")
    shapes = room(17, 41, -5000, 5000, 17, False)
    spans = ((350, 1600), (-350, 350), (-1600, -350))
    for i, (name, color, (low, high)) in enumerate(zip(names, COLORS, spans)):
        (root / "textures" / name.decode("ascii")).write_bytes(palette_bmp(color))
        shapes += panel(90 + i, low, high, b"Textures/" + name.upper())
    start = struct.pack("<14i", -2500, -1500, 0, 0, 0, -65536, 0, 65536, 0, 65536, 0, 0, 0, 0)
    environment = chunk(b"REBENVDT", chunk(b"SPECLOBJ", chunk(b"AVPSTART", start)))
    (root / "avp_rifs" / "genshd1.rif").write_bytes(chunk(b"REBINFF2", shapes + environment))
    (root / "avp_huds" / "marwep.rif").write_bytes(weapon_rif())
    if cmpr:
        convert_textures(root)
        invalid = root / "wii-textures" / "textures" / "gray.bmp.tpl"
        invalid.write_bytes(invalid.read_bytes()[:-32])
    if archive:
        pack_assets(root, names)
    # The uncached build can still be reading the archive when a short pulse would arrive.
    samples = pad() * (520 if archive else 120) + pad(buttons=1) * (18 if archive else 6)
    if repeat:
        (root / "wii-memory").touch()
        samples *= 3
    write_movie(profile, samples + pad() * 120, False, cpu)


def check(profile, baseline, repeat, archive, uncached_index, mem2, cmpr):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    uploads = re.findall(r"AVP GX: upload 128x128 (\w+), (\d+) bytes, alinhamento 0", log)
    expected = [("RGBA8", "65536")] * 4 if baseline else [
        ("RGB565", "32768"), ("IA8", "32768"), ("RGBA8", "65536")]
    if cmpr:
        expected = [("CMPR", "8192"), ("CMPR", "8192"), ("IA8", "32768")]
    resident = sum(int(size) for _, size in expected)
    cycles = 3 if repeat else 1
    if sorted(uploads) != sorted(expected * cycles):
        raise SystemExit(f"Unexpected texture formats or upload count: {uploads}")
    if not baseline and log.count(f"AVP GX: cache 3 texturas, 1 reutilizacoes, {resident} bytes") != cycles:
        raise SystemExit("The rifle did not reuse the world's texture buffer")
    right = "222,48,99" if cmpr else "224,48,96"
    required = ("pixel central 107,107,107", f"pixels 165,73,41 e {right}", "arma 165,73,41",
                "AVP: malhas liberadas, 0 bytes residentes")
    if any(log.count(event) < cycles for event in required):
        raise SystemExit("The scene or weapon did not render the expected colors")
    if repeat:
        summaries = re.findall(r"AVP memoria: ciclo (\d+) pico_amostrado=(\d+) saldo=(-?\d+)", log)
        if [cycle for cycle, _, _ in summaries] != ["1", "2", "3"] or any(
                delta != "0" for _, _, delta in summaries):
            raise SystemExit(f"Texture heap did not return to baseline: {summaries}")
    if mem2:
        assets = re.findall(r"AVP memoria: ciclo (\d+) pico_ativos_mem2=(\d+) saldo_ativos_mem2=(-?\d+)", log)
        if [int(cycle) for cycle, _, _ in assets] != list(range(1, cycles + 1)) or any(
                int(peak) < resident or int(delta) != 0 for _, peak, delta in assets):
            raise SystemExit(f"MEM2 texture pool did not return to baseline: {assets}")
    if cmpr and log.count("TPL CMPR rejeitado wii-textures/Textures/GRAY.BMP.tpl") != cycles:
        raise SystemExit("The truncated TPL did not fall back once per load")
    if archive:
        archive_path = profile / "sd" / "apps" / "avp-gold" / "data" / "fastfile" / "shared.ffl"
        bytes_in_index, = struct.unpack_from("<I", archive_path.read_bytes(), 12)
        reuse = 2 if cmpr else 4
        expected_cache = (f"AVP FastFile: 1 indices em {bytes_in_index} bytes, {reuse} consultas reutilizadas, "
                          f"{reuse * bytes_in_index} bytes de indice reaproveitados")
        expected_count = 0 if uncached_index else cycles
        if log.count(expected_cache) != expected_count or log.count("marwep.rif FastFile") != cycles:
            raise SystemExit("The level, rifle and textures did not share one FastFile index")
    print(f"Texture colors OK, {len(uploads) // cycles} uploads per cycle, "
          f"{sum(int(size) for _, size in uploads) // cycles} bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--repeat", action="store_true")
    parser.add_argument("--archive", action="store_true")
    parser.add_argument("--uncached-index", action="store_true", help="check a build from before the RFFL index cache")
    parser.add_argument("--mem2", action="store_true", help="verify MEM2 allocation and reclamation in repeated loads")
    parser.add_argument("--cmpr", action="store_true", help="test CMPR sidecars and a truncated TPL fallback")
    parser.add_argument("--filter", choices=("nearest", "bilinear"), help="test a black and white texture edge")
    parser.add_argument("--minify", action="store_true", help="test the filter with shrinking texture bands")
    parser.add_argument("--video", choices=("default", "aa", "sharp", "aa-sharp"), help="check the EFB and XFB copy")
    parser.add_argument("--interlaced", action="store_true", help="use interlaced NTSC for the EFB/XFB test")
    args = parser.parse_args()
    if args.uncached_index and not (args.archive and args.check):
        parser.error("--uncached-index requires --archive and --check")
    if args.mem2 and not (args.repeat and args.check and not args.baseline):
        parser.error("--mem2 requires --repeat --check on a current build")
    if args.cmpr and args.baseline:
        parser.error("--cmpr is only supported on a current build")
    if args.minify and not args.filter:
        parser.error("--minify requires --filter")
    if args.interlaced and not args.video:
        parser.error("--interlaced requires --video")
    cpu = {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu]
    if args.video:
        if args.check:
            check_video(args.profile, args.video, args.interlaced)
        else:
            prepare_filter(args.profile, cpu, "nearest", False, False, video=args.video, interlaced=args.interlaced)
    elif args.filter:
        if args.check:
            check_filter(args.profile, args.filter, args.cmpr, args.minify)
        else:
            prepare_filter(args.profile, cpu, args.filter, args.cmpr, args.minify)
    elif args.check:
        check(args.profile, args.baseline, args.repeat, args.archive, args.uncached_index, args.mem2, args.cmpr)
    else:
        prepare(args.profile, cpu, args.repeat, args.archive, args.cmpr)
