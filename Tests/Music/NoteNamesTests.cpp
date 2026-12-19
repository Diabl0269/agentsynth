// Concern: middle C (MIDI 60) is "C3" on every surface that names or reads a note (bug kind sibling-gap).
// One case walks each formatter and typed-name parser the app has; a second scans Source/ so a new surface cannot
// bring its own octave arithmetic or JUCE's getMidiNoteName instead of Music/NoteNames.h.
#include "Modules/DrumKit/DrumKitPads.h"
#include "Modules/Sampler/SamplerNoteNames.h"
#include "Modules/Sampler/SamplerRegionEdit.h"
#include "Music/NoteNames.h"
#include "TestPaths.h"
#include "UI/ModuleViews/ShapeEditor/PitchGrid.h"
#include "UI/ModuleViews/StepGrid/StepGridModel.h"
#include "UI/PianoRoll/NoteAccessibilityText.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include <gtest/gtest.h>

namespace {
constexpr int kMiddleC = 60;
} // namespace

TEST(NoteNames, MiddleCIsC3OnEveryNoteNameSurface) {
    // Formatters.
    EXPECT_EQ(synth::noteNameWithOctave(kMiddleC), "C3");
    EXPECT_EQ(synth::ui::stepgrid::noteName(kMiddleC), "C3");
    EXPECT_EQ(synth::drums::noteName(kMiddleC), "C3");
    EXPECT_EQ(synth::sampler::keyName(kMiddleC), "C3");
    EXPECT_EQ(synth::ui::pitchgrid::noteName(kMiddleC), "C3") << "shape editor pitch grid, key strip, cutoff readout";
    EXPECT_EQ(synth::ui::describeNotePitch(kMiddleC), "C3") << "piano roll screen-reader text";
    using Mode = synth::ui::PianoRollComponent::KeyLabelMode;
    EXPECT_EQ(synth::ui::PianoRollComponent::keyLabelFor(kMiddleC, Mode::AllNotes, 12), "C3");
    EXPECT_EQ(synth::ui::PianoRollComponent::keyLabelFor(kMiddleC, Mode::OctavesOnly, 12), "C3");

    // The same names across the whole range, so no surface differs by an octave anywhere.
    for (int pitch = 0; pitch < 128; ++pitch) {
        const auto expected = synth::noteNameWithOctave(pitch);
        EXPECT_EQ(synth::ui::stepgrid::noteName(pitch), expected) << pitch;
        EXPECT_EQ(synth::drums::noteName(pitch), expected) << pitch;
        EXPECT_EQ(synth::sampler::keyName(pitch), expected) << pitch;
        EXPECT_EQ(synth::ui::pitchgrid::noteName(pitch), expected) << pitch;
        EXPECT_EQ(synth::ui::describeNotePitch(pitch), expected) << pitch;
        const auto label = synth::ui::PianoRollComponent::keyLabelFor(pitch, Mode::AllNotes, 12);
        EXPECT_EQ(label, expected) << pitch;
    }

    // Parsers: a typed "C3" is 60 everywhere, and every name the formatters make parses back.
    EXPECT_EQ(synth::parseNoteName("C3"), kMiddleC);
    EXPECT_EQ(synth::drums::parseNote("C3"), kMiddleC);
    EXPECT_EQ(synth::sampler::parseNoteName("C3", synth::kMiddleCOctave), kMiddleC);
    for (int pitch = 0; pitch < 128; ++pitch) {
        const auto name = synth::noteNameWithOctave(pitch);
        EXPECT_EQ(synth::parseNoteName(name.toStdString()), pitch) << name;
        EXPECT_EQ(synth::drums::parseNote(name), pitch) << name;
        EXPECT_EQ(synth::sampler::parseNoteName(name, synth::kMiddleCOctave), pitch) << name;
    }
}

TEST(NoteNames, NoSourceFileMakesItsOwnNoteNameOctave) {
    const juce::File source = juce::File(TESTS_ROOT_DIR).getParentDirectory().getChildFile("Source");
    ASSERT_TRUE(source.isDirectory());
    int scanned = 0;
    for (const auto& file : source.findChildFiles(juce::File::findFiles, true, "*.cpp;*.h")) {
        if (file.getFileName() == "NoteNames.h")
            continue;
        ++scanned;
        const auto text = file.loadFileAsString();
        // Octave arithmetic on a pitch ("pitch / 12 - 1") and JUCE's own namer (its octave argument is a second
        // convention) belong in Music/NoteNames.h only.
        EXPECT_FALSE(text.contains("getMidiNoteName(")) << file.getFullPathName() << " names notes by itself";
        EXPECT_FALSE(text.contains("/ 12 - 1;") || text.contains("/ 12 - 2)") || text.contains("/ 12 - 2;"))
            << file.getFullPathName() << " does its own note octave arithmetic";
    }
    EXPECT_GT(scanned, 500) << "the scan found no sources; is TESTS_ROOT_DIR right?";
}
