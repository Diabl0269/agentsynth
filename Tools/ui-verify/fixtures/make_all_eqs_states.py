#!/usr/bin/env python3
"""Writes all-eqs-states.agsproj, the song the All EQs window's list is checked on: a folder (Drums: Kick, Snare), a
track with two EQs (Guitar), a track with none (Strings), a track whose EQ is switched off (Bass), a track with a very
long name, a bus and twenty more tracks, so the list scrolls. Guitar and Kick stand open in rows of their own, with their
EQ cards in reach; the others are folded. No audio. The modules are copied from cross-track-lanes.agsproj. Standard
library only."""
import json
import uuid
from pathlib import Path

HERE = Path(__file__).parent
LONG = "Backing Vocals Harmony Stack Left And Right Doubled"


def main():
    base = json.loads((HERE / "cross-track-lanes.agsproj" / "project.json").read_text())
    by_type = {}
    for node in base["nodes"]:
        by_type.setdefault(node["type"], node)
    nodes, cables, macros, tracks = [], [], [], []
    fresh = lambda name: str(uuid.uuid5(uuid.NAMESPACE_URL, "all-eqs-states/" + name))

    def node(kind, name, x, y):
        made = json.loads(json.dumps(by_type[kind]))
        made.update(id=len(nodes) + 1, uuid=fresh(kind + "/" + name), position={"x": x, "y": y})
        made.setdefault("params", {})["bypassed"] = False
        nodes.append(made)
        return made

    def stereo(a, b):
        right = lambda n: 4 if n["type"] == "Channel Strip" else 1
        for src, dst in ((0, 0), (right(a), right(b))):
            cables.append({"src": a["id"], "srcPort": src, "dst": b["id"], "dstPort": dst, "isMidi": False})

    output = node("Audio Output", "out", 2560, 260)
    output["params"] = {}
    master = node("Master", "master", 2200, 260)
    stereo(master, output)
    bus = node("Channel Strip", "Synths", 1720, 260)
    bus["state"].update(isBus=True, name="Synths")
    stereo(bus, master)

    tracks.append({"id": 1, "kind": 3, "name": "Drums", "colourArgb": 0xffff7a6b, "muted": False, "soloed": False,
                   "armed": False, "bindingUuid": "", "clips": []})
    names = ["Kick", "Snare", "Bass", "Guitar", "Strings", LONG, "Keys"] + ["Layer %d" % i for i in range(1, 21)]
    colours = [0xffff7a6b, 0xffffa24d, 0xff7fd962, 0xffffb454, 0xffb58cff, 0xffe47bd0, 0xff4fc1ff]
    folded = 0
    for i, name in enumerate(names):
        colour = colours[i % len(colours)]
        if name == "Guitar":
            x, y = 40, 260
        elif name == "Kick":
            x, y = 40, 560
        else:
            x, y = 40 + 320 * (folded % 5), 900 + 110 * (folded // 5)
            folded += 1
        source = node("Track Audio", name, x, y)
        chain = [source]
        if name != "Strings":
            chain.append(node("Parametric EQ", name, x + 320, y))
        if name == "Guitar":
            chain.append(node("Parametric EQ", name + " second", x + 620, y))
        if name == "Bass":
            chain[1]["params"]["bypassed"] = True
        strip = node("Channel Strip", name, x + 920, y)
        port = node("Macro Out", name, x + 1240, y)
        chain += [strip, port, bus if name == "Keys" else master]
        for a, b in zip(chain, chain[1:]):
            stereo(a, b)
        macros.append({"id": fresh("macro/" + name), "name": name, "colour": "%08x" % colour,
                       "collapsed": name not in ("Guitar", "Kick"), "bounds": {"x": x, "y": y, "w": 280, "h": 90},
                       "members": [n["uuid"] for n in chain[:-1]],
                       "ports": [{"nodeUuid": port["uuid"], "isInput": False, "name": "Output", "order": 0,
                                  "kind": "audioCV"}]})
        track = {"id": len(tracks) + 1, "kind": 1, "name": name, "colourArgb": colour, "muted": False, "soloed": False,
                 "armed": False, "bindingUuid": source["uuid"], "clips": [], "lanes": []}
        if name in ("Kick", "Snare"):
            track["folder"] = 1
        tracks.append(track)

    base.update(nodes=nodes, connections=cables, modulations=[], macros=macros)
    base["timeline"].update(tracks=tracks, nextTrackId=len(tracks) + 1, nextClipId=1, nextLaneId=1)
    root = HERE / "all-eqs-states.agsproj"
    root.mkdir(exist_ok=True)
    (root / "project.json").write_text(json.dumps(base, separators=(",", ":")))


if __name__ == "__main__":
    main()
