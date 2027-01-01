// DisplaysShowModulatedValueTests.cpp
// The guard of the bug kind "a display shows the knob's value while modulation moves the sound". It finds every
// in-card display itself: each Source/UI/ModuleViews file that defines a paint, paintOverChildren or timerCallback (or
// the tick a timer calls).
// Every one must be registered below with what it shows; a new display fails until it is. A display registered as
// showing a live value must read the processor's modulated getter (getModulated..., getCurrent...) and no display
// outside the known list may read a stored parameter value in those bodies.
//
// The known list (KnownBase entries and knownCardLevelBaseDisplays) is empty and stays empty: nothing is ever added to
// it. Regression test for FRO1728: the Wavetable display read the Position knob in paint and timerCallback.
//
// It also guards the kind "a live display rescales its own axis": every Source/UI file that reads a getModulated...
// getter names the rule its axis follows while the value moves (fixed, fitted to the knobs, or no axis), and a display
// whose axis fits its own content names the frame test that holds its grid still under a CV.
// Regression test for FRO2481: the ADSR graph's time axis fitted the modulated stages, so the whole grid swam with one
// cable.

#include "../SourceScan.h"
#include <gtest/gtest.h>
#include <map>
#include <regex>
#include <set>
#include <string>

namespace {

namespace scan = synth::test::source_scan;

enum class Shows {
    LiveValue,  // a parameter as the processor plays it now (knob plus modulation)
    LiveSignal, // audio or a meter, read from the processor's buffers
    EditorData, // what the user edits (points, steps, curves, a route's range), not a modulated parameter
    LiveFed,    // painted from a value its owner feeds from the processor's modulated getter
    KnownBase,  // still the stored value: the open sweep, see kKnownBaseValueDisplays
};

struct Entry {
    Shows shows;
    const char* why;
};

// Every in-card display under Source/UI/ModuleViews, by file.
const std::map<std::string, Entry>& registeredDisplays() {
    static const std::map<std::string, Entry> displays{
        {"Source/UI/ModuleViews/WavetableDisplayComponent.h", {Shows::LiveValue, "getModulatedScanPosition/Warp"}},
        {"Source/UI/ModuleViews/FrequencyResponseComponent.h", {Shows::LiveValue, "getCurrentCutoff and friends"}},
        {"Source/UI/ModuleViews/ScopeComponent.h", {Shows::LiveSignal, "the module's output buffer"}},
        {"Source/UI/ModuleViews/GainReductionMeterComponent.h", {Shows::LiveSignal, "the gain-reduction meter"}},
        {"Source/UI/ModuleViews/BandMeterComponent.h", {Shows::LiveSignal, "the per-band cut and lift meters"}},
        {"Source/UI/ModuleViews/ThresholdControlComponent.h",
         {Shows::EditorData, "the threshold the user sets, beside the live level"}},
        {"Source/UI/ModuleViews/CurveEditor/CurveDrawGesture.cpp", {Shows::EditorData, "the stroke being drawn"}},
        {"Source/UI/ModuleViews/CurveEditor/CurveEditorDraw.cpp", {Shows::EditorData, "the curve's points"}},
        {"Source/UI/ModuleViews/CurveEditor/CurveEditorPaint.cpp", {Shows::EditorData, "the curve's points"}},
        {"Source/UI/ModuleViews/ModCurve/ModCurveBox.cpp", {Shows::EditorData, "a route's response curve"}},
        {"Source/UI/ModuleViews/ModCurve/ModCurveBox.h", {Shows::EditorData, "a route's response curve"}},
        {"Source/UI/ModuleViews/ModCurve/ModCurveRangeHandle.cpp", {Shows::EditorData, "a route's range"}},
        {"Source/UI/ModuleViews/ModCurve/ModCurveWindow.cpp", {Shows::EditorData, "a route's response curve"}},
        {"Source/UI/ModuleViews/ModReadout/ModReadoutPanel.cpp",
         {Shows::LiveFed, "the knob values ModReadoutModel reads from the modulated getters"}},
        {"Source/UI/ModuleViews/MorphMap/MorphMapInternal.h", {Shows::EditorData, "a stop's focus ring"}},
        {"Source/UI/ModuleViews/ShapeEditor/Formula/FormulaField.cpp", {Shows::EditorData, "the formula being typed"}},
        {"Source/UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.cpp", {Shows::EditorData, "the formula being typed"}},
        {"Source/UI/ModuleViews/ShapeEditor/Formula/FrameStack.cpp", {Shows::EditorData, "the drawn table's frames"}},
        {"Source/UI/ModuleViews/ShapeEditor/Formula/FrameStrip.cpp", {Shows::EditorData, "the drawn table's frames"}},
        {"Source/UI/ModuleViews/ShapeEditor/Formula/HarmonicBars.cpp",
         {Shows::EditorData, "the drawn frame's harmonics"}},
        {"Source/UI/ModuleViews/ShapeEditor/Formula/ShapeFormulaRow.cpp",
         {Shows::EditorData, "the formula being typed"}},
        {"Source/UI/ModuleViews/ShapeEditor/NoteKeyStrip.cpp", {Shows::EditorData, "the per-note keys"}},
        {"Source/UI/ModuleViews/ShapeEditor/PerNoteBar.cpp", {Shows::EditorData, "the per-note switch"}},
        {"Source/UI/ModuleViews/ShapeEditor/ShapeListEditor.cpp", {Shows::EditorData, "the shape list"}},
        {"Source/UI/ModuleViews/ShapeEditor/ShapeListEditorInternal.h", {Shows::EditorData, "the shape list rows"}},
        {"Source/UI/ModuleViews/ShapeEditor/ShapePicker.cpp", {Shows::EditorData, "the shape library"}},
        {"Source/UI/ModuleViews/ShapeEditor/ShapeStackPanel.cpp", {Shows::EditorData, "the shape stack"}},
        {"Source/UI/ModuleViews/DrumSequencer/DrumPatternRow.cpp", {Shows::EditorData, "the eight patterns"}},
        {"Source/UI/ModuleViews/DrumSequencer/DrumSequencerCardView.cpp",
         {Shows::EditorData, "the captions round the drum grid; the hits a pass adds or skips come from the module"}},
        {"Source/UI/ModuleViews/StepGrid/StepGridChordPicker.cpp", {Shows::EditorData, "the chord picker"}},
        {"Source/UI/ModuleViews/StepGrid/StepGridPageStrip.cpp", {Shows::EditorData, "the step pages"}},
        {"Source/UI/ModuleViews/StepGrid/StepGridPaint.cpp", {Shows::EditorData, "the steps"}},
        {"Source/UI/ModuleViews/StepGrid/StepGridPolyHint.cpp", {Shows::EditorData, "the poly hint"}},
        {"Source/UI/ModuleViews/StepGrid/StepGridRandomizePanel.cpp", {Shows::EditorData, "the randomize panel"}},
        {"Source/UI/ModuleViews/SampleWaveformComponent.h",
         {Shows::LiveFed,
          "the playhead and granular scan position: SamplerModule publishes them per block, Position CV included"}},
        {"Source/UI/ModuleViews/EQCurvePaint.cpp",
         {Shows::LiveFed, "the curve, fed from ParametricEQModule::getBandSnapshots (resolved band values)"}},
        {"Source/UI/ModuleViews/EQBandTypeMenu.cpp", {Shows::EditorData, "the band type menu"}},
        {"Source/UI/ModuleViews/EQHintLine.cpp", {Shows::EditorData, "the words for the selection"}},
        {"Source/UI/ModuleViews/EQKeyList.cpp", {Shows::EditorData, "the key bindings"}},
        {"Source/UI/ModuleViews/AllEqs/EqEditLineParts.cpp", {Shows::EditorData, "names of the compared tracks"}},
        {"Source/UI/ModuleViews/AllEqs/EqEditPopover.cpp", {Shows::EditorData, "the list of EQs"}},
        {"Source/UI/ModuleViews/AllEqs/AllEqsToolbar.cpp", {Shows::EditorData, "the toolbar's background"}},
        {"Source/UI/ModuleViews/AllEqs/AllEqsTrackList.cpp", {Shows::EditorData, "the tracks and their EQs"}},
        {"Source/UI/ModuleViews/AllEqs/EqTrackListRow.cpp", {Shows::EditorData, "a track's name, marks and power"}},
        {"Source/UI/ModuleViews/EQCompare/EQClashLabel.cpp", {Shows::EditorData, "a clash's name and tip"}},
        {"Source/UI/ModuleViews/EQCompare/EQComparedNames.cpp",
         {Shows::EditorData, "the compared tracks' names and colours"}},
        {"Source/UI/ModuleViews/EQCompare/EQCompareLayer.cpp",
         {Shows::LiveFed, "the compared channels and their clashes, fed from ChannelListener frames"}},
        {"Source/UI/ModuleViews/EQCompare/EQCompareLook.cpp",
         {Shows::LiveFed, "the compared channels' spectra, fed from ChannelListener frames"}},
        {"Source/UI/ModuleViews/EQCompare/EQComparePopover.cpp", {Shows::EditorData, "the list of tracks"}},
        {"Source/UI/ModuleViews/EQScan/EqClashLane.cpp",
         {Shows::EditorData, "the places a finished scan found, the sections and the playhead"}},
        {"Source/UI/ModuleViews/EQScan/EqClashPlacesPopover.cpp",
         {Shows::EditorData, "the list of places a finished scan found"}},
        {"Source/UI/ModuleViews/EQScan/EqScanResultLine.cpp", {Shows::EditorData, "the words for a scan's result"}},
        {"Source/UI/ModuleViews/EQSuggest/EQSuggest.cpp",
         {Shows::EditorData, "the clock of the listening and of what eases; it draws nothing itself"}},
        {"Source/UI/ModuleViews/EQSuggest/EQSuggestBar.cpp",
         {Shows::EditorData, "how much of the suggestion to use; no parameter of the module"}},
        {"Source/UI/ModuleViews/EQSuggest/EQSuggestGhost.cpp",
         {Shows::LiveFed, "the suggestion over the user's curve, which is fed from getBandSnapshots"}},
        {"Source/UI/ModuleViews/EQCurveGlide.cpp", {Shows::LiveFed, "the curve glide, fed from getBandSnapshots"}},
        {"Source/UI/ModuleViews/MorphMap/MorphMapNotes.cpp",
         {Shows::LiveFed, "each sounding note where its voice plays now, fed by ShapeMapController"}},
        {"Source/UI/ModuleViews/MorphMap/MorphMapPaint.cpp",
         {Shows::LiveFed, "the cursor, fed by ShapeMapController from the adapter"}},
        {"Source/UI/ModuleViews/ShapeEditor/ShapeDropCurve.cpp", {Shows::EditorData, "the drop hint over the curve"}},
        {"Source/UI/ModuleViews/ShapeEditor/ShapeWindowMap.cpp",
         {Shows::LiveFed, "the same cursor in the window, fed the same way"}},
    };
    return displays;
}

// Card-level displays painted from the card's own paint (no display body of their own here), still on the stored
// value. Empty: the ADSR graph follows the modulated stages, and the knob ring's tip is the live modulated value (its
// resting arc end and depth band come from the knob on purpose: how far the value could move). A new entry is never
// added.
const std::map<std::string, const char*>& knownCardLevelBaseDisplays() {
    static const std::map<std::string, const char*> displays{};
    return displays;
}

// How many base-value displays there were when the guard was built. The list may only shrink.
constexpr size_t kKnownBaseValueDisplaysWhenBuilt = 0;

enum class Axis {
    Fixed,   // the axis is a constant range (frequency, dB, frame position), whatever the value does
    KnobFit, // the axis fits what the user set, never the modulated value; frame test required
    None,    // no axis: the value feeds a cursor or a blend
};

struct AxisRule {
    Axis axis;
    const char* why;
    const char* frameTest; // KnobFit only: the test (in Tests/) that holds the grid still while a CV moves
};

// Every Source/UI file that reads a processor's getModulated... getter, with its axis rule.
const std::map<std::string, AxisRule>& modulatedDisplayAxes() {
    static const std::map<std::string, AxisRule> axes{
        {"Source/UI/Graph/ModuleComponent/ModuleComponentEnvelopeCard.cpp",
         {Axis::KnobFit, "the ADSR graph's time axis fits the stage knobs, grown once for a long reach",
          "EnvelopeGraphTimeGridHoldsStillWhileACableMovesAStage"}},
        {"Source/UI/ModuleViews/FrequencyResponseComponent.h",
         {Axis::Fixed, "20 Hz-20 kHz and a fixed dB range", nullptr}},
        {"Source/UI/ModuleViews/WavetableDisplayComponent.h",
         {Axis::Fixed, "the table's frame positions 0..1", nullptr}},
        {"Source/UI/ModuleViews/ModReadout/ModReadoutModel.cpp",
         {Axis::Fixed, "the bar is the knob's own 0..1 travel", nullptr}},
        {"Source/UI/ModuleViews/ShapeEditor/FilterShapesAdapter.cpp",
         {Axis::None, "feeds the morph cursor and the blended response", nullptr}},
        {"Source/UI/ModuleViews/ShapeEditor/LfoShapesAdapter.cpp",
         {Axis::None, "feeds the blended wave, whose axes are the cycle and 0..1", nullptr}},
        {"Source/UI/ModuleViews/ShapeEditor/ModuleShapesAdapter.cpp", {Axis::None, "feeds the morph cursor", nullptr}},
    };
    return axes;
}

const std::regex& displayBodyStart() {
    static const std::regex re(
        R"(\b(paint|paintOverChildren|timerCallback|tick)\s*\([^)]*\)\s*(const\s*)?(override\s*)?(noexcept\s*)?\{)");
    return re;
}

// A stored parameter value read directly: a parameter's get()/getValue(), the host's raw value, or one of the
// processors' knob getters that has a modulated twin.
const std::regex& baseRead() {
    static const std::regex re(
        R"(->get\s*\(\s*\)|\bgetValue\s*\(\s*\)|\bgetRawParameterValue\s*\(|\bgetScanPosition\s*\(|\bgetWarpSignature\s*\(\s*\))");
    return re;
}

const std::regex& modulatedRead() {
    static const std::regex re(R"(\bget(Modulated|Current)\w*\s*\()");
    return re;
}

// The text of every display body in `text` (brace-matched from each body start).
std::string displayBodies(const std::string& text) {
    std::string bodies;
    if (!scan::mentionsAny(text, {"paint", "timerCallback", "tick"}))
        return bodies;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), displayBodyStart()); it != std::sregex_iterator();
         ++it) {
        size_t i = (size_t)(it->position() + it->length());
        const size_t start = i;
        for (int depth = 1; depth > 0 && i < text.size(); ++i)
            depth += text[i] == '{' ? 1 : text[i] == '}' ? -1 : 0;
        bodies += text.substr(start, i - start) + "\n";
    }
    return bodies;
}

std::map<std::string, std::string> discoveredDisplays() {
    std::map<std::string, std::string> found;
    for (const auto& [file, text] : scan::sourceTexts())
        if (file.rfind("Source/UI/ModuleViews/", 0) == 0)
            if (auto bodies = displayBodies(text); !bodies.empty())
                found[file] = bodies;
    return found;
}

} // namespace

TEST(DisplaysShowModulatedValue, EveryModuleViewsDisplayIsRegisteredWithWhatItShows) {
    const auto found = discoveredDisplays();
    ASSERT_GT(found.size(), 10u) << "the scan found no displays: is Source/ where the test expects it?";
    for (const auto& [file, bodies] : found)
        EXPECT_TRUE(registeredDisplays().count(file))
            << "not registered: " << file << " paints or ticks; add it to registeredDisplays() with what it shows";
    for (const auto& [file, entry] : registeredDisplays())
        EXPECT_TRUE(found.count(file)) << "stale: " << file << " no longer paints or ticks; remove it";
}

TEST(DisplaysShowModulatedValue, NoDisplayReadsAStoredValueUnlessItIsAKnownOffender) {
    for (const auto& [file, bodies] : discoveredDisplays()) {
        const auto entry = registeredDisplays().find(file);
        if (entry == registeredDisplays().end() || entry->second.shows == Shows::KnownBase)
            continue;
        std::smatch m;
        EXPECT_FALSE(std::regex_search(bodies, m, baseRead()))
            << file << " reads a stored value (" << m.str() << ") in paint or timerCallback; show the processor's "
            << "modulated value (as getModulatedScanPosition or getCurrentCutoff do), or say why the stored one is "
            << "right by registering it";
    }
}

TEST(DisplaysShowModulatedValue, EveryLiveValueDisplayReadsTheModulatedGetter) {
    const auto found = discoveredDisplays();
    for (const auto& [file, entry] : registeredDisplays()) {
        if (entry.shows != Shows::LiveValue || !found.count(file))
            continue;
        EXPECT_TRUE(std::regex_search(found.at(file), modulatedRead()))
            << file << " is registered as showing the live value (" << entry.why
            << ") but no paint or timerCallback reads a getModulated.../getCurrent... getter";
    }
}

TEST(DisplaysShowModulatedValue, EveryLiveFedDisplayIsFedFromTheModulatedGetterOfFilterAndLfo) {
    const auto& texts = scan::sourceTexts();
    const std::string feeder = "Source/UI/ModuleViews/ShapeEditor/ModuleShapesAdapter.cpp";
    ASSERT_TRUE(texts.count(feeder)) << feeder << " is gone: update the guard to the new feeder";
    const auto& text = texts.at(feeder);
    bool any = false;
    for (const auto& [file, entry] : registeredDisplays())
        any = any || entry.shows == Shows::LiveFed;
    ASSERT_TRUE(any);
    for (const char* module : {"FilterModule", "LFOModule"}) {
        EXPECT_NE(text.find(std::string("const ") + module + "*"), std::string::npos)
            << feeder << " does not branch on " << module;
    }
    // Each module's branch reads its getModulated... getter, not the knob.
    for (const char* var : {"filter", "lfo"})
        EXPECT_TRUE(std::regex_search(text, std::regex(std::string(var) + R"(->getModulated\w*\s*\()")))
            << feeder << " feeds the cursor without a getModulated... read for " << var;
}

TEST(DisplaysShowModulatedValue, EveryModulatedDisplayNamesItsAxisRule) {
    const std::regex reads(R"(\bgetModulated\w*\s*\()");
    std::set<std::string> readers;
    for (const auto& [file, text] : scan::sourceTexts())
        if (file.rfind("Source/UI/", 0) == 0 && scan::mentionsAny(text, {"getModulated"}) &&
            std::regex_search(text, reads))
            readers.insert(file);
    ASSERT_FALSE(readers.empty());
    for (const auto& file : readers)
        EXPECT_TRUE(modulatedDisplayAxes().count(file))
            << file << " reads a modulated value: register its axis rule in modulatedDisplayAxes() (an axis fitted to "
            << "the modulated value swims under a CV; fit it to the knobs or keep it fixed)";
    for (const auto& [file, rule] : modulatedDisplayAxes())
        EXPECT_TRUE(readers.count(file)) << "stale: " << file << " no longer reads a modulated value; remove it";
}

TEST(DisplaysShowModulatedValue, EveryKnobFittedAxisHasAFrameTestThatHoldsItsGridStill) {
    const juce::File tests(TESTS_ROOT_DIR);
    std::string testText;
    for (const auto& f : tests.findChildFiles(juce::File::findFiles, true, "*.cpp"))
        testText += f.loadFileAsString().toStdString();
    for (const auto& [file, rule] : modulatedDisplayAxes()) {
        if (rule.axis != Axis::KnobFit)
            continue;
        ASSERT_NE(rule.frameTest, nullptr) << file;
        EXPECT_NE(testText.find(std::string(", ") + rule.frameTest + ")"), std::string::npos)
            << file << " fits its axis to the knobs but its frame test " << rule.frameTest << " is gone";
    }
    const auto& texts = scan::sourceTexts();
    const std::string envelope = "Source/UI/Graph/ModuleComponent/ModuleComponentEnvelopeCard.cpp";
    ASSERT_TRUE(texts.count(envelope));
    EXPECT_NE(texts.at(envelope).find("setVisibleRangeOverride("), std::string::npos)
        << "the ADSR graph no longer sets its own time axis, so the editor fits it to the modulated stages again";
}

TEST(DisplaysShowModulatedValue, TheKnownBaseValueListOnlyShrinks) {
    size_t known = knownCardLevelBaseDisplays().size();
    for (const auto& [file, entry] : registeredDisplays())
        known += entry.shows == Shows::KnownBase ? 1 : 0;
    EXPECT_LE(known, kKnownBaseValueDisplaysWhenBuilt)
        << "a display was added to the known base-value list; make it show the modulated value instead";

    const auto& texts = scan::sourceTexts();
    for (const auto& [file, why] : knownCardLevelBaseDisplays())
        EXPECT_TRUE(texts.count(file)) << "stale: " << file << " is gone; remove it from the known list";
}
