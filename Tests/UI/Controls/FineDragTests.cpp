// FineDragTests.cpp -- Shift while dragging slows every value drag to FineDrag::kRate (docs/layout/fine-drag.md).
//
// FineDrag: the shared scaling, and that a Shift press or release mid-drag never makes the pointer, and so the value,
// jump. FineDragEveryControl: the guard for the sibling-gap kind. A table of real controls is dragged with and without
// Shift and the Shift travel must be about a tenth; a source scan then fails on a juce::Slider that is not a
// FineDragSlider and on a class that overrides mouseDrag without saying whether it drags a value (and so slows with
// Shift, with the test that proves it) or something else (an exemption with its reason). kNotAValue may only shrink.
#include "../SourceScan.h"
#include "TestPaths.h"
#include "UI/Chrome/ColourPickerFields.h"
#include "UI/Chrome/ExpandingRangeSlider.h"
#include "UI/Controls/FineDrag/FineDragSlider.h"
#include "UI/Controls/RangeSlider/RangeSlider.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Graph/ModDot/ModDotAmountBar.h"
#include "UI/Graph/ModuleComponent/CardKnobSlider.h"
#include <cmath>
#include <functional>
#include <gtest/gtest.h>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

using synth::ui::FineDrag;
using synth::ui::FineDragSlider;

namespace {

const juce::ModifierKeys kLeft(juce::ModifierKeys::leftButtonModifier);
const juce::ModifierKeys kShift(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
const juce::ModifierKeys kCmd(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
const juce::ModifierKeys kCtrl(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier);
const juce::ModifierKeys kAlt(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);

juce::MouseEvent eventAt(juce::Component& comp, juce::Point<float> pos, juce::Point<float> down,
                         juce::ModifierKeys mods, bool dragged) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &comp, &comp, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, dragged);
}

// What a drag of `pixels` along `axis` from `start` moves the control's value by (in its own 0..1 proportion), with
// `mods` held for the whole drag.
struct Probe {
    std::string name;
    // press at the start, drag by (dx, dy), return the proportion moved since the press
    std::function<double(juce::ModifierKeys, float dx, float dy)> run;
    float dx = 0.0f, dy = 0.0f;
    double maxRatio = 0.15; // an angle drag is not linear in the pointer: it only has to be well under the plain one
    bool cmdClickResets = false; // Cmd-click resets the control, so a Cmd drag is not a drag
};

double slide(juce::Slider& s, juce::ModifierKeys mods, juce::Point<float> start, float dx, float dy) {
    s.mouseDown(eventAt(s, start, start, mods, false));
    const double before = s.valueToProportionOfLength(s.getValue());
    s.mouseDrag(eventAt(s, start + juce::Point<float>(dx, dy), start, mods, true));
    const double moved = s.valueToProportionOfLength(s.getValue()) - before;
    s.mouseUp(eventAt(s, start + juce::Point<float>(dx, dy), start, mods, true));
    return moved;
}

template <typename S>
Probe sliderProbe(const std::string& name, juce::Slider::SliderStyle style, float dx, float dy, double maxRatio = 0.15,
                  juce::Point<float> start = {100.0f, 100.0f}) {
    return {name,
            [style, start](juce::ModifierKeys mods, float ddx, float ddy) {
                S s;
                s.setSliderStyle(style);
                s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
                s.setRange(0.0, 1.0, 0.0);
                s.setSize(200, 200);
                s.setValue(0.5, juce::dontSendNotification);
                return slide(s, mods, start, ddx, ddy);
            },
            dx, dy, maxRatio};
}

std::vector<Probe> probes() {
    std::vector<Probe> all;
    all.push_back(
        sliderProbe<FineDragSlider>("FineDragSlider linear horizontal", juce::Slider::LinearHorizontal, 60, 0));
    all.push_back(sliderProbe<FineDragSlider>("FineDragSlider linear vertical", juce::Slider::LinearVertical, 0, -60));
    all.push_back(
        sliderProbe<FineDragSlider>("FineDragSlider rotary drag", juce::Slider::RotaryHorizontalVerticalDrag, 40, -40));
    all.push_back(sliderProbe<FineDragSlider>("FineDragSlider rotary angle", juce::Slider::Rotary, 60, 0, 0.3,
                                              {100.0f, 40.0f})); // off the centre: an angle drag needs a radius
    all.push_back(
        sliderProbe<synth::ui::CardKnobSlider>("CardKnobSlider", juce::Slider::RotaryHorizontalVerticalDrag, 40, -40));
    all.push_back(
        sliderProbe<synth::ui::ExpandingRangeSlider>("ExpandingRangeSlider", juce::Slider::LinearHorizontal, 60, 0));
    all.push_back({"CardFader vertical",
                   [](juce::ModifierKeys mods, float, float ddy) {
                       synth::ui::CardFader f(synth::ui::CardFader::Orientation::Vertical);
                       f.setRange(0.0, 1.0);
                       f.setSize(synth::ui::CardFader::kVerticalWidth, 120);
                       f.setValue(0.5, juce::dontSendNotification);
                       return slide(f, mods, {f.travelBounds().getCentreX(), 60.0f}, 0.0f, ddy);
                   },
                   0, -40, 0.15, true});
    all.push_back({"CardFader horizontal",
                   [](juce::ModifierKeys mods, float ddx, float) {
                       synth::ui::CardFader f(synth::ui::CardFader::Orientation::Horizontal);
                       f.setRange(0.0, 1.0);
                       f.setSize(240, 24);
                       f.setValue(0.5, juce::dontSendNotification);
                       return slide(f, mods, {f.travelBounds().getCentreX(), f.travelBounds().getCentreY()}, ddx, 0.0f);
                   },
                   60, 0, 0.15, true});
    all.push_back({"CardXYPad",
                   [](juce::ModifierKeys mods, float ddx, float) {
                       synth::ui::CardXYPad pad;
                       pad.setSize(synth::ui::CardXYPad::kSize, synth::ui::CardXYPad::kHeight);
                       pad.setValues(0.2f, 0.5f);
                       const auto start = pad.pixelsFor(0.2f, 0.5f);
                       pad.mouseDown(eventAt(pad, start, start, mods, false));
                       const double before = pad.getX();
                       pad.mouseDrag(eventAt(pad, start + juce::Point<float>(ddx, 0.0f), start, mods, true));
                       const double moved = pad.getX() - before;
                       pad.mouseUp(eventAt(pad, start, start, mods, true));
                       return moved;
                   },
                   40, 0});
    all.push_back({"ModDotAmountBar",
                   [](juce::ModifierKeys mods, float ddx, float) {
                       synth::ui::ModDotAmountBar bar;
                       bar.setSize(200, 20);
                       const juce::Point<float> start(bar.xForValue(0.0f), 10.0f);
                       bar.mouseDown(eventAt(bar, start, start, mods, false));
                       const double before = bar.amount();
                       bar.mouseDrag(eventAt(bar, start + juce::Point<float>(ddx, 0.0f), start, mods, true));
                       const double moved = bar.amount() - before;
                       bar.mouseUp(eventAt(bar, start, start, mods, true));
                       return moved / 2.0; // the amount spans -1..1
                   },
                   80, 0, 0.2}); // whole percent steps: a tenth of 80 px is 8 px, a few percent
    all.push_back({"HueBar",
                   [](juce::ModifierKeys mods, float, float ddy) {
                       synth::ui::HueBar bar;
                       bar.setSize(20, 200);
                       synth::ui::Hsb start{0.0f, 1.0f, 1.0f};
                       bar.setHsb(start);
                       const juce::Point<float> from(10.0f, 3.0f);
                       bar.mouseDown(eventAt(bar, from, from, mods, false));
                       const double before = bar.hsb().hue;
                       bar.mouseDrag(eventAt(bar, from + juce::Point<float>(0.0f, ddy), from, mods, true));
                       return (double)bar.hsb().hue - before;
                   },
                   0, 100});
    all.push_back({"RangeSlider handle",
                   [](juce::ModifierKeys mods, float ddx, float) {
                       synth::ui::RangeSlider s;
                       s.setBounds(0, 0, 240, synth::ui::RangeSlider::kPreferredHeight);
                       s.setLimits(0, 1000, 1);
                       s.setValues(100, 900);
                       s.finishMotionForTest();
                       auto& handle = s.getHandle(synth::ui::RangeSlider::Handle::Lower);
                       const auto start = handle.getLocalBounds().getCentre().toFloat();
                       const double before = s.getLower();
                       handle.mouseDown(eventAt(handle, start, start, mods, false));
                       handle.mouseDrag(eventAt(handle, start + juce::Point<float>(ddx, 0.0f), start, mods, true));
                       const double moved = s.getLower() - before;
                       handle.mouseUp(eventAt(handle, start, start, mods, true));
                       return moved / 1000.0;
                   },
                   60, 0});
    return all;
}

} // namespace

TEST(FineDrag, ShiftScalesOnlyTheTravelAfterItIsPressedAndNeverMakesThePointerJump) {
    FineDrag fine;
    juce::Component c;
    c.setSize(200, 200);
    fine.begin({10.0f, 10.0f});
    EXPECT_FLOAT_EQ(fine.advance(eventAt(c, {30.0f, 10.0f}, {10.0f, 10.0f}, kLeft, true)).x, 30.0f);
    // Shift pressed with the pointer held still: the same place.
    EXPECT_FLOAT_EQ(fine.advance(eventAt(c, {30.0f, 10.0f}, {10.0f, 10.0f}, kShift, true)).x, 30.0f);
    // 50 px more with Shift is a tenth of that.
    EXPECT_NEAR(fine.advance(eventAt(c, {80.0f, 10.0f}, {10.0f, 10.0f}, kShift, true)).x, 35.0f, 1e-4);
    // Shift released, pointer still: the same place, then full speed again.
    EXPECT_NEAR(fine.advance(eventAt(c, {80.0f, 10.0f}, {10.0f, 10.0f}, kLeft, true)).x, 35.0f, 1e-4);
    EXPECT_NEAR(fine.advance(eventAt(c, {90.0f, 10.0f}, {10.0f, 10.0f}, kLeft, true)).x, 45.0f, 1e-4);
    EXPECT_DOUBLE_EQ(FineDrag::rateFor(kLeft), 1.0);
    EXPECT_DOUBLE_EQ(FineDrag::rateFor(kShift), FineDrag::kRate);
}

TEST(FineDrag, ASliderDragNeverJumpsWhenShiftTogglesMidDrag) {
    FineDragSlider s(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
    s.setRange(0.0, 1.0, 0.0);
    s.setSize(100, 100);
    s.setValue(0.2, juce::dontSendNotification);
    const juce::Point<float> start(50.0f, 50.0f);
    s.mouseDown(eventAt(s, start, start, kLeft, false));
    s.mouseDrag(eventAt(s, start + juce::Point<float>(0.0f, -50.0f), start, kLeft, true));
    const double afterPlain = s.getValue();
    EXPECT_GT(afterPlain, 0.3);
    s.mouseDrag(eventAt(s, start + juce::Point<float>(0.0f, -50.0f), start, kShift, true));
    EXPECT_DOUBLE_EQ(s.getValue(), afterPlain) << "Shift pressed, pointer still: no jump";
    s.mouseDrag(eventAt(s, start + juce::Point<float>(0.0f, -100.0f), start, kShift, true));
    EXPECT_NEAR(s.getValue() - afterPlain, 50.0 / 250.0 * FineDrag::kRate, 0.003) << "then a tenth of the rate";
    const double afterFine = s.getValue();
    s.mouseDrag(eventAt(s, start + juce::Point<float>(0.0f, -100.0f), start, kLeft, true));
    EXPECT_DOUBLE_EQ(s.getValue(), afterFine) << "Shift released, pointer still: no jump";
    s.mouseUp(eventAt(s, start, start, kLeft, true));
}

TEST(FineDragEveryControl, ShiftDragMovesAboutATenthAsFarAsAPlainDragOnEveryValueControl) {
    for (const auto& probe : probes()) {
        const double plain = std::abs(probe.run(kLeft, probe.dx, probe.dy));
        const double fine = std::abs(probe.run(kShift, probe.dx, probe.dy));
        ASSERT_GT(plain, 0.02) << probe.name << ": the plain drag barely moved it, the probe is wrong";
        EXPECT_GT(fine, 0.0) << probe.name << ": Shift must slow the drag, not stop it";
        EXPECT_LT(fine / plain, probe.maxRatio) << probe.name << ": Shift moved " << fine << " against " << plain;
    }
}

namespace {

// Classes that drag a value. `file` must use FineDrag (or FineDragSlider), and `guard` names the registered test that
// drags it with Shift (this file's table, or the class's own).
struct ValueDrag {
    const char* cls;
    const char* file;
    const char* guard;
};

const char* const kTable = "FineDragEveryControl.ShiftDragMovesAboutATenthAsFarAsAPlainDragOnEveryValueControl";

const std::vector<ValueDrag> kValueDrags = {
    {"FineDragSlider", "Source/UI/Controls/FineDrag/FineDragSlider.cpp", kTable},
    {"CardKnobSlider", "Source/UI/Graph/ModuleComponent/CardKnobSlider.h", kTable},
    {"CardFader", "Source/UI/Graph/CardWidgets/CardFader.cpp", kTable},
    {"CardXYPad", "Source/UI/Graph/CardWidgets/CardXYPad.cpp", kTable},
    {"ModDotAmountBar", "Source/UI/Graph/ModDot/ModDotAmountBar.cpp", kTable},
    {"HueBar", "Source/UI/Chrome/ColourPickerFields.h", kTable},
    {"SaturationBrightnessField", "Source/UI/Chrome/ColourPickerFields.h", kTable},
    {"RangeSlider", "Source/UI/Controls/RangeSlider/RangeSlider.cpp", kTable},
    {"MixerFaderSlider", "Source/UI/Mixer/MixerFaderSlider.cpp",
     "MixerFaderDragTest.ShiftDragMovesAboutOneTenthAsFarAsPlainDrag"},
    {"CardStepper", "Source/UI/Graph/CardWidgets/CardStepper.cpp",
     "CardStepper.ShiftDragIsATenthOfTheSpeedAndNeverJumpsWhenShiftChanges"},
    {"BpmDragLabel", "Source/UI/Timeline/TimelineTransportBar.cpp",
     "FineDrag.ShiftScalesOnlyTheTravelAfterItIsPressedAndNeverMakesThePointerJump"},
    {"ModCurveRangeHandle", "Source/UI/ModuleViews/ModCurve/ModCurveRangeHandle.cpp",
     "FineDrag.ShiftScalesOnlyTheTravelAfterItIsPressedAndNeverMakesThePointerJump"},
    {"ModulatorBand", "Source/UI/Timeline/AutomationLanes/Modulators/ModulatorBand.cpp",
     "FineDrag.ShiftScalesOnlyTheTravelAfterItIsPressedAndNeverMakesThePointerJump"},
    {"SampleRegionHandle", "Source/UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.cpp",
     "SamplerRegionHandle.ShiftSlowsADrag"},
    {"MeterColourStopsEditor", "Source/UI/Settings/MeterColourStopsEditor.cpp",
     "FineDrag.ShiftScalesOnlyTheTravelAfterItIsPressedAndNeverMakesThePointerJump"},
    // The modulation-amount drags: a card knob's ring or Alt-drag (ModuleComponent) and the cable's midpoint knob
    // (GraphEditor) scale each move by rateFor.
    {"ModuleComponent", "Source/UI/Graph/ModuleComponent/ModuleComponent.cpp",
     "FineDrag.ShiftScalesOnlyTheTravelAfterItIsPressedAndNeverMakesThePointerJump"},
    {"GraphEditor", "Source/UI/Graph/GraphEditor/GraphEditorCanvas.cpp",
     "FineDrag.ShiftScalesOnlyTheTravelAfterItIsPressedAndNeverMakesThePointerJump"},
    // The audio clip editor drags only the clip handles it shares with the lane: the fade lengths, the curve dots and
    // the volume line, every one fine with Shift (the lane's own entry below is for its clip moves).
    {"AudioClipEditorComponent", "Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.cpp",
     "ClipFadeCurveHandles.ShiftMakesAFadeDragFineAndOffTheGridAndAPlainOneStillSnaps"},
};

// Drags that move something other than a value, each with why Shift stays what it was. May only shrink: a drag that
// turns out to move a value leaves this list for kValueDrags.
const char* const kPoints =
    "moves points or notes, not a value: Shift there is axis lock or extend selection (docs/layout/fine-drag.md)";
const char* const kReorder = "reorders or moves rows, panels or cards, nothing carries a value";
const char* const kResize = "resizes a panel or pane to a width or height, not a control value";
const char* const kForward = "forwards the drag to its parent, whose entry decides";

const std::map<std::string, std::string> kNotAValue = {
    {"DrumLaneScrollBar", "the lanes' scroll bar: the drag scrolls the view, no value"},
    {"ColourPickerPopup",
     "a listener on its sliders, which are FineDragSliders and own the value; it only tells a drag from "
     "a typed value"},
    {"ClipSizingButton", "a drag only cancels the press-and-hold timer of its side menu"},
    {"SnapModeButton", "a drag only cancels the press-and-hold timer of its side menu"},
    {"HeaderChip", "a button: a drag moves nothing, the override only ignores the right mouse button"},
    {"PolarityChip", "a button: a drag moves nothing, the override only ignores the right mouse button"},
    {"PointOverlay", "a drag draws a box over the project; no value moves"},
    {"AiCardDragSource", "a drag starts a drag-and-drop of an AI card; no value moves"},
    {"StepGridTools", "a drag on Put in the song starts a drag-and-drop of the pattern; no value moves"},
    {"SelectableChatText", "a drag selects message text; no value moves"},
    {"TimelineClipLaneArea", kPoints},
    {"TakeHeader", kReorder},
    {"TimelineSectionStrip", kReorder},
    {"CurveEditorComponent", kPoints},
    {"MorphMap", kPoints},
    {"AutomationLaneEditor", kPoints},
    {"PianoRollComponent", kPoints},
    {"PianoRollVelocityLane", kPoints},
    {"NoteRangePicker", kPoints},
    {"MixerZonesRow", kReorder},
    {"TimelineRulerComponent", "moves a loop or marker position on the ruler, a position and not a value"},
    {"CardLayoutOutline", kReorder},
    {"CardLayoutAddRow", kReorder},
    {"CardLayoutGroupHandle", kReorder},
    {"DrumMachineComponent", kPoints},
    {"DrumHitLane", kPoints},
    {"MixerInsertList", kReorder},
    {"CardLayoutEditorGrip", kReorder},
    {"DockTabButton", kReorder},
    {"MixerColumnHeader", kReorder},
    {"MixerSendList", kReorder},
    {"TimelineTrackHeaderComponent", kReorder},
    {"AutomationLaneHeaderComponent", kReorder},
    {"LaneControlChip", kReorder},
    {"ModulatorRow", kReorder},
    {"DragHandle", kReorder},
    {"ControllerSurfaceCell", "moves a cell of the controller layout, its slider shows a value and takes no mouse"},
    {"EQCurveComponent", kPoints},
    {"FrameStrip", kReorder},
    {"HarmonicBars", "draws heights across the bars under the pointer, like steps; Shift+Up/Down is the fine step"},
    {"StepGridComponent", "paints cells, nothing carries a value"},
    {"EdgeResizeHandle", kResize},
    {"PanelResizeHandle", kResize},
    {"GrabEdge", kResize},
    {"MixerSectionDivider", kResize},
    {"MinimapComponent", "scrolls the view"},
    {"CanvasEdgeScrollDriver", "listens to the pointer while another drag runs, it has no drag of its own"},
    {"ControllerSurfaceComponent", "a selection marquee"},
    {"TopBar", "moves the help window"},
    {"CommandPaletteComponent", "moves the search bar"},
    {"MacroCardComponent", kReorder},
    {"ModuleLibraryComponent", "starts a drag-and-drop"},
    {"SoundBrowserComponent", "starts a drag-and-drop"},
    {"DrawPenButton", "a drag only cancels the press-and-hold timer"},
    {"MetronomeButton", "a drag only cancels the press-and-hold timer"},
    {"ShapeDrawPenButton", "a drag only cancels the press-and-hold timer"},
    {"SamplerKeyStrip", "plays the key under the pointer as the pointer slides, nothing carries a value"},
    {"SamplerMapBlocks", "plays the key under the pointer as the pointer slides, nothing carries a value"},
    {"MixerColourDot", kForward},
    {"SwatchButton", kForward},
    {"ContextMenuForwardingLabel", kForward},
};

// A guard is registered when a test of that name exists.
bool testExists(const std::string& fullName) {
    const auto* unit = ::testing::UnitTest::GetInstance();
    for (int s = 0; s < unit->total_test_suite_count(); ++s) {
        const auto* suite = unit->GetTestSuite(s);
        for (int t = 0; t < suite->total_test_count(); ++t)
            if (std::string(suite->name()) + "." + suite->GetTestInfo(t)->name() == fullName)
                return true;
    }
    return false;
}

} // namespace

// Shift is the only fine-drag key: juce::Slider swaps to a slow velocity drag while Cmd, Ctrl or Alt is
// held, so Command slowed the Level knob and the mod-matrix amount while the mixer fader needed Shift.
TEST(FineDragEveryControl, CommandControlAndAltNeverSlowADragOnAnyValueControl) {
    for (const auto& probe : probes()) {
        const double plain = std::abs(probe.run(kLeft, probe.dx, probe.dy));
        ASSERT_GT(plain, 0.02) << probe.name << ": the plain drag barely moved it, the probe is wrong";
        for (const auto& [key, mods] :
             {std::pair<const char*, juce::ModifierKeys>{"Cmd", kCmd}, {"Ctrl", kCtrl}, {"Alt", kAlt}}) {
            if (mods.isPopupMenu())
                continue; // Ctrl-click is the right click on a Mac: a context menu, not a drag
            if (probe.cmdClickResets && mods.isCommandDown())
                continue; // Cmd-click resets to the default (kept), so nothing drags
            const double held = std::abs(probe.run(mods, probe.dx, probe.dy));
            EXPECT_NEAR(held, plain, plain * 0.02) << probe.name << ": " << key << " changed the drag (" << held
                                                   << " against " << plain << " plain), only Shift may";
        }
    }
}

TEST(FineDragEveryControl, EveryClassThatOverridesMouseDragSaysWhetherShiftSlowsIt) {
    const auto found = synth::test::source_scan::classesOverridingMouseDrag();
    ASSERT_GT(found.size(), 40u) << "the scan found almost nothing: has the mouseDrag signature changed?";
    const auto texts = synth::test::source_scan::sourceTexts();

    std::set<std::string> named;
    for (const auto& entry : kValueDrags) {
        EXPECT_TRUE(named.insert(entry.cls).second) << entry.cls << " is listed twice";
        EXPECT_TRUE(testExists(entry.guard)) << entry.cls << ": no test is named '" << entry.guard << "'";
        const auto it = texts.find(entry.file);
        if (it == texts.end()) {
            ADD_FAILURE() << entry.cls << ": " << entry.file << " is gone";
            continue;
        }
        // The include sits in the header when the drag is in the .cpp.
        std::string header = entry.file;
        if (header.size() > 4 && header.compare(header.size() - 4, 4, ".cpp") == 0)
            header.replace(header.size() - 4, 4, ".h");
        const auto sibling = texts.find(header);
        const bool usesFineDrag = it->second.find("FineDrag") != std::string::npos ||
                                  (sibling != texts.end() && sibling->second.find("FineDrag") != std::string::npos);
        EXPECT_TRUE(usesFineDrag) << entry.cls << ": " << entry.file
                                  << " does not use FineDrag, so Shift does not slow its drag";
        if (!found.count(entry.cls))
            ADD_FAILURE() << "stale: " << entry.cls << " no longer overrides mouseDrag - remove it from kValueDrags";
    }
    for (const auto& [cls, why] : kNotAValue) {
        EXPECT_TRUE(named.insert(cls).second) << cls << " is in both lists";
        EXPECT_GT(why.size(), 12u) << cls << ": an exemption needs a reason";
        if (!found.count(cls))
            ADD_FAILURE() << "stale: " << cls << " no longer overrides mouseDrag - remove it from kNotAValue";
    }
    for (const auto& [cls, file] : found)
        if (!named.count(cls))
            ADD_FAILURE() << "not listed: " << cls << " (" << file
                          << ") overrides mouseDrag - if it drags a value, make Shift slow it through FineDrag and add "
                             "it to kValueDrags in FineDragTests.cpp; if it drags something else, add it to "
                             "kNotAValue with the reason";
}

TEST(FineDragEveryControl, EveryJuceSliderIsAFineDragSlider) {
    // A juce::Slider declared, made or derived from anywhere in Source other than FineDragSlider itself. The three
    // faders that do their own drag maths (and never call juce::Slider's mouse handlers) are in kValueDrags above.
    // RestoreGlidingSlider only draws: it is the base of FineDragSlider and of those faders, so it counts as plain too.
    static const std::regex made(
        R"(make_unique<\s*(?:juce::Slider|RestoreGlidingSlider)\s*>|\b(?:juce::Slider|RestoreGlidingSlider)\s+\w+\s*[;{(]|new\s+juce::Slider\b)");
    static const std::regex derived(
        R"(class\s+(\w+)\s*(?:final\s*)?:\s*(?:public\s+)?(?:juce::Slider|RestoreGlidingSlider)\b)");
    static const std::set<std::string> ownDrag = {"MixerFaderSlider", "CardFader", "ModDotAmountBar",
                                                  "RestoreGlidingSlider"};
    for (const auto& [file, text] : synth::test::source_scan::sourceTexts()) {
        if (file == "Source/UI/Controls/FineDrag/FineDragSlider.h")
            continue;
        std::smatch m;
        if (std::regex_search(text, m, made))
            ADD_FAILURE() << file << ": a plain juce::Slider (" << m.str(0)
                          << ") ignores Shift - use synth::ui::FineDragSlider";
        for (std::sregex_iterator it(text.begin(), text.end(), derived), end; it != end; ++it)
            if (!ownDrag.count((*it)[1]))
                ADD_FAILURE() << file << ": " << (*it)[1]
                              << " derives from a plain slider directly - derive from FineDragSlider";
    }
}

TEST(FineDragEveryControl, NoSliderSwapsToJucesVelocityDragOnACommandControlOrAltKey) {
    // FineDragSlider switches juce::Slider's default key swap off in its constructors; nothing may switch it back on.
    const auto texts = synth::test::source_scan::sourceTexts();
    const auto it = texts.find("Source/UI/Controls/FineDrag/FineDragSlider.cpp");
    ASSERT_NE(it, texts.end());
    EXPECT_NE(it->second.find("setVelocityModeParameters(1.0, 1, 0.0, false)"), std::string::npos)
        << "FineDragSlider must turn off juce::Slider's Cmd/Ctrl/Alt velocity-mode swap";
    static const std::regex call(R"(\bnoModifierSwapsDragMode\(\);)");
    EXPECT_EQ(std::distance(std::sregex_iterator(it->second.begin(), it->second.end(), call), std::sregex_iterator()),
              2)
        << "both constructors must call it";
    for (const auto& [file, text] : texts)
        if (file != "Source/UI/Controls/FineDrag/FineDragSlider.cpp" &&
            (text.find("setVelocityBasedMode(true)") != std::string::npos ||
             text.find("setModifierKeys") != std::string::npos))
            ADD_FAILURE() << file << ": turns on a velocity or modifier-key drag mode, Shift is the only fine-drag key";
}

TEST(FineDragEveryControl, TheSliderConstructorWithAStyleAlsoIgnoresTheModifierSwap) {
    FineDragSlider s(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
    s.setRange(0.0, 1.0, 0.0);
    s.setSize(100, 100);
    for (const auto& mods : {kLeft, kCmd, kCtrl, kAlt}) {
        s.setValue(0.5, juce::dontSendNotification);
        EXPECT_NEAR(slide(s, mods, {50.0f, 50.0f}, 0.0f, -40.0f), 40.0 / 250.0, 0.01);
    }
}

// A Shift press is the start of a fine drag, so it never jumps the value to the pointer (the mod menu's amount
// fader once jumped on a Shift press off its cap). Each control is pressed well away from where its value sits.
TEST(FineDragEveryControl, AShiftPressAwayFromTheCapNeverJumpsTheValueOnAnyLinearControl) {
    {
        synth::ui::ModDotAmountBar bar;
        bar.setSize(200, 20);
        bar.setAmount(0.0f);
        const juce::Point<float> press(bar.xForValue(0.8f), 10.0f);
        bar.mouseDown(eventAt(bar, press, press, kShift, false));
        EXPECT_FLOAT_EQ(bar.amount(), 0.0f) << "ModDotAmountBar: a Shift press moved the amount";
        bar.mouseDrag(eventAt(bar, press + juce::Point<float>(30.0f, 0.0f), press, kShift, true));
        EXPECT_GT(bar.amount(), 0.0f);
        EXPECT_LT(bar.amount(), 0.1f) << "ModDotAmountBar: Shift drag is not fine";
        bar.mouseUp(eventAt(bar, press, press, kShift, true));
        bar.mouseDown(eventAt(bar, press, press, kLeft, false));
        EXPECT_NEAR(bar.amount(), 0.8f, 0.01f) << "a plain press on the track still jumps there";
        bar.mouseUp(eventAt(bar, press, press, kLeft, false));
    }
    {
        FineDragSlider s(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
        s.setRange(0.0, 1.0, 0.0);
        s.setSize(200, 20);
        s.setValue(0.2, juce::dontSendNotification);
        const juce::Point<float> press(180.0f, 10.0f);
        s.mouseDown(eventAt(s, press, press, kShift, false));
        EXPECT_NEAR(s.getValue(), 0.2, 0.001) << "FineDragSlider: a Shift press moved the value";
        s.mouseUp(eventAt(s, press, press, kShift, false));
        EXPECT_TRUE(s.getSliderSnapsToMousePosition()) << "the snap setting is restored after the Shift press";
        s.mouseDown(eventAt(s, press, press, kLeft, false));
        EXPECT_GT(s.getValue(), 0.7) << "a plain press on the track still jumps there";
        s.mouseUp(eventAt(s, press, press, kLeft, false));
    }
    {
        synth::ui::CardFader f(synth::ui::CardFader::Orientation::Horizontal);
        f.setRange(0.0, 1.0);
        f.setSize(240, 24);
        f.setValue(0.2, juce::dontSendNotification);
        const juce::Point<float> press(f.travelBounds().getRight() - 5.0f, f.travelBounds().getCentreY());
        f.mouseDown(eventAt(f, press, press, kShift, false));
        EXPECT_NEAR(f.getValue(), 0.2, 0.001) << "CardFader: a Shift press moved the value";
        f.mouseUp(eventAt(f, press, press, kShift, false));
    }
}
