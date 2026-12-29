// PressFocusSweepTests.cpp -- a left or right press on anything the keyboard can reach makes it what the keys act on
// (docs/development/accessibility.md, "A press moves the keys"), for the surfaces that paint their own cursor and can
// stand on their own: the card grids, the drum grid, the chat's name links and a bar's key
// ring. PressFocusTimelineSweepTests.cpp, PressFocusAppSweepTests.cpp and, for the curve and
// morph editors, PointEditing/PointEditorSharedMouseTests.cpp hold the rest of the table.
//
// The registry test at the end holds every file that asks whether focus marks show: it is on a row of the table, or
// its exemption says why it needs none. A new surface that paints a cursor fails there until it is listed.
#include "../DrumMachine/DrumMachineGrooveFixture.h"
#include "../ModuleViews/AllEqs/FakeEqListProject.h"
#include "../ModuleViews/StepGrid/StepGridCardFixture.h"
#include "../SourceScan.h"
#include "PressFocusSweep.h"
#include "PressFocusSweepNames.h"
#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"
#include "UI/Assistant/AIChatComponent/SelectableChatText.h"
#include "UI/DrumMachine/DrumRowLabels.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Layout/LaneChips/LaneChipRow.h"
#include "UI/ModuleViews/DrumSequencer/DrumPatternRow.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FrameStrip.h"
#include "UI/ModuleViews/ShapeEditor/Formula/HarmonicBars.h"
#include "UI/ModuleViews/ShapeEditor/NoteKeyStrip.h"
#include "UI/ModuleViews/StepGrid/StepGridPageStrip.h"
#include <map>
#include <set>

namespace {

using synth::test::press_focus::leftClick;
using synth::test::press_focus::Press;
using synth::test::press_focus::PressFocusWindow;
using synth::test::press_focus::Spot;
using synth::testmode::Button;

// 0 or 1 when `value` is the first or second of `items`, else -1.
template <typename T>
int itemOf(const T& value, const T& first, const T& second) {
    return value == first ? 0 : value == second ? 1 : -1;
}

class PressFocusSweep : public PressFocusWindow {};

} // namespace

TEST_F(PressFocusSweep, TheStepGridCell) {
    stepgrid_test::SeqCard rig;
    ASSERT_NE(rig.grid, nullptr);
    show(rig.canvas.editor);
    const auto lane = rig.grid->getFocusedLane();
    sweep({"step grid cell", [&](int i) { return Spot{rig.grid, rig.grid->cellBounds(lane, 2 + 2 * i).getCentre()}; },
           [&] { return rig.grid->getFocusedLane() == lane ? itemOf(rig.grid->getFocusedStep(), 2, 4) : -1; }});
}

TEST_F(PressFocusSweep, TheStepGridPage) {
    synth::ui::StepGridPageStrip strip;
    strip.setSize(400, 24);
    strip.setPages(4, 0, -1, 32);
    show(strip);
    sweep({"step grid page", [&](int i) { return Spot{&strip, strip.pageBounds(1 + i).getCentre()}; },
           [&] { return itemOf(strip.getFocusedPage(), 1, 2); }});
}

TEST_F(PressFocusSweep, TheDrumSequencersPatternRow) {
    synth::ui::DrumPatternRow row;
    row.setSize(400, 26);
    show(row);
    sweep({"drum pattern slot", [&](int i) { return Spot{&row, row.slotBounds(1 + i).getCentre()}; },
           [&] { return itemOf(row.getFocusedSlot(), 1, 2); }});
}

TEST_F(PressFocusSweep, TheShapeEditorKeyStrip) {
    synth::ui::NoteKeyStrip strip;
    strip.setSize(360, 60);
    std::array<int8_t, 128> keys{};
    keys.fill(-1);
    strip.setKeys(keys, {"ah", "ee"});
    show(strip);
    const int first = strip.getBaseNote() + 4, second = strip.getBaseNote() + 7;
    sweep({"shape key strip",
           [&](int i) {
               const auto bounds = strip.getKeyBounds(i == 0 ? first : second);
               return Spot{&strip, {bounds.getCentreX(), bounds.getBottom() - 4}};
           },
           [&] { return itemOf(strip.getFocusedNote(), first, second); }});
    const int before = strip.getShapeFor(first);
    Press(Spot{&strip, {strip.getKeyBounds(first).getCentreX(), strip.getKeyBounds(first).getBottom() - 4}},
          Button::right)
        .release();
    EXPECT_EQ(strip.getShapeFor(first), before) << "a right press edits nothing";
}

TEST_F(PressFocusSweep, TheWavetableFrameAndTheHarmonicBar) {
    synth::ui::FrameStrip strip;
    strip.setSize(400, synth::ui::FrameStrip::kHeight);
    std::vector<wavetable::FramePtr> frames;
    for (const char* text : {"x", "-x", "x^3", "abs(x)"})
        frames.push_back(wavetable::DrawnFrame::fromFormula(text));
    int chosen = 0;
    strip.onSelect = [&](int frame) { strip.setFrames(frames, chosen = frame); };
    strip.setFrames(frames, 0);
    show(strip);
    sweep({"wavetable frame", [&](int i) { return Spot{&strip, strip.getFrameBounds(1 + i).getCentre()}; },
           [&] { return itemOf(chosen, 1, 2); }});

    synth::ui::HarmonicBars bars;
    bars.setSize(330, 60);
    show(bars);
    // The middles of the 6th and the 16th of the 32 bars.
    constexpr int first = 5, second = 15;
    const auto spot = [&](int i) {
        const int bar = i == 0 ? first : second;
        return Spot{&bars, {(2 * bar + 1) * bars.getWidth() / (2 * wavetable::kShownHarmonics), 30}};
    };
    int edits = 0;
    bars.onChange = [&](int, wavetable::Harmonic) { ++edits; };
    sweep({"harmonic bar", spot, [&] { return itemOf(bars.getChosen(), first, second); }});
    edits = 0;
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    Press(spot(0), Button::right).release();
    EXPECT_EQ(bars.getChosen(), first);
    EXPECT_EQ(edits, 0) << "a right press edits nothing";
}

TEST_F(PressFocusSweep, TheDrumGridItsRowNamesAndItsHitLane) {
    drumtest::GrooveFixture rig(560);
    rig.showLane(synth::ui::DrumLaneKind::Loudness);
    rig.addHits(36, {0, 4, 8, 12});
    show(rig.grid);
    const int row = rig.grid.rowOfPitch(36);
    ASSERT_GE(row, 0);
    sweep({"drum grid cell", [&](int i) { return Spot{&rig.grid, rig.grid.cellBounds(row, 2 + i).getCentre()}; },
           [&] {
               const auto cell = rig.grid.getFocusCell();
               return cell.row == row ? itemOf(cell.step, 2, 3) : -1;
           }});
    auto& labels = rig.grid.getRowLabels();
    const int other = rig.grid.rowOfPitch(38);
    ASSERT_GE(other, 0);
    sweep({"drum row name",
           [&](int i) { return synth::test::press_focus::centreOf(labels.getNameButton(i == 0 ? 36 : 38)); },
           [&] { return itemOf(rig.grid.getFocusCell().row, row, other); }});
    rig.grid.setSelectedPitch(36);
    rig.grid.finishMotionsForTest();
    synth::test::flushMessageQueue();
    auto& lane = rig.grid.getLane(synth::ui::DrumLaneKind::Loudness);
    ASSERT_GT(lane.barBounds(2).getCentreX(), lane.barBounds(1).getCentreX());
    sweep({"drum hit lane",
           [&](int i) { return Spot{&lane, {lane.barBounds(1 + i).getCentreX(), lane.getHeight() / 2}}; },
           [&] { return itemOf(lane.getFocusedHit(), 1, 2); }});
}

TEST_F(PressFocusSweep, TheRowsOfTheEqList) {
    using Kind = synth::ui::EqDirectoryRow::Kind;
    synth::test::FakeEqListProject project;
    project.add("Kick", Kind::Track, {"kick-eq"});
    project.add("Bass", Kind::Track, {"bass-eq"});
    synth::ui::AllEqsTrackList list(project);
    list.setSize(synth::ui::AllEqsTrackList::kWidth, 300);
    list.refresh();
    show(list);
    sweep({"all EQs row",
           [&](int i) {
               return synth::test::press_focus::centreOf(&list.findRow(i == 0 ? "Kick" : "Bass")->getNameButton());
           },
           [&] { return list.rowsHaveFocus() ? itemOf<juce::String>(list.getCursor(), "Kick", "Bass") : -1; }});
}

TEST_F(PressFocusSweep, TheLaneChips) {
    synth::ui::LaneChipRow chips;
    chips.setSize(400, 22);
    chips.setLanes({"Pitch", "Gate", "Slide"});
    show(chips);
    sweep({"lane chip", [&](int i) { return synth::test::press_focus::centreOf(chips.getChip(1 + i)); },
           [&] { return itemOf(chips.getFocusedChip(), 1, 2); }});
}

TEST_F(PressFocusSweep, TheNameLinkInAReply) {
    namespace nl = synth::namelinks;
    nl::Hooks hooks;
    hooks.parts = [] {
        return std::vector<nl::PartRef>{{nl::PartKind::card, "10", "Reverb"}, {nl::PartKind::card, "11", "Filter 2"}};
    };
    hooks.light = [](const nl::PartRef&, bool) {};
    hooks.select = [](const nl::PartRef&, bool) {};
    hooks.reveal = [](const nl::PartRef&) {};
    nl::setHooks(std::move(hooks));
    struct Reset {
        ~Reset() {
            nl::setHooks({});
            nl::probe() = {};
        }
    } reset;
    synth::SelectableChatText text;
    text.setSize(400, 100);
    text.setMessage("Turn up the Reverb, then sweep the Filter 2 slowly.", juce::Font(juce::FontOptions(14.0f)),
                    juce::Colours::white);
    text.enableNameLinks();
    show(text);
    const auto spot = [&](int i) {
        const juce::String words = i == 0 ? "Reverb" : "Filter 2";
        const int at = text.getText().indexOf(words);
        return Spot{&text, text.getTextBounds({at, at + words.length()}).getBounds().getCentre()};
    };
    sweep({"chat name link", spot, [&] { return text.nameLinks().focused(); }});
}

// The ring of a bar's key ring is never started by a press: a press only moves the place the ring comes back to.
TEST_F(PressFocusSweep, TheStopOfAKeyRing) {
    juce::Component bar;
    bar.setSize(400, 30);
    juce::OwnedArray<juce::TextButton> buttons;
    std::vector<int> clicked;
    for (int i = 0; i < 3; ++i) {
        auto* b = buttons.add(new juce::TextButton("Button " + juce::String(i)));
        b->setWantsKeyboardFocus(false);
        b->onClick = [&clicked, i] { clicked.push_back(i); };
        bar.addAndMakeVisible(b);
        b->setBounds(100 * i, 0, 90, 24);
    }
    synth::ui::KeyRing ring(bar, [&] { return std::vector<juce::Component*>{buttons[0], buttons[1], buttons[2]}; });
    show(bar);
    sweep({"key ring stop", [&](int i) { return synth::test::press_focus::centreOf(buttons[1 + i]); },
           [&] {
               const bool wasActive = ring.isActive();
               ring.enter();
               auto* stop = ring.getRingedStop();
               ring.leave();
               EXPECT_FALSE(wasActive) << "a press never starts the ring";
               return stop == buttons[1] ? 0 : stop == buttons[2] ? 1 : -1;
           },
           false});

    // With the ring on the first button, a press on another moves it there: Return never fires the old one.
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    ring.enterAt(*buttons[0]);
    leftClick(synth::test::press_focus::centreOf(buttons[2]));
    clicked.clear();
    if (!ring.isActive())
        ring.enter();
    EXPECT_TRUE(ring.handleKey(juce::KeyPress(juce::KeyPress::returnKey)));
    synth::test::flushMessageQueue();
    EXPECT_EQ(clicked, std::vector<int>{2});
}

// ---------------------------------------------------------------------------------------------------------------------
// Registration

namespace {

struct Registered {
    const char* file;                // under Source/UI
    std::vector<const char*> guards; // rows of the table, or one "exempt: <reason>"
};

const char* const kOwnFocus = "exempt: the ring is drawn on the component that holds real focus, which a press moves";

const std::vector<Registered> kMarkReaders = {
    {"Assistant/AIChatComponent/AIChatComponentMessageList.cpp", {"exempt: ringed only when Tab reached the message"}},
    {"Assistant/AIChatComponent/ChatNameLinks.cpp", {"chat name link"}},
    {"Assistant/AIChatComponent/SongSectionStrip.cpp",
     {"exempt: a block's own mouseDown makes it current with either button"}},
    {"Assistant/AIChatComponent/WordReplyButtons.cpp", {kOwnFocus}},
    {"Chrome/ToolbarButton/ToolbarButtonNeutral.cpp", {"key ring stop", "app toolbar", "canvas toolbar"}},
    {"DrumMachine/DrumHitLane.cpp", {"drum hit lane"}},
    {"DrumMachine/DrumMachinePainting.cpp", {"drum grid cell", "drum row name"}},
    {"Graph/CardLayoutEditor/OnCard/CardLayoutGroupHandle.cpp", {kOwnFocus}},
    {"Graph/CardLayoutEditor/OnCard/CardLayoutOutline.cpp", {kOwnFocus}},
    {"Graph/CardWidgets/CardStepper.cpp", {kOwnFocus}},
    {"Graph/HostedOutputs/HostedOutputsStrip.cpp", {kOwnFocus}},
    {"Graph/ModDot/ModDotButton.h", {kOwnFocus}},
    {"Graph/ModMatrixPickerRowAction.h", {kOwnFocus}},
    {"Graph/ModuleComponent/ModuleComponentShapedRing.cpp", {kOwnFocus}},
    {"Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.cpp", {kOwnFocus}},
    {"Graph/ModuleComponent/SamplerChrome/SamplerMapBlocks.cpp",
     {"exempt: a sample's block is a component of its own and selects itself on a press"}},
    {"Layout/BottomDockComponent/BottomDockComponentTabStrip.cpp",
     {"exempt: the ring sits on the open tab, and a press opens the pressed tab"}},
    {"Layout/FocusRing.cpp", {"exempt: the helper itself"}},
    {"Layout/FocusRing.h", {"exempt: the helper itself"}},
    {"Layout/FocusVisible.cpp", {"exempt: the answer itself"}},
    {"Layout/FocusVisible.h", {"exempt: the answer itself"}},
    {"Layout/IconButton.cpp", {kOwnFocus}},
    {"Layout/KeyRing.cpp", {"key ring stop"}},
    {"Layout/LaneChips/LaneChipRow.cpp", {"lane chip"}},
    {"Layout/ListBoxFocusRing.cpp", {"exempt: juce::ListBox selects the pressed row with either button"}},
    {"Layout/SearchPillField.cpp", {kOwnFocus}},
    {"Library/ModuleLibraryComponent/ModuleLibraryPainting.cpp", {"library row"}},
    {"Library/SoundBrowser/SoundBrowserPainting.cpp",
     {"exempt: SoundBrowserComponent::mouseDown selects the row before its menu"}},
    {"Mixer/MixerColumnComponent.cpp", {"mixer insert row", "mixer send row", "mixer EQ row", "mixer output row"}},
    {"Mixer/MixerDirectColumn.cpp", {"exempt: StripPressReach presses the Direct strip"}},
    {"Mixer/MixerMasterColumn.cpp", {"mixer loudness cell"}},
    {"Mixer/MixerPanelComponent/MixerPanelKeyboard.cpp",
     {"mixer insert row", "mixer send row", "mixer EQ row", "mixer output row"}},
    {"Mixer/MixerZonesPane/MixerZonesRow.cpp", {"mixer channel row", "mixer channel eye"}},
    {"ModuleViews/AllEqs/EqTrackListRow.cpp", {"all EQs row"}},
    {"ModuleViews/DrumSequencer/DrumPatternRow.cpp", {"drum pattern slot"}},
    {"ModuleViews/EQCompare/EQCompareRow.cpp", {kOwnFocus}},
    {"ModuleViews/ShapeEditor/Formula/HarmonicBars.cpp", {"harmonic bar"}},
    {"ModuleViews/ShapeEditor/NoteKeyStrip.cpp", {"shape key strip"}},
    {"ModuleViews/StepGrid/StepGridChordPicker.cpp",
     {"exempt: StepGridChordPicker::mouseDown moves its cursor with either button and picks on the left only"}},
    {"ModuleViews/StepGrid/StepGridPageStrip.cpp", {"step grid page"}},
    {"ModuleViews/StepGrid/StepGridPaint.cpp", {"step grid cell"}},
    {"PianoRoll/PianoRollComponent/PianoRollAccessibility.cpp", {"piano roll note"}},
    {"Settings/SettingsTabs.cpp", {"exempt: the ring sits on the open tab, and a press opens the pressed tab"}},
    {"Settings/SettingsTabs.h", {"exempt: the ring sits on the open tab, and a press opens the pressed tab"}},
    {"Theme/AppLookAndFeel/AppLookAndFeelButtons.cpp", {kOwnFocus}},
    {"Theme/AppLookAndFeel/AppLookAndFeelFader.cpp", {kOwnFocus}},
    {"Theme/AppLookAndFeel/AppLookAndFeelSwitchToggle.cpp", {kOwnFocus}},
    {"Theme/AppLookAndFeel/AppLookAndFeelToolbarButton.cpp", {kOwnFocus}},
    {"Timeline/AutomationLaneEditorDrawnPoints.cpp", {"automation lane point"}},
    {"Timeline/AutomationLanes/AddAutomation/AddAutomationRow.cpp", {kOwnFocus}},
    {"Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponentActivity.cpp", {"track header"}},
    {"Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponentPaint.cpp", {"track header"}},
    {"Timeline/TimelinePanelComponent/TimelinePanelDrumMachine.cpp",
     {"exempt: paints nothing, only asks whether the keyboard opened the clip editor"}},
};

} // namespace

TEST(PressFocusRegistry, EveryPaintedCursorIsInThePressSweepOrSaysWhyNot) {
    std::map<std::string, const Registered*> listed;
    for (const auto& entry : kMarkReaders)
        EXPECT_TRUE(listed.emplace(std::string("Source/UI/") + entry.file, &entry).second) << entry.file << " twice";
    std::set<std::string> found;
    for (const auto& [path, text] : synth::test::source_scan::sourceTexts()) {
        if (path.rfind("Source/UI/", 0) != 0 ||
            !synth::test::source_scan::mentionsAny(
                text, {"paintFocusRingAlways(", "showsFocusRing(", "focusMarksShown(", "focusMarksShownOn("}))
            continue;
        found.insert(path);
        EXPECT_TRUE(listed.count(path) > 0)
            << path << " reads whether focus marks show. If it paints a cursor of its own, a press with either button "
            << "must move that cursor before any menu opens: add it to a PressFocus*SweepTests.cpp table and to "
            << "kMarkReaders here; if the ring follows real focus, list it with its reason.";
    }
    const std::set<std::string> rows(std::begin(synth::test::press_focus::kRows),
                                     std::end(synth::test::press_focus::kRows));
    for (const auto& [path, entry] : listed) {
        EXPECT_TRUE(found.count(path) > 0) << path << " no longer reads the marks: take it off the list";
        for (const std::string guard : entry->guards)
            EXPECT_TRUE(guard.rfind("exempt: ", 0) == 0 || rows.count(guard) > 0)
                << path << " names no row of the table: " << guard;
    }
    // Every row is run by one of the sweep files (read without spaces: the formatter breaks some calls).
    juce::String sweeps;
    for (const char* file : {"PressFocusSweepTests.cpp", "PressFocusTimelineSweepTests.cpp",
                             "PressFocusAppSweepTests.cpp", "PointEditing/PointEditorSharedMouseTests.cpp"})
        sweeps += juce::File(TESTS_ROOT_DIR).getChildFile("UI/Layout").getChildFile(file).loadFileAsString();
    sweeps = sweeps.removeCharacters(" \n\r");
    for (const auto& row : rows) {
        const auto name = "{\"" + juce::String(row).removeCharacters(" ") + "\"";
        const bool isRun = sweeps.contains("sweep(" + name) || sweeps.contains("surface" + name);
        EXPECT_TRUE(isRun) << "no sweep presses: " << row;
    }
}
