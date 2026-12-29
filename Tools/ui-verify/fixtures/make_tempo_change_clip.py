#!/usr/bin/env python3
"""Writes tempo-change-clip.agsproj: one audio clip on beats 4 to 12 across a change from 120 to 60 bpm at beat 8.

The file is 10 s of silence with a short burst on every whole second (a longer one on the first), so where each second
of audio is drawn can be read off the clip.
"""
import json
import math
import struct
import wave
from pathlib import Path

RATE = 48000
SECONDS = 10

bundle = Path(__file__).parent / "tempo-change-clip.agsproj"
project = json.loads((Path(__file__).parent / "stretch-from-original.agsproj" / "project.json").read_text())
clip = project["timeline"]["tracks"][0]["clips"][0]
clip.update(name="Clicks", startBeat=4.0, lengthBeats=8.0, assetRef="Audio/clicks.wav")
project["transport"]["tempoChanges"] = [{"bar": 2, "bpm": 60.0}]

samples = [0.0] * (RATE * SECONDS)
for second in range(SECONDS):
    length = RATE // (8 if second == 0 else 20)
    for i in range(length):
        samples[second * RATE + i] = 0.9 * math.sin(2 * math.pi * 440 * i / RATE)

(bundle / "Audio").mkdir(parents=True, exist_ok=True)
(bundle / "project.json").write_text(json.dumps(project, indent=2) + "\n")
with wave.open(str(bundle / "Audio" / "clicks.wav"), "wb") as out:
    out.setnchannels(1)
    out.setsampwidth(2)
    out.setframerate(RATE)
    out.writeframes(b"".join(struct.pack("<h", int(s * 32767)) for s in samples))
print(bundle)
