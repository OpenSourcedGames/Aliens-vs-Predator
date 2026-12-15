"""Exercise three color formats and one asset shared by the world and rifle."""

import argparse
from pathlib import Path
import re
import struct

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


def panel(index, low, high, texture):
    positions = (1500, -4600, high, 1500, -4600, low, 1500, -850, low, 1500, -850, high)
    shape = chunk(b"REBSHAPE", chunk(b"SHPHEAD1", struct.pack("<20x i 44x", index)) +
                  chunk(b"SHPRAWVT", struct.pack("<12i", *positions)) +
                  chunk(b"SHPPOLYS", struct.pack("<9i", 7, 0, 0, 0, 0, 1, 2, 3, -1)) +
                  chunk(b"SHPUVCRD", struct.pack("<II8f", 1, 4, 0, 0, 127, 0, 127, 127, 0, 127)) +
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


def prepare(profile, cpu, repeat, archive):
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
    if archive:
        pack_assets(root, names)
    # The uncached build can still be reading the archive when a short pulse would arrive.
    samples = pad() * (520 if archive else 120) + pad(buttons=1) * (18 if archive else 6)
    if repeat:
        (root / "wii-memory").touch()
        samples *= 3
    write_movie(profile, samples + pad() * 120, False, cpu)


def check(profile, baseline, repeat, archive, uncached_index):
    log = (profile / "Logs" / "dolphin.log").read_text(encoding="utf-8", errors="replace")
    uploads = re.findall(r"AVP GX: upload 128x128 (\w+), (\d+) bytes, alinhamento 0", log)
    expected = [("RGBA8", "65536")] * 4 if baseline else [
        ("RGB565", "32768"), ("IA8", "32768"), ("RGBA8", "65536")]
    cycles = 3 if repeat else 1
    if sorted(uploads) != sorted(expected * cycles):
        raise SystemExit(f"Unexpected texture formats or upload count: {uploads}")
    if not baseline and log.count("AVP GX: cache 3 texturas, 1 reutilizacoes, 131072 bytes") != cycles:
        raise SystemExit("The rifle did not reuse the world's texture buffer")
    required = ("pixel central 107,107,107", "pixels 165,73,41 e 224,48,96", "arma 165,73,41",
                "AVP: malhas liberadas, 0 bytes residentes")
    if any(log.count(event) < cycles for event in required):
        raise SystemExit("The scene or weapon did not render the expected colors")
    if repeat:
        summaries = re.findall(r"AVP memoria: ciclo (\d+) pico_amostrado=(\d+) saldo=(-?\d+)", log)
        if [cycle for cycle, _, _ in summaries] != ["1", "2", "3"] or any(
                delta != "0" for _, _, delta in summaries):
            raise SystemExit(f"Texture heap did not return to baseline: {summaries}")
    if archive:
        archive_path = profile / "sd" / "apps" / "avp-gold" / "data" / "fastfile" / "shared.ffl"
        bytes_in_index, = struct.unpack_from("<I", archive_path.read_bytes(), 12)
        expected_cache = (f"AVP FastFile: 1 indices em {bytes_in_index} bytes, 4 consultas reutilizadas, "
                          f"{4 * bytes_in_index} bytes de indice reaproveitados")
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
    args = parser.parse_args()
    if args.uncached_index and not (args.archive and args.check):
        parser.error("--uncached-index requires --archive and --check")
    if args.check:
        check(args.profile, args.baseline, args.repeat, args.archive, args.uncached_index)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.repeat, args.archive)
