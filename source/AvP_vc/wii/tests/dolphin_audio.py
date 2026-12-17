"""Build synthetic Wii audio fixtures and check a Dolphin DSP WAV dump."""

import argparse
import io
from itertools import groupby
import math
from pathlib import Path
import struct
import wave


def tone(rate, frequencies, width, duration=0.5):
    samples = bytearray()
    for frame in range(round(rate * duration)):
        for frequency in frequencies:
            value = math.sin(math.tau * frequency * frame / rate)
            if width == 1:
                samples.append(128 + round(32 * value))
            else:
                samples.extend(struct.pack("<h", round(8000 * value)))
    buffer = io.BytesIO()
    with wave.open(buffer, "wb") as output:
        output.setparams((len(frequencies), width, rate, 0, "NONE", ""))
        output.writeframes(samples)
    return buffer.getvalue()


def prepare(sd):
    root = sd / "apps" / "avp-audio-test" / "data"
    (root / "sound").mkdir(parents=True, exist_ok=True)
    (root / "fastfile").mkdir(exist_ok=True)
    (root / "audio.enabled").touch()
    table = Path(__file__).resolve().parents[2] / "3dc" / "CD Tracks.txt"
    (root / "CD Tracks.txt").write_bytes(table.read_bytes())
    (root / "sound" / "mono.wav").write_bytes(tone(16000, (1000,), 1))
    stereo = tone(24000, (500, 750), 2)
    name = b"sound\\stereo.wav\0"
    entry = struct.pack("<2I", 0, len(stereo)) + name + bytes(-len(name) % 4)
    header = struct.pack("<4s4I", b"RFFL", 0, 1, len(entry), len(stereo))
    (root / "fastfile" / "audio.ffl").write_bytes(header + entry + stereo)
    (root / "fastfile" / "ffinfo.txt").write_bytes(b"sound;audio.ffl\r\n")
    effect = tone(32000, (1500,), 2)
    first = b"\x06\x00pulse_start.wav\0" + effect
    last = b"\xff\xfeother.wav\0" + stereo
    end = b"\xff\xff"
    (root / "fastfile" / "common.ffl").write_bytes(first + last + end)
    oversized = b"\x06\x00effect.wav\0RIFF\xff\xff\xff\xffWAVE"
    for name, payload in (("oversized", oversized), ("duplicate", first + first + end),
                          ("truncated", first + b"\x07")):
        folder = root / name / "fastfile"
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "common.ffl").write_bytes(payload)


def amplitude(channel, rate, frequency):
    phase = math.tau * frequency / rate
    real = sum(value * math.cos(phase * frame) for frame, value in enumerate(channel))
    imag = sum(value * math.sin(phase * frame) for frame, value in enumerate(channel))
    return 2 * math.hypot(real, imag) / len(channel)


def check(capture, aesnd):
    with wave.open(str(capture), "rb") as stream:
        rate = stream.getframerate()
        if (stream.getnchannels(), stream.getsampwidth(), rate) != (2, 2, 48000):
            raise ValueError("Expected 48 kHz, signed 16-bit stereo DSP output")
        frames = list(struct.iter_unpack("<hh", stream.readframes(stream.getnframes())))
    onset = next((i for i, frame in enumerate(frames) if max(map(abs, frame)) > 500), None)
    if onset is None or len(frames) < onset + rate * 2 // 5:
        raise ValueError("Missing at least 400 ms of test signal")
    segment = frames[onset + rate // 20 : onset + rate * 2 // 5]
    frequencies = (500, 750, 1000, 1500)
    left, right = ([amplitude(channel, rate, frequency) for frequency in frequencies]
                   for channel in zip(*segment))
    print(f"{rate} Hz | {frequencies} Hz amplitudes | L {left} | R {right}")
    if min(left[0], right[1], left[2], right[3]) < 2500 or max(left[1], right[0], right[2], left[3]) > 300:
        raise ValueError("Incorrect stereo routing, sample rate or simultaneous mono playback")
    if aesnd:
        check_aesnd(frames, onset, rate)


def check_aesnd(frames, onset, rate):
    tail = frames[onset + rate * 48 // 100 : onset + rate * 49 // 100]
    left, right = zip(*tail)
    if min(amplitude(left, rate, 500), amplitude(right, rate, 750),
           amplitude(left, rate, 1000), amplitude(right, rate, 1500)) < 2500:
        raise ValueError("A one-shot sample ended before its PCM tail")

    width = rate // 40
    states = []
    for start in range(onset + rate // 2, len(frames) - width, width):
        left, right = zip(*frames[start : start + width])
        bands = (amplitude(left, rate, 2000), amplitude(right, rate, 2000))
        if bands[0] > 2500 and bands[1] < 300:
            states.append("left")
        elif bands[1] > 2500 and bands[0] < 300:
            states.append("right")
        elif max(max(map(abs, left)), max(map(abs, right))) < 200:
            states.append("silent")
        elif amplitude(left, rate, 1000) > 2500 and max(map(abs, right)) < 300:
            states.append("restart")
        else:
            states.append("transition")
    runs = [(state, len(list(windows))) for state, windows in groupby(states)]
    sustained = [state for state, count in runs if count >= 3 and state != "transition"]
    expected = ["left", "right", "silent", "right", "silent", "restart"]
    if not any(sustained[i : i + len(expected)] == expected for i in range(len(sustained))):
        raise ValueError(f"Unexpected AESND pitch, pan, pause, stop or restart in the DSP capture: {runs}")
    print("AESND tail, +12 semitones, pan, pause, stop and restart OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("prepare", "check"))
    parser.add_argument("path", type=Path)
    parser.add_argument("--aesnd", action="store_true", help="check the AESND control sequence and PCM tail")
    args = parser.parse_args()
    if args.action == "prepare":
        prepare(args.path)
    else:
        check(args.path, args.aesnd)
