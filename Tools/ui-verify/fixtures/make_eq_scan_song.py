#!/usr/bin/env python3
"""Writes the two songs the EQ window's Scan song is checked on, from dynamic-eq-kick-and-bass.agsproj (a kick from a
drum kit and a bass from an oscillator, each with an EQ). eq-scan-song.agsproj has 64 bars in sections: Bass plays
nearly throughout, Kick comes and goes eleven times under it, Keys three times, and Hats only play far above them all.
eq-scan-calm.agsproj is its Bass and Hats alone, where nothing clashes. No audio files. Standard library only."""
import json
import uuid
from pathlib import Path

HERE = Path(__file__).parent
BAR = 4.0
KICK = [(5, 8), (11, 11), (13, 14), (17, 24), (27, 28), (31, 32), (35, 36), (39, 46), (49, 50), (53, 56), (59, 60)]
KEYS = [(9, 10), (33, 34), (57, 57)]
SECTIONS = [("Intro", 8, (1,)), ("Verse", 16, (9,)), ("Chorus", 16, (25,)), ("Bridge", 12, (41,)), ("Outro", 12, (53,))]


def write(bundle, wanted):
    base = json.loads((HERE / "dynamic-eq-kick-and-bass.agsproj" / "project.json").read_text())
    drums, bass = base["timeline"]["tracks"]
    chains = {name: (drums, base["macros"][0]) for name in ("Kick", "Hats")}
    by_uuid = {n["uuid"]: n for n in base["nodes"]}
    fixed = [n for n in base["nodes"] if n["type"] in ("Audio Output", "Master")]
    nodes, cables, mods, macros, tracks = list(fixed), [], [], [], []
    next_id = [100, 1, 1]

    def take(slot):
        next_id[slot] += 1
        return next_id[slot]

    def spans(name):
        return {"Kick": KICK, "Keys": KEYS, "Bass": [(3, 8), (9, 24), (25, 40), (41, 52), (53, 62)]}.get(
            name, [(1, 8), (9, 24), (25, 40), (41, 52), (53, 64)])

    def notes(name, bars):
        if name == "Kick":
            return [(beat, 0.25, 36, 115) for beat in range(int(bars * BAR))]
        if name == "Hats":
            return [(half / 2, 0.25, 42, 90) for half in range(int(bars * BAR * 2))]
        root = 33 if name == "Bass" else 45
        return [(bar * BAR, 3.95, root + (0, 0, -4, -2)[bar % 4], 100) for bar in range(int(bars))]

    colours = {"Kick": 0xffff7a6b, "Bass": 0xff7fd962, "Keys": 0xff4fc1ff, "Hats": 0xfff2c84b}
    for row, name in enumerate(wanted):
        track, macro = chains.get(name, (bass, base["macros"][1]))
        members = {u: by_uuid[u] for u in macro["members"]}
        node_ids, uuids = {}, {}
        for old, source in members.items():
            node = json.loads(json.dumps(source))
            node["id"] = node_ids[source["id"]] = take(0)
            node["uuid"] = uuids[old] = str(uuid.uuid5(uuid.NAMESPACE_URL, "eq-scan-song/%s/%s" % (name, old)))
            node["position"]["y"] += 0 if name == "Bass" else 700 * (row + 1)
            node["params"]["bypassed"] = False
            nodes.append(node)
        for cable in base["connections"]:
            # Not the cables of the attenuverter, which loading makes again from the modulation.
            if cable["src"] in node_ids and (cable["dst"] in node_ids or cable["dst"] == fixed[-1]["id"]):
                cables.append(dict(cable, src=node_ids[cable["src"]], dst=node_ids.get(cable["dst"], cable["dst"])))
        for mod in base["modulations"]:
            if mod["source"] in node_ids:
                mods.append(dict(mod, source=node_ids[mod["source"]], dest=node_ids[mod["dest"]]))
        made = json.loads(json.dumps(macro))
        made.update(id=str(uuid.uuid5(uuid.NAMESPACE_URL, "eq-scan-song/macro/" + name)), name=name,
                    colour="%08x" % colours[name], collapsed=name != "Bass", members=[uuids[u] for u in macro["members"]])
        made["bounds"] = {"x": 112 + 320 * (row if name != "Bass" else 0), "y": 944 if name != "Bass" else 1072,
                          "w": 280, "h": 90}
        for port in made["ports"]:
            port["nodeUuid"] = uuids[port["nodeUuid"]]
        macros.append(made)
        clips = []
        for first, last in spans(name):
            clip = {k: v for k, v in track["clips"][0].items() if k not in ("linkGroup", "notes")}
            clip.update(id=take(1), name=name, startBeat=(first - 1) * BAR, lengthBeats=(last - first + 1) * BAR)
            clip["notes"] = [{"id": take(2), "startBeat": s, "lengthBeats": l, "pitch": p, "velocity": v, "channel": 1,
                              "muted": False} for s, l, p, v in notes(name, last - first + 1)]
            clips.append(clip)
        tracks.append(dict(track, id=row + 1, name=name, colourArgb=colours[name], clips=clips,
                           bindingUuid=uuids[track["bindingUuid"]]))

    base.update(nodes=nodes, connections=[c for c in base["connections"] if c["src"] == fixed[-1]["id"]] + cables,
                modulations=mods, macros=macros)
    sections, ident = [], 0
    for name, bars, starts in SECTIONS:
        ident += 2
        sections.append({"id": ident - 1, "name": name, "colourArgb": 0xff8f9bff, "lengthBeats": bars * BAR,
                         "placements": [{"id": ident + 100 * i, "startBeat": (start - 1) * BAR}
                                        for i, start in enumerate(starts)]})
    base["timeline"].update(tracks=tracks, sections=sections, nextSectionId=ident + 1, nextTrackId=len(tracks) + 1,
                            nextClipId=next_id[1] + 1, nextNoteId=next_id[2] + 1)
    base["transport"].update(loopStartBeat=0.0, loopEndBeat=16.0, loopEnabled=False)
    root = HERE / bundle
    root.mkdir(exist_ok=True)
    (root / "project.json").write_text(json.dumps(base, separators=(",", ":")))


if __name__ == "__main__":
    write("eq-scan-song.agsproj", ["Kick", "Bass", "Keys", "Hats"])
    write("eq-scan-calm.agsproj", ["Bass", "Hats"])
