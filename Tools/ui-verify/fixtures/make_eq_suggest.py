#!/usr/bin/env python3
"""Writes the two projects for the quieter states of the EQ window's Suggest, from the tracks of make_eq_compare_band.py.
eq-suggest-held.agsproj is the Pad by itself, two held notes: single partials are no fault of the sound, so there is
nothing to suggest. eq-suggest-full.agsproj is the Guitar by itself with all 24 bands of its EQ in use. Standard library
only."""
import json

import make_eq_compare_band as band


def change(bundle, edit):
    path = band.HERE / bundle / "project.json"
    project = json.loads(path.read_text())
    edit(project)
    path.write_text(json.dumps(project, separators=(",", ":")))


def main():
    band.write_project("eq-suggest-held.agsproj", ["Pad"])
    band.write_project("eq-suggest-full.agsproj", ["Guitar"])

    def open_channel(project):
        for macro in project["macros"]:
            macro["collapsed"] = False

    def fill(project):
        eq = next(n for n in project["nodes"] if n["type"] == "Parametric EQ")
        for i in range(1, 25):
            eq["params"].update({"band%dOn" % i: True, "band%dFreq" % i: round(40.0 * 1.3 ** (i - 1), 1),
                                 "band%dGain" % i: 1.5 if i % 2 else -1.5})

    change("eq-suggest-held.agsproj", open_channel)
    change("eq-suggest-full.agsproj", fill)


if __name__ == "__main__":
    main()
