// The rows of a MIDI track's Input picker (docs/timeline/tracks.md#the-input-row): devices and canvas modules under
// their own headings, which one is ticked, a missing one, and how modules of one name are told apart.
#include "../Graph/ModMatrixPickerFirstRow.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CableColour.h"
#include "UI/Graph/FamilyIcon.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"
#include "UI/Timeline/TimelineRoutingPane/MidiInputPicker.h"
#include <gtest/gtest.h>

namespace {

using synth::ui::buildMidiInputPicker;
using synth::ui::collectMidiInputChoices;
using Input = synth::ui::TrackHeaderHost::MidiInputDevice;
using Names = std::vector<juce::String>;

synth::Track recordingFrom(const juce::String& id, const juce::String& name) {
    synth::Track track;
    track.midiInputId = id;
    track.midiInputName = name;
    return track;
}

const std::vector<Input> kInputs{{"dev-a", "Keystation 49"},
                                 {"canvas:1", "Sequencer", true, "Verse"},
                                 {"canvas:2", "Sequencer", true, "Chorus"},
                                 {"canvas:3", "MIDI Keyboard", true, "Verse"}};

} // namespace

TEST(MidiInputPickerTest, DevicesAndCanvasModulesSitUnderTheirOwnHeadings) {
    auto picker = buildMidiInputPicker(collectMidiInputChoices(recordingFrom("canvas:2", "Sequencer"), kInputs), {});
    EXPECT_EQ(picker->getVisibleRowNamesForTest().size(), 7u) << "five choices and two headings";
    EXPECT_EQ(picker->getVisibleItemTextsForTest(),
              (Names{"All MIDI inputs", "Keystation 49", "Sequencer", "Sequencer", "MIDI Keyboard"}));
    for (int i = 0; i < 5; ++i)
        EXPECT_EQ(picker->isVisibleItemTickedForTest(i), i == 3) << i;
}

TEST(MidiInputPickerTest, ModulesOfOneNameShowTheirMacroAndEveryModuleIsFoundByIt) {
    const auto choices = collectMidiInputChoices({}, kInputs);
    std::vector<juce::String> hints;
    for (const auto& item : choices.items)
        if (item.familyIcon.has_value())
            hints.push_back(item.hint);
    EXPECT_EQ(hints, (Names{"Verse", "Chorus", ""}));

    Input picked;
    auto picker = buildMidiInputPicker(choices, [&](const Input& input) { picked = input; });
    picker->setSearchTextForTest("chorus");
    ASSERT_EQ(picker->getVisibleItemTextsForTest(), (Names{"Sequencer"}));
    picker->chooseVisibleItemForTest(0);
    EXPECT_EQ(picked.identifier, "canvas:2");
    EXPECT_TRUE(picked.onCanvas);
}

TEST(MidiInputPickerTest, EmptySectionsSaySoAndCannotBePicked) {
    bool called = false;
    auto picker = buildMidiInputPicker(collectMidiInputChoices({}, {}), [&](const Input&) { called = true; });
    EXPECT_EQ(picker->getVisibleItemTextsForTest(),
              (Names{"All MIDI inputs", "No MIDI inputs connected", "Nothing on the canvas plays notes"}));
    EXPECT_TRUE(picker->isVisibleItemPickableForTest(0));
    EXPECT_FALSE(picker->isVisibleItemPickableForTest(1));
    EXPECT_FALSE(picker->isVisibleItemPickableForTest(2));
    EXPECT_FALSE(called);
}

TEST(MidiInputPickerTest, OpensAtItsFirstRowHoweverManyInputsThereAre) {
    std::vector<Input> many;
    for (int i = 0; i < 40; ++i)
        many.push_back({(i % 2 ? "canvas:" : "dev-") + juce::String(i), "Input " + juce::String(i), i % 2 == 1, {}});
    auto picker = buildMidiInputPicker(collectMidiInputChoices(recordingFrom("canvas:39", "Input 39"), many), {});
    first_row_test::expectOpensAtFirstRow(*picker, "MIDI input");
}

// The list is a popover, whose muted text colour is not the one the icon library tints with.
TEST(MidiInputPickerTest, ACanvasModulesIconKeepsItsFamilyColourInsideThePopover) {
    synth::theme::AppLookAndFeel lf;
    for (const bool inPopover : {false, true}) {
        juce::Component row;
        row.setLookAndFeel(&lf);
        if (inPopover)
            synth::theme::markPopoverSurface(row);
        const auto family = synth::ui::ModuleCategory::Sequencing;
        const auto wanted = synth::theme::themeOf(row).colors.cableCategory[(size_t)family].withAlpha(1.0f);
        synth::ui::FamilyIcon icon;
        icon.set(family);
        // A software image, drawn to the end before it is read: Windows' native one fills its pixels later.
        juce::Image image(juce::Image::ARGB, 48, 48, true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            icon.paint(g, row, image.getBounds().toFloat());
        }
        bool found = false;
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 48; ++x)
                found = found || image.getPixelAt(x, y) == wanted;
        EXPECT_TRUE(found) << (inPopover ? "in the popover" : "on the page");
        row.setLookAndFeel(nullptr);
    }
}
