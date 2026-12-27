#!/usr/bin/env python3
"""Writes the projects and the audio behind the Fix clip scenarios: fix-clip.agsproj (a hummed clip in A minor),
fix-clip-no-key.agsproj (the same with no song key), fix-several-clips.agsproj (that clip twice, beside a drum clip) and
hum-messy.agsproj (a synthetic hum to convert). The hum has an out-of-key note, an octave jump and a stray. Standard
library only; it starts from quantize-groove, drum-kit-track-clip and hum-melody."""
import copy
import json
from pathlib import Path

import make_hum_wav

HERE = Path(__file__).parent
A_MINOR = {"root": 9, "mask": 1453, "name": "Natural Minor"}
SECONDS_PER_BEAT = 0.5
# Beat, length in beats, pitch. Convert gives a note at -20 dB velocity 105.
SUNG = [(0.06, 0.8, 57), (1.03, 0.45, 58), (1.56, 0.4, 60), (2.05, 0.8, 64), (3.07, 0.4, 62), (3.56, 0.4, 76),
        (4.02, 0.8, 60), (5.06, 0.1, 66), (5.55, 0.4, 59), (6.04, 0.8, 57)]


def hummed_clip(clip_id, first_note, start, name):
    notes = [{"id": first_note + i, "startBeat": b, "lengthBeats": n, "pitch": p, "velocity": 105, "channel": 1,
              "muted": False} for i, (b, n, p) in enumerate(SUNG)]
    take = {"secondsPerBeat": SECONDS_PER_BEAT, "lengthBeats": 8.0,
            "settings": {"tuning": False, "cleanUp": False, "octaves": False, "gridBeats": 0.25, "gridAmount": 0.0},
            "notes": [[b * SECONDS_PER_BEAT, (b + n) * SECONDS_PER_BEAT, float(p), -20.0] for b, n, p in SUNG]}
    return {"id": clip_id, "name": name, "startBeat": start, "lengthBeats": 8.0, "muted": False, "notes": notes,
            "humTake": take}


def load(name):
    return json.loads((HERE / f"{name}.agsproj" / "project.json").read_text())


def save(name, project):
    target = HERE / f"{name}.agsproj"
    target.mkdir(exist_ok=True)
    (target / "project.json").write_text(json.dumps(project, indent=2) + "\n")


def one_clip(key):
    project = load("quantize-groove")
    timeline = project["timeline"]
    timeline["tracks"][0]["name"] = "Hum"
    timeline["tracks"][0]["clips"] = [hummed_clip(1, 1, 0.0, "Hum take melody")]
    timeline["nextClipId"], timeline["nextNoteId"] = 2, 1 + len(SUNG)
    if key:
        project["transport"]["songKey"] = A_MINOR
    return project


def several_clips():
    project = load("drum-kit-track-clip")
    timeline = project["timeline"]
    timeline["tracks"][0]["clips"][0]["notes"] = [
        {"id": 1 + i, "startBeat": i + 0.1, "lengthBeats": 0.25, "pitch": 36, "velocity": 100, "channel": 1,
         "muted": False} for i in range(4)]
    track = copy.deepcopy(one_clip(True)["timeline"]["tracks"][0])
    count = len(SUNG)
    track["id"] = 2
    track["clips"] = [hummed_clip(2, 5, 0.0, "Verse"), hummed_clip(3, 5 + count, 8.0, "Chorus")]
    timeline["tracks"].append(track)
    timeline["nextTrackId"], timeline["nextClipId"], timeline["nextNoteId"] = 3, 4, 5 + 2 * count
    project["transport"]["songKey"] = A_MINOR
    return project


def main():
    save("fix-clip", one_clip(True))
    save("fix-clip-no-key", one_clip(False))
    save("fix-several-clips", several_clips())
    messy = load("hum-melody")
    messy["transport"]["songKey"] = A_MINOR
    save("hum-messy", messy)
    sung = [(b * SECONDS_PER_BEAT, n * SECONDS_PER_BEAT, p) for b, n, p in SUNG]
    make_hum_wav.write_wav(HERE / "hum-messy.agsproj" / "Audio" / "hum.wav", make_hum_wav.render_sung(sung, 4.0))


if __name__ == "__main__":
    main()
