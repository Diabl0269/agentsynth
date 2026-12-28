#pragma once

// A piano roll on a messy hummed clip with a real transport, for the offered-fix tests. Header-only.

#include "../../Timeline/MessyHum.h"
#include "PianoRollTestHelpers.h"
#include "Transport/TransportService.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollFixes.h"

using Chip = PianoRollComponent::HeaderButtonId;
using synth::ui::FixLights;
using synth::ui::PianoRollFixes;

struct OfferFixture {
    synth::TransportService transport; // outlives the roll
    PianoRollFixture f;
    synth::TrackId track = f.doc.addTrack(TrackKind::Midi, "Hum");
    ClipId clip;

    explicit OfferFixture(bool withSongKey = true, synth::melody::HumTake take = synth::test::messyHum()) {
        if (withSongKey)
            transport.setSongKey(synth::test::kAMinor);
        clip = synth::test::addHummedClip(f.doc, track, take);
        f.roll.setTransport(&transport);
        f.roll.setSize(1100, 260);
        f.open(clip);
    }

    PianoRollFixes& fixes() { return f.roll.getFixes(); }
    const synth::Clip& clipNow() const { return *f.doc.getClip(clip); }
    void offer() { fixes().offer({}); }
    void click(Chip chip) { f.roll.getHeaderChipButtonForTest(chip)->onClick(); }
    void undo() {
        f.undo.undo();
        f.roll.refreshFromDoc();
    }
    void point(Chip chip) { f.roll.mouseMove(hover(f.roll, centreOf(f.roll.getHeaderChipBounds(chip)))); }
    void pointAway() { f.roll.mouseMove(hover(f.roll, {600.0f, 150.0f})); }
    std::vector<bool> lit() {
        return {fixes().isLit(Chip::Quantise), fixes().isLit(Chip::QuantisePitches), fixes().isLit(Chip::Functions),
                fixes().isLit(Chip::Scale)};
    }
    std::vector<synth::MidiNote> notes() const { return clipNow().notes; }
};

inline bool sameNotes(const std::vector<synth::MidiNote>& a, const std::vector<synth::MidiNote>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
        return x.id == y.id && x.pitch == y.pitch && x.startBeat == y.startBeat && x.lengthBeats == y.lengthBeats;
    });
}
