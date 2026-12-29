#!/usr/bin/env python3
"""Writes two projects for the EQ window's Compare. eq-compare-band.agsproj is a ten-track song sketch: Drums (a folder
of Kick, Snare and Hats), Bass, Guitar, Keys, Pad, Vocal and Lead play together in a looped two bars, and Strings only
come in after the loop. Keys and Pad run into a bus, "Synths". Each track is a two-second loop with its own place in the
spectrum, chosen so the Guitar clashes with the Vocal near 2.7 kHz and with the Keys lower down, and not with the Kick or
Hats. Two clips a track, since at most 32 clips stream at once. eq-compare-alone.agsproj is the Guitar by itself. The
channel modules are copied from cross-track-lanes.agsproj. Standard library only."""
import json
import math
import random
import struct
import uuid
import wave
from pathlib import Path

RATE = 22050
SECONDS = 2.0
HERE = Path(__file__).parent
FRAMES = int(SECONDS * RATE)
BEATS = 8


def partials(f0, count, shape):
    return [(f0 * n, shape(f0 * n) / n) for n in range(1, count + 1) if f0 * n < RATE * 0.45]


def bump(centre, octaves, gain):
    return lambda hz: gain * math.exp(-((math.log2(hz / centre) / octaves) ** 2))


def formants(*bumps, floor=0.05):
    return lambda hz: floor + sum(b(hz) for b in bumps)


def tones(notes, envelope, vibrato=0.0):
    """`notes`: (start beat, length in beats, partials)."""
    out = [0.0] * FRAMES
    beat = RATE / 2
    for start, length, parts in notes:
        first, n = int(start * beat), int(length * beat)
        for hz, amp in parts:
            phase = hz
            step = 2 * math.pi * hz / RATE
            for i in range(min(n, FRAMES - first)):
                t = i / RATE
                phase += step * (1 + vibrato * math.sin(2 * math.pi * 5.5 * t))
                out[first + i] += amp * envelope(t, n / RATE) * math.sin(phase)
    return out


def pluck(t, _length):
    return min(1.0, t / 0.004) * math.exp(-2.2 * t)


def held(t, length):
    return min(1.0, t / 0.05, max(0.0, (length - t) / 0.06))


def noise(starts, decay, low, high, seed):
    """Band-limited noise hits, as many close partials."""
    rng = random.Random(seed)
    parts = [(rng.uniform(low, high), rng.uniform(0, 6.28)) for _ in range(60)]
    out = [0.0] * FRAMES
    for start in starts:
        first = int(start * RATE / 2)
        for i in range(min(int(decay * 6 * RATE), FRAMES - first)):
            t = i / RATE
            e = math.exp(-t / decay)
            out[first + i] += e * sum(math.sin(6.2832 * hz * t + p) for hz, p in parts) / 8
    return out


def kick():
    out = [0.0] * FRAMES
    for start in (0, 1, 2, 3):
        first = int(start * RATE / 2)
        phase = 0.0
        for i in range(int(0.4 * RATE)):
            t = i / RATE
            phase += 2 * math.pi * (48 + 90 * math.exp(-t * 30)) / RATE
            out[first + i] += math.exp(-t * 7) * math.sin(phase)
    return out


def sounds():
    guitar = formants(bump(400, 0.9, 1.0), bump(2700, 0.55, 5.0))
    voice = formants(bump(650, 0.5, 1.0), bump(2700, 0.4, 6.0))
    soft = formants(bump(450, 1.0, 1.0), floor=0.02)
    dark = formants(bump(220, 0.9, 1.0), floor=0.01)
    chord = lambda roots, shape, n: [p for r in roots for p in partials(r, n, shape)]
    yield "Kick", 0.55, kick()
    snare = noise((1, 3), 0.07, 900, 6000, 1)
    body = tones([(b, 0.5, [(190.0, 0.8)]) for b in (1, 3)], lambda t, _: math.exp(-18 * t))
    yield "Snare", 0.35, [a + b for a, b in zip(snare, body)]
    yield "Hats", 0.14, noise([b / 2 for b in range(8)], 0.025, 6500, 9800, 2)
    yield "Bass", 0.4, tones([(b, 1, partials(f, 6, formants(bump(90, 1.2, 1.0), floor=0.02)))
                              for b, f in enumerate((55.0, 55.0, 65.41, 73.42))], held)
    yield "Guitar", 0.38, tones([(b, 1, chord(c, guitar, 22)) for b, c in
                                 enumerate([(196.0, 246.94, 293.66)] * 2 + [(174.61, 220.0, 261.63)] * 2)], pluck)
    yield "Keys", 0.3, tones([(b, 2, chord((261.63, 329.63, 392.0), soft, 5)) for b in (0, 2)], held)
    yield "Pad", 0.22, tones([(0, 4, chord((130.81, 196.0), dark, 6))], held)
    yield "Vocal", 0.36, tones([(b, l, partials(f, 20, voice)) for b, l, f in
                                ((0, 1.5, 329.63), (1.5, 0.5, 293.66), (2, 2, 246.94))], held, vibrato=0.006)
    yield "Lead", 0.16, tones([(b / 2, 0.5, partials(f, 8, lambda hz: 1.0)) for b, f in
                               enumerate((880.0, 987.77, 1174.66, 987.77, 880.0, 783.99, 880.0, 1174.66))], pluck)
    yield "Strings", 0.25, tones([(0, 4, chord((392.0, 493.88), lambda hz: 1.0, 8))], held)


def write_wav(path, peak, samples):
    top = max(abs(s) for s in samples)
    edge = lambda i: min(1.0, i / 60, (FRAMES - 1 - i) / 60)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(32767 * peak * edge(i) * s / top)) for i, s in enumerate(samples)))


COLOURS = {"Kick": 0xffff7a6b, "Snare": 0xffffa24d, "Hats": 0xfff2c84b, "Bass": 0xff7fd962, "Guitar": 0xffffb454,
           "Keys": 0xff4fc1ff, "Pad": 0xff8f9bff, "Vocal": 0xffe47bd0, "Lead": 0xff49d6c0, "Strings": 0xffb58cff}


def write_project(bundle, wanted):
    root = HERE / bundle
    (root / "Audio").mkdir(parents=True, exist_ok=True)
    base = json.loads((HERE / "cross-track-lanes.agsproj" / "project.json").read_text())
    by_type = {}
    for node in base["nodes"]:
        by_type.setdefault(node["type"], node)

    nodes, cables, macros, tracks = [], [], [], []
    fresh = lambda name: str(uuid.uuid5(uuid.NAMESPACE_URL, "eq-compare-band/" + name))

    def node(kind, name, x, y):
        made = json.loads(json.dumps(by_type[kind]))
        made.update(id=len(nodes) + 1, uuid=fresh(kind + "/" + name), position={"x": x, "y": y})
        made["params"]["bypassed"] = False
        nodes.append(made)
        return made

    def stereo(a, b):
        right = lambda n, out: 4 if n["type"] == "Channel Strip" else 1
        cables.append({"src": a["id"], "srcPort": 0, "dst": b["id"], "dstPort": 0, "isMidi": False})
        cables.append({"src": a["id"], "srcPort": right(a, True), "dst": b["id"], "dstPort": right(b, False),
                       "isMidi": False})

    output = node("Audio Output", "out", 2560, 260)
    output["params"] = {}
    master = node("Master", "master", 2200, 260)
    stereo(master, output)
    bus = None
    if "Keys" in wanted:
        bus = node("Channel Strip", "Synths", 1720, 260)
        bus["state"].update(isBus=True, name="Synths")
        stereo(bus, master)

    folder = {"id": 1, "kind": 3, "name": "Drums", "colourArgb": 0xffff7a6b, "muted": False, "soloed": False,
              "armed": False, "bindingUuid": "", "clips": []}
    if "Kick" in wanted:
        tracks.append(folder)
    clip_id = 1
    for i, (name, peak, samples) in enumerate(s for s in sounds() if s[0] in wanted):
        write_wav(root / "Audio" / (name.lower() + ".wav"), peak, samples)
        # The Guitar's channel stands open in a row of its own, with its EQ card in reach; the others are folded above it.
        place = i if name != "Guitar" and i < 4 else i - 1
        x, y = (40, 260) if name == "Guitar" else (40 + 320 * (place % 5), 20 + 110 * (place // 5))
        source = node("Track Audio", name, x, y)
        eq = node("Parametric EQ", name, x + 320, y)
        strip = node("Channel Strip", name, x + 920, y)
        port = node("Macro Out", name, x + 1240, y)
        for a, b in ((source, eq), (eq, strip), (strip, port), (port, bus if bus and name in ("Keys", "Pad") else master)):
            stereo(a, b)
        if name == "Guitar":
            eq["params"].update(band2On=True, band2Freq=180.0, band2Gain=-3.0, band4On=True, band4Freq=9000.0,
                                band4Gain=2.0)
        macros.append({"id": fresh("macro/" + name), "name": name, "colour": "%08x" % COLOURS[name],
                       "collapsed": name != "Guitar", "bounds": {"x": x, "y": y, "w": 280, "h": 90},
                       "members": [n["uuid"] for n in (source, eq, strip, port)],
                       "ports": [{"nodeUuid": port["uuid"], "isInput": False, "name": "Output", "order": 0,
                                  "kind": "audioCV"}]})
        first, last = (2 * BEATS, 3 * BEATS) if name == "Strings" else (0, BEATS)
        clips = []
        for beat in range(first, last, 4):
            clips.append({"id": clip_id, "name": name, "startBeat": float(beat), "lengthBeats": 4.0, "muted": False,
                          "notes": [], "assetRef": "Audio/%s.wav" % name.lower(), "gainDb": 0.0, "fadeInBeats": 0.0,
                          "fadeOutBeats": 0.0, "sourceStartSeconds": 0.0})
            clip_id += 1
        track = {"id": len(tracks) + 1, "kind": 1, "name": name, "colourArgb": COLOURS[name], "muted": False,
                 "soloed": False, "armed": False, "bindingUuid": source["uuid"], "clips": clips, "lanes": []}
        if name in ("Kick", "Snare", "Hats"):
            track["folder"] = 1
        tracks.append(track)

    base.update(nodes=nodes, connections=cables, modulations=[], macros=macros)
    base["timeline"].update(tracks=tracks, nextTrackId=len(tracks) + 1, nextClipId=clip_id, nextLaneId=1)
    base["transport"].update(loopStartBeat=0.0, loopEndBeat=float(BEATS), loopEnabled=True)
    (root / "project.json").write_text(json.dumps(base, separators=(",", ":")))


def main():
    write_project("eq-compare-band.agsproj", list(COLOURS))
    write_project("eq-compare-alone.agsproj", ["Guitar"])


if __name__ == "__main__":
    main()
