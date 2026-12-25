#!/usr/bin/env python3
"""Writes take-comping.agsproj: one audio track holding four recording passes (or N, given as the first argument: `make_take_comping.py 3` writes
take-comping-3.agsproj) of one 8-beat loop (120 bpm, so 4 s) as
a take set, the composite playing the last pass. Each pass is a different steady tone, so a swipe that picks another
take is audible and its waveform is easy to tell apart. Standard library only."""
import json
import math
import struct
import wave
from pathlib import Path

RATE = 11025
SECONDS = 4.0
TONES = [220.0, 261.63, 329.63, 392.0]


def write_tone(path, hz, index):
    frames = bytearray()
    for i in range(int(SECONDS * RATE)):
        t = i / RATE
        swell = 0.35 + 0.3 * abs(math.sin(math.pi * t * (index + 1) / SECONDS))
        edge = min(1.0, t / 0.01, (SECONDS - t) / 0.01)
        frames += struct.pack("<h", int(32767 * swell * edge * math.sin(2 * math.pi * hz * t)))
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(bytes(frames))


def main(count=4):
    root = Path(__file__).parent / ("take-comping.agsproj" if count == 4 else f"take-comping-{count}.agsproj")
    (root / "Audio").mkdir(parents=True, exist_ok=True)
    takes = []
    for i, hz in enumerate(TONES[:count]):
        name = f"take-{i + 1}.wav"
        write_tone(root / "Audio" / name, hz, i)
        takes.append({"assetRef": f"Audio/{name}", "sourceStartSeconds": 0.0, "startBeat": 0.0, "lengthBeats": 8.0})
    project = json.loads((root.parent / "waveform-sweep.agsproj" / "project.json").read_text())
    track = project["timeline"]["tracks"][0]
    track["name"] = "Vocal"
    track["clips"] = [{
        "id": 1, "name": f"Take {count}", "startBeat": 0.0, "lengthBeats": 8.0, "muted": False, "notes": [],
        "assetRef": f"Audio/take-{count}.wav", "gainDb": 0.0, "fadeInBeats": 0.0, "fadeOutBeats": 0.0,
        "sourceStartSeconds": 0.0}]
    track["takeSets"] = [{"id": 1, "takes": takes, "comp": [{"startBeat": 0.0, "endBeat": 8.0, "take": count - 1}]}]
    (root / "project.json").write_text(json.dumps(project, indent=1))


if __name__ == "__main__":
    import sys

    main(int(sys.argv[1]) if len(sys.argv) > 1 else 4)
