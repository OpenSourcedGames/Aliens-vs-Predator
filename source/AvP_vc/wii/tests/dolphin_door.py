"""Generate a RIF and Dolphin replay for a Marine crossing a switch door."""

import argparse
import hashlib
from pathlib import Path
import re
import struct
import wave

from dolphin_audio import amplitude, tone
from dolphin_camera import chunk, pad, write_movie
from dolphin_collision import room


def quad(shape_id, top, bottom, half_width, copies=1):
    vertices = (0, top, -half_width, 0, top, half_width,
                0, bottom, half_width, 0, bottom, -half_width)
    header = struct.pack("<20x i 12x 6i 8x", shape_id, 0, 0, bottom, top,
                         half_width, -half_width)
    return (chunk(b"SHPHEAD1", header) + chunk(b"SHPRAWVT", struct.pack("<12i", *vertices)) +
            chunk(b"SHPPOLYS", struct.pack("<9i", 0, 0, 0, 0, 0, 1, 2, 3, -1) * copies) +
            chunk(b"SHPPNORM", struct.pack("<3f", -1, 0, 0)))


def placed(name, index, shape_id, position, strategy, module=b""):
    header = struct.pack("<I16x3i4f3i", 0x400, *position, 0, 0, 0, 1, index, 0, shape_id)
    return chunk(b"RBOBJECT", chunk(b"OBJHEAD1", header + name + b"\0") + module +
                 chunk(b"OBJPRJDT", chunk(b"AVPSTRAT", strategy)))


def door_width(audio):
    return 4700 if audio == "right" else 1500


def prepare(profile, cpu, pause, audio, virtual_objects=b"", lists=False, music=None):
    root = profile / "sd" / "apps" / "avp-gold" / "data" / "avp_rifs"
    root.mkdir(parents=True, exist_ok=True)
    rooms = room(17, 41, -5000, 0, 53, False) + room(53, 99, 0, 6500, 17, True)
    level_name = b"ColonyFixture"
    lateral = {"left": -900, "right": 900}.get(audio, 0)
    start = struct.pack("<14i", -2600, -1500, lateral, 0, 0, -65536, 0, 65536, 0, 65536, 0, 0, 0, 0)
    environment = chunk(b"REBENVDT", chunk(b"RIFFNAME", level_name + b"\0") +
                        chunk(b"SPECLOBJ", chunk(b"AVPSTART", start) + virtual_objects))
    door_id = hashlib.md5(level_name + b"door").digest()[:7] + b"\0"
    door = placed(b"door", 42, 77, (0, 0, 0), struct.pack("<9I", 0, 0, 59, 0, 0, 0, 0, 0, 0),
                  chunk(b"MODULEDT", b""))
    panel = placed(b"panel", 25, 111, (-100, -1950, lateral + 220),
                   struct.pack("<9I", 0, 0, 52, 0, 0, 0, 2, 0, 0) + door_id + struct.pack("<I", 0))
    width = door_width(audio)
    closed = (0, -3900, -width, 0, -3900, width, 0, 0, width, 0, 0, -width)
    subshape = chunk(b"SUBSHAPE", chunk(b"SUBSHPHD", struct.pack("<11i", 1, 7, 4, 1, 1, 0, 0,
                                                             0, -3900, width, -width)) +
                     chunk(b"SHPRAWVT", struct.pack("<12i", *closed)))
    frames = chunk(b"FRMMORPH", struct.pack("<6i", 0, 65536, 1, -1, 7, 0))
    door_shape = chunk(b"REBSHAPE", quad(77, -4600, -4300, width, 20 if lists else 1) +
                       chunk(b"SHPMORPH", subshape + frames))
    panel_shape = chunk(b"REBSHAPE", quad(111, -80, 80, 80))
    (root / "genshd1.rif").write_bytes(chunk(b"REBINFF2", rooms + door + panel + door_shape +
                                                    panel_shape + environment))
    if audio:
        bank = root.parent / "fastfile" / "common.ffl"
        bank.parent.mkdir(exist_ok=True)
        effects = [(60, b"doorstart", 700, 0.12), (61, b"doormid", 1100, 0.20),
                   (62, b"doorend", 1700, 0.12)]
        data = b"".join(bytes((key, 0)) + name + b".wav\0" + tone(16000, (frequency,), 2, duration)
                        for key, name, frequency, duration in effects)
        bank.write_bytes(data + b"\xff\xff")
    if music:
        track = root.parent / "music" / "genshd1.wav"
        track.parent.mkdir(exist_ok=True)
        if music == "cd":
            table = Path(__file__).resolve().parents[2] / "3dc" / "CD Tracks.txt"
            rule = table.read_text(encoding="latin1")
            rule = re.sub(r"# 1(\s*;\s*AVP_ENVIRONMENT_COLONY,)", r"# 1,99,2\1", rule)
            (root.parent / "CD Tracks.txt").write_text(rule, encoding="latin1")
            (track.parent / "track01.wav").write_bytes(tone(16000, (440, 880), 2, duration=4))
            (track.parent / "track02.wav").write_bytes(tone(22050, (560, 940), 2, duration=1))
        else:
            pcm = tone(16000, (440, 880), 2, duration=30 if music == "cancel" else 4)
            track.write_bytes(pcm[:64] if music == "invalid" else pcm)
    samples = pad() * 100 + pad(y=202) * 55 + pad() * 15 + pad(buttons=1 << 1) * 4
    if pause:
        samples += (pad() * 24 + pad(buttons=1 << 5) * 6 +
                    pad(buttons=(1 << 1) | (1 << 4), y=202) * 480 +
                    pad(buttons=(1 << 5) | (1 << 4)) * 6)
    samples += pad() * 160 + pad(y=202) * 30 + pad() * 580 + pad(buttons=1) * 120
    write_movie(profile, samples, False, cpu)


def event_time(match):
    minutes, seconds, milliseconds = map(int, match.group(1, 2, 3))
    return (minutes * 60 + seconds) * 1000 + milliseconds


def check(log, pause, audio):
    lateral = {"left": -900, "right": 900}.get(audio, 0)
    milestones = (
        r"AVP interacao: 1 portas, 1 paineis vinculados",
        r"AVP modulo: inicio 17",
        rf"AVP colisao: contato [0-9]+ em \(-4[0-9]{{2}},-1,{lateral}\)",
        r"AVP interacao: painel panel ligado, porta door",
        r"AVP interacao: porta door abrindo",
        r"AVP interacao: porta door aberta",
        r"AVP modulo: 17 -> 53",
        r"AVP interacao: porta door fechando",
        r"AVP interacao: porta door fechada",
        r"AVP camera: saida da previa",
        r"AVP: malhas liberadas, 0 bytes residentes",
    )
    recording = log.read_text(encoding="utf-8", errors="replace")
    remaining = recording
    paused_ms = 0
    for milestone in milestones:
        match = re.search(milestone, remaining)
        if match is None:
            raise SystemExit(f"Door replay event missing or out of order: {milestone}")
        remaining = remaining[match.end():]
    if pause:
        stamp = r"(?m)^(\d+):(\d+):(\d+)[^\n]*"
        opening = re.search(stamp + r"AVP interacao: porta door abrindo", recording)
        frozen = re.search(stamp + r"AVP pausa: congelou no quadro (\d+)", recording)
        resumed = re.search(stamp + r"AVP pausa: retomou no quadro (\d+) apos (\d+) ms", recording)
        opened = re.search(stamp + r"AVP interacao: porta door aberta", recording)
        if (frozen is None or resumed is None or frozen[4] != resumed[4] or int(resumed[5]) < 3500 or
                not opening.start() < frozen.start() < resumed.start() < opened.start()):
            raise SystemExit("Pause did not preserve the simulation frame during the opening")
        running_ms = ((event_time(frozen) - event_time(opening)) % 3600000 +
                      (event_time(opened) - event_time(resumed)) % 3600000)
        if not 900 <= running_ms <= 1120 or "AVP fisica: salto" in recording or "painel panel desligado" in recording:
            raise SystemExit(f"Door phase or control events changed during pause ({running_ms} active ms)")
        if "AVP pausa: indicador 240,240,240 sobre 12,24,36" not in recording[frozen.end():resumed.start()]:
            raise SystemExit("Pause icon did not produce the expected pixels")
        paused_ms = int(resumed[5])
        print(f"Pause replay OK ({paused_ms} ms paused, {running_ms} ms of door travel)")
    if audio:
        pitch = (3000 - max(3000, door_width(audio))) // 16
        if "AVP audio: 3 efeitos de porta de common.ffl" not in recording:
            raise SystemExit("Door bank did not load all three effects")
        for effect in (60, 61, 62):
            line = re.search(rf"AVP audio: porta door efeito {effect}, ganho (\d+)/(\d+), tom {pitch}\b", recording)
            if line is None:
                raise SystemExit(f"Missing expected door effect {effect} at pitch {pitch}")
            left, right = map(int, line.group(1, 2))
            if (left > right) != (audio == "left"):
                raise SystemExit(f"Effect {effect} has incorrect stereo gains: {left}/{right}")
    print("Door replay OK")
    return paused_ms


def check_audio(capture, side, paused_ms):
    pitch = (3000 - max(3000, door_width(side))) // 16
    frequencies = tuple(frequency * (round(16000 * 2 ** (pitch / 1536)) / 16000)
                        for frequency in (700, 1100, 1700))
    main = 0 if side == "left" else 1
    with wave.open(str(capture), "rb") as stream:
        rate = stream.getframerate()
        if (stream.getnchannels(), stream.getsampwidth(), rate) != (2, 2, 48000):
            raise SystemExit("Expected signed 16-bit 48 kHz stereo from the DSP")
        frames = list(struct.iter_unpack("<hh", stream.readframes(stream.getnframes())))
    window = rate // 20
    pause_windows = round(paused_ms / 50)
    bands = []
    for start in range(0, len(frames) - window, window):
        samples = list(zip(*frames[start:start + window]))
        bands.append(tuple((amplitude(samples[main], rate, frequency),
                            amplitude(samples[1 - main], rate, frequency)) for frequency in frequencies))
    active = [[i for i, band in enumerate(bands) if band[tone_index][0] >= 1300]
              for tone_index in range(len(frequencies))]
    if any(not blocks for blocks in active):
        raise SystemExit("Expected start, moving and stop effects in the DSP capture")
    start, loop, end = active
    if not start[0] - 1 <= loop[0] <= start[0] + 1 or not 18 <= end[0] - loop[0] - pause_windows <= 22:
        raise SystemExit(f"Unexpected door effect timing: {start}, {loop}, {end}")
    for tone_index, blocks in enumerate(active):
        dominant, opposite = max((bands[i][tone_index] for i in blocks[:3]))
        if dominant < 2 * opposite:
            raise SystemExit(f"Incorrect channel for {frequencies[tone_index]} Hz: {dominant}/{opposite}")
        print(f"{frequencies[tone_index]:.1f} Hz: {side} {dominant:.0f}, opposite {opposite:.0f}")
    if paused_ms and any(i in loop for i in range(loop[0] + 8, loop[0] + pause_windows - 2)):
        raise SystemExit("Moving sound was heard while the simulation was paused")
    moving_after_resume = [i for i in loop if loop[0] + (pause_windows + 4 if paused_ms else 8) < i < end[0]]
    if len(moving_after_resume) < 6 or any(i in loop for i in range(end[0] + 3, end[0] + 14)):
        raise SystemExit("Loop did not repeat while moving or continued after the door stopped")
    print("Door audio DSP capture OK")


def check_music(log, capture, music):
    text = log.read_text(encoding="utf-8", errors="replace")
    records = re.findall(
        r"AVP musica: .*genshd1\.wav, blocos lidos (\d+), esvaziamentos (\d+), erro (\d+), cancelada (\d+)",
        text,
    )
    if len(records) != 1:
        raise SystemExit("Missing result for the music worker")
    blocks, underruns, errors, cancelled = map(int, records[0])
    if music == "invalid":
        if blocks != 0 or errors != 1 or cancelled:
            raise SystemExit("Truncated WAV was not rejected")
        print("Music worker rejected truncated WAV and the door completed")
        return
    expected_blocks = (16000 * 4 * (30 if music == "cancel" else 4) + 9215) // 9216
    if errors or underruns or cancelled != (music in ("cancel", "cd")) or (music == "end" and blocks != expected_blocks) or (
            music == "cancel" and not 8 < blocks < expected_blocks):
        raise SystemExit(f"Unexpected music I/O counters: {blocks}/{expected_blocks}, {underruns}, {errors}")
    with wave.open(str(capture), "rb") as stream:
        rate = stream.getframerate()
        data = stream.readframes(stream.getnframes())
    window = rate // 20 * 4
    active = []
    following = []
    for start in range(0, len(data) - window + 1, window):
        left, right = zip(*struct.iter_unpack("<hh", data[start : start + window]))
        if amplitude(left, rate, 440) > 1000 and amplitude(right, rate, 880) > 1000:
            active.append(start // window)
        elif music == "cd" and amplitude(left, rate, 560) > 1000 and amplitude(right, rate, 940) > 1000:
            following.append(start // window)
    if not active or not any(b - a > 60 for a, b in zip(active, active[1:])):
        raise SystemExit("Missing music before and after the simulated pause")
    if music == "end" and not 73 <= len(active) <= 82:
        raise SystemExit(f"Music did not play approximately four seconds: {len(active)} windows")
    if music == "cd":
        selected = re.findall(r"AVP musica: faixa CD (\d+),", text)
        if selected[:3] != ["1", "2", "1"] or not following or not active[0] < following[0] < active[-1]:
            raise SystemExit(f"Expected CD sequence 1, 2, 1 with two sample rates: {selected}")
    print(f"Music stereo, pause and {music} OK: {blocks} blocks, no underruns")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--cpu", choices=("interpreter", "x64", "arm64"), default="interpreter")
    parser.add_argument("--check", action="store_true", help="check the profile log after the replay")
    parser.add_argument("--pause", action="store_true", help="pause the simulation during opening")
    parser.add_argument("--audio", choices=("left", "right"), help="add a positional sound bank to the scene")
    parser.add_argument("--lists", action="store_true", help="exercise a GX display list on the moving door")
    parser.add_argument("--capture", type=Path, help="check a Dolphin DSP WAV with --audio and --check")
    parser.add_argument("--music", choices=("end", "cancel", "invalid", "cd"), help="exercise the SD music worker")
    args = parser.parse_args()
    if args.check:
        log = args.profile / "Logs" / "dolphin.log"
        paused_ms = check(log, args.pause, args.audio)
        if args.lists:
            text = log.read_text(encoding="utf-8", errors="replace")
            if "AVP GX: 1 listas reutilizadas" not in text or "AVP GX: animacao, submissao" not in text:
                raise SystemExit("The moving door did not exercise a cached display list")
        if args.capture:
            if args.audio is None:
                parser.error("--capture requires --audio")
            check_audio(args.capture, args.audio, paused_ms)
        if args.music:
            check_music(log, args.capture, args.music)
    else:
        prepare(args.profile, {"interpreter": 0, "x64": 1, "arm64": 4}[args.cpu], args.pause, args.audio,
                lists=args.lists, music=args.music)
