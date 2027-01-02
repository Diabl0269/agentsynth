// The notes of a playing module on its maps: a named dot for each held note on the snapshots map and on the Filter's
// own, gone when the note ends, and no frames while nothing sounds.
#include "SnapshotsNotesCardRig.h"
#include "UI/Graph/PortPanel/NotePitchHooks.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/FilterShapesAdapter.h"
#include <algorithm>

using namespace snapshot_test;

namespace {

constexpr int kLow = 48, kHigh = 52;

juce::StringArray namesOf(const std::vector<synth::ui::MorphMapNotes::Drawn>& notes) {
    juce::StringArray names;
    for (const auto& n : notes)
        if (!n.leaving)
            names.add(n.name + " on " + juce::String(n.shape));
    names.sort(false);
    return names;
}

class NoteDotsOn : public ::testing::TestWithParam<const char*> {};

} // namespace

TEST_P(NoteDotsOn, HeldNotesAreOnTheirSnapshotsAndGoWhenTheyEnd) {
    NotesRig rig(GetParam());
    rig.open();
    rig.clickMode(Mode::ByHand);
    rig.clickKey(kLow);
    rig.clickKey(kHigh), rig.clickKey(kHigh);
    rig.setMode(Mode::ByHand); // no glide, so a dot is at once where it goes
    rig.play({}, 4);
    EXPECT_TRUE(rig.dots().empty()) << "nothing sounds yet";
    rig.play(NotesRig::on({kLow, kHigh}), 8);
    EXPECT_EQ(namesOf(rig.dots()), (juce::StringArray{"C2 on 0", "E2 on 1"}));
    for (const auto& n : rig.dots())
        EXPECT_LT(n.centre().getDistanceFrom(rig.panel().map().getDotCentre(n.shape)), 45.0f) << n.name;
    rig.play(NotesRig::off({kLow}), 4);
    for (int i = 0; i < 200 && rig.dots().size() > 1; ++i)
        rig.play({}, 8);
    EXPECT_EQ(namesOf(rig.dots()), juce::StringArray{"E2 on 1"}) << "the note that ended has gone";
}

INSTANTIATE_TEST_SUITE_P(Modules, NoteDotsOn, ::testing::Values("Noise", "VCA", "ADSR", "Filter"),
                         [](const auto& info) { return std::string(info.param); });

// The Oscillator before the Filter never stops, and Random makes no Pitch cable: only the keys tell a note from none.
TEST(SnapshotsNoteDots, RandomOnARunningOscillatorShowsOnlyHeldKeys) {
    NotesRig rig("Filter");
    rig.open();
    rig.clickMode(Mode::Random);
    ASSERT_EQ(rig.pitchCables(), 0);
    rig.play({}, 20);
    EXPECT_TRUE(rig.dots().empty()) << "no key is down";
    rig.play(NotesRig::on({kLow}), 8);
    EXPECT_EQ(rig.dots().size(), 1u);
    rig.play(NotesRig::off({kLow}), 4);
    for (int i = 0; i < 200 && !rig.dots().empty(); ++i)
        rig.play({}, 8);
    EXPECT_TRUE(rig.dots().empty());
}

TEST(SnapshotsNoteDots, TheFiltersOwnShapesLoseANoteWithItsKey) {
    NotesRig rig("Filter");
    auto& filter = dynamic_cast<FilterModule&>(rig.module());
    auto& type = rig.param("filterType");
    type.setValueNotifyingHost(type.convertTo0to1((float)FilterModule::kCustomTypeIndex));
    synth::ui::FilterShapesAdapter shapes(filter, &rig.undo, rig.engine.getGraph(), rig.subject, "Filter");
    shapes.setPitchHooks(synth::ui::notePitchHooks(rig.editor, rig.subject));
    synth::MorphPerNote perNote;
    perNote.mode = Mode::ByPitch;
    shapes.setPerNoteConnectingPitch(perNote);
    const auto sounding = [&] {
        shapes.pollHeldNotes();
        const auto dots = shapes.noteDots();
        return std::count_if(dots.begin(), dots.end(), [](const auto& d) { return d.sounding; });
    };
    rig.play(NotesRig::on({kLow, kHigh}), 8);
    EXPECT_EQ(sounding(), 2);
    rig.play(NotesRig::off({kLow}), 8);
    EXPECT_EQ(sounding(), 1);
    rig.play(NotesRig::off({kHigh}), 8);
    EXPECT_EQ(sounding(), 0);
}

TEST(SnapshotsNoteDots, AnUnassignedNoteFollowsTheRingWhileAnAssignedOneStays) {
    NotesRig rig("Noise");
    rig.open();
    rig.clickMode(Mode::ByHand);
    rig.clickKey(kLow);
    rig.setMode(Mode::ByHand);
    rig.play(NotesRig::on({kLow, kHigh}), 8);
    ASSERT_EQ(rig.dots().size(), 2u);
    const auto at = [&](int shape) {
        for (const auto& n : rig.dots())
            if (n.shape == shape)
                return n.at;
        return juce::Point<float>();
    };
    const auto assigned = at(0), free = at(-1);
    rig.param("snapX").setValueNotifyingHost(0.95f);
    rig.play({}, 12);
    EXPECT_GT(at(-1).x, free.x + 30.0f);
    EXPECT_LT(at(0).getDistanceFrom(assigned), 0.5f);
}

TEST(SnapshotsNoteDots, NothingSoundingRunsNoFrames) {
    NotesRig rig("Noise");
    rig.open();
    rig.clickMode(Mode::ByPitch);
    auto& pump = rig.panel().mapController().getFollowPump();
    for (int i = 0; i < 80; ++i)
        rig.play({}, 1);
    ASSERT_FALSE(pump.isRunning()) << "the ring rests, so the frames have stopped";
    const int frames = pump.framesRun();
    for (int i = 0; i < 20; ++i)
        rig.play({}, 1);
    EXPECT_EQ(pump.framesRun(), frames);
    rig.play(NotesRig::on({kLow}), 4);
    rig.play({}, 4);
    EXPECT_GT(pump.framesRun(), frames);
}
