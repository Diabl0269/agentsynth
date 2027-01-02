// SourcesDefaultLayoutTests.cpp
//
// The designed default card layouts of the Sources family (Oscillator, Noise, Sampler, Drum Kit, Pluck, Mallet, LFO),
// drawn by real cards on a canvas with no override: the lanes in order with their titles, the widgets the design
// names, the conditions (a swap keeps its cell, a dim keeps its cell and stays focusable), the mode row with its
// pills, and the size estimate against the real card.
// Source/UI/Graph/CardBody/DefaultLayouts/DefaultCardLayoutsSources.cpp.

#include "../../../Layout/NativeWindowTestGuard.h"
#include "../../GraphEditor/GraphEditorTestHelpers.h"
#include "../CardBodyTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyMeasure.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/CardWidgets/PitchKeyPill.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/ModuleViews/SampleWaveformComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

using namespace cardbody_test;
using synth::theme::AppLookAndFeel;

namespace {

struct Card {
    NodeID id;
    ModuleComponent* card = nullptr;
    synth::CardBody* body = nullptr;
};

Card build(CardCanvas& canvas, const juce::String& type) {
    Card result;
    result.id = canvas.add(synth::AIStateMapper::createModule(type), 0, 0);
    canvas.editor.updateComponents();
    result.card = canvas.card(result.id);
    result.body = result.card->getCardBody();
    return result;
}

void flip(CardCanvas& canvas, const Card& card, const juce::String& paramId, float plainValue) {
    auto* param = findParameterByID(canvas.processor(card.id), paramId);
    ASSERT_NE(param, nullptr) << paramId;
    param->setValueNotifyingHost(param->convertTo0to1(plainValue));
    card.body->flushPendingConditionUpdate();
}

// The titles of the body's sections, top to bottom, the footer left out; "" for an untitled one.
std::vector<juce::String> sectionTitles(const Card& card) {
    std::vector<juce::String> titles;
    for (const auto& section : card.body->getPlan().sections)
        if (!section.footer)
            titles.push_back(section.title.value_or(juce::String()));
    return titles;
}

synth::CardBodyItem::Kind kindOf(const Card& card, const juce::String& paramId) {
    const auto& plan = card.body->getPlan();
    return plan.items[(size_t)plan.findParam(paramId)].kind;
}

bool isPill(const juce::Component* component) {
    return component != nullptr && (bool)component->getProperties()[AppLookAndFeel::kTogglePillProperty];
}

juce::Component* widget(const Card& card, const juce::String& paramId) { return card.body->findWidget(paramId); }

// The id of the section (mode row, lane) a control is placed in.
juce::String sectionOf(const Card& card, const juce::String& paramId) {
    const auto& plan = card.body->getPlan();
    const int item = plan.findParam(paramId);
    return item < 0 || plan.items[(size_t)item].section < 0
               ? juce::String("<none>")
               : plan.sections[(size_t)plan.items[(size_t)item].section].id;
}

void expectInSection(const Card& card, const juce::String& sectionId, std::initializer_list<const char*> paramIds) {
    for (const auto* paramId : paramIds)
        EXPECT_EQ(sectionOf(card, paramId), sectionId) << paramId;
}

// The mode row is one line: its selector on the left, its pills to the right of it, all above the first lane.
void expectModeRowPill(const Card& card, const juce::String& selectorId, const juce::String& pillId) {
    auto* selector = widget(card, selectorId);
    auto* pill = widget(card, pillId);
    ASSERT_NE(selector, nullptr);
    ASSERT_NE(pill, nullptr);
    EXPECT_TRUE(isPill(pill)) << pillId;
    EXPECT_GE(pill->getX(), selector->getRight()) << pillId << " sits right of " << selectorId;
    EXPECT_LT(pill->getBottom(), widget(card, "level")->getY()) << pillId << " is above the lanes";
}

// The widgets named by `paramIds` sit top to bottom in that order (a repeated row is allowed).
void expectTopToBottom(const Card& card, std::initializer_list<const char*> paramIds) {
    int previousY = -1;
    for (const auto* paramId : paramIds) {
        auto* w = widget(card, paramId);
        ASSERT_NE(w, nullptr) << paramId;
        EXPECT_GE(w->getY(), previousY) << paramId << " is out of order";
        previousY = w->getY();
    }
}

void expectOnOneRow(const Card& card, std::initializer_list<const char*> paramIds) {
    const int y = widget(card, *paramIds.begin())->getY();
    for (const auto* paramId : paramIds)
        EXPECT_EQ(widget(card, paramId)->getY(), y) << paramId;
}

// Greyed out but still a control: enabled, a Tab stop, with its caption greyed too.
void expectDimmedAndOperable(const Card& card, const juce::String& paramId, bool dimmed) {
    SCOPED_TRACE(paramId.toStdString());
    auto* w = widget(card, paramId);
    ASSERT_NE(w, nullptr);
    EXPECT_EQ(AppLookAndFeel::paintsDimmed(*w), dimmed);
    EXPECT_TRUE(w->isEnabled());
    EXPECT_TRUE(w->getWantsKeyboardFocus());
    const auto tabbable = card.card->createKeyboardFocusTraverser()->getAllComponents(card.card);
    EXPECT_NE(std::find(tabbable.begin(), tabbable.end(), w), tabbable.end());
}

} // namespace

// ---- Oscillator -------------------------------------------------------------------------------------

TEST(SourcesDefaultLayout, OscillatorHasItsDesignedLanesAndWidgets) {
    CardCanvas canvas;
    const auto osc = build(canvas, "Oscillator");
    EXPECT_EQ(sectionTitles(osc),
              (std::vector<juce::String>{"", "Pitch", juce::String::fromUTF8("Shape \xc2\xb7 Voice"), "Out"}));
    EXPECT_EQ(kindOf(osc, "waveform"), synth::CardBodyItem::Kind::Segmented);
    EXPECT_NE(dynamic_cast<synth::ui::CardSegmentedSwitch*>(widget(osc, "waveform")), nullptr);
    expectInSection(osc, "mode", {"waveform", "poly"});
    expectInSection(osc, "pitch", {"octave", "coarse", "fine", "glide", "fixedRate"});
    expectInSection(osc, "shape-voice", {"pulseWidth", "unison", "detune", "blend", "width"});
    expectInSection(osc, "out", {"pan", "level"});
    EXPECT_TRUE(osc.body->hasMoreRow()) << "Phase and Rand wait in the More controls row";
    EXPECT_FALSE(osc.body->hasFooter()) << "Poly sits in the mode row";
    expectModeRowPill(osc, "waveform", "poly");
    EXPECT_GT(widget(osc, "poly")->getX(), widget(osc, "waveform")->getRight());
    EXPECT_GT(widget(osc, "level")->getX(), widget(osc, "unison")->getX()) << "the Out lane is the last, at the right";
}

TEST(SourcesDefaultLayout, OscillatorBlendKnobReadsAsPercentAtItsDefault) {
    CardCanvas canvas;
    const auto osc = build(canvas, "Oscillator");
    auto* blend = dynamic_cast<juce::Slider*>(widget(osc, "blend"));
    ASSERT_NE(blend, nullptr);
    EXPECT_EQ(blend->getTextFromValue(blend->getValue()), "75 %");
    EXPECT_NEAR(blend->getValueFromText("60"), 0.6, 1e-6);
    EXPECT_NEAR(blend->getValueFromText("60%"), 0.6, 1e-6);
}

TEST(SourcesDefaultLayout, OscillatorDetuneDimsAtOneVoiceAndPulseWidthUnlessSquare) {
    CardCanvas canvas;
    const auto osc = build(canvas, "Oscillator");
    const auto detune = widget(osc, "detune")->getBounds();
    const auto pulse = widget(osc, "pulseWidth")->getBounds();
    const auto size = osc.card->getBounds();
    expectDimmedAndOperable(osc, "detune", true);
    expectDimmedAndOperable(osc, "blend", true);
    expectDimmedAndOperable(osc, "width", true);
    expectDimmedAndOperable(osc, "pulseWidth", true);

    flip(canvas, osc, "unison", 3.0f);
    expectDimmedAndOperable(osc, "detune", false);
    expectDimmedAndOperable(osc, "blend", false);
    expectDimmedAndOperable(osc, "width", false);
    expectDimmedAndOperable(osc, "pulseWidth", true);
    flip(canvas, osc, "waveform", 1.0f); // Square
    expectDimmedAndOperable(osc, "pulseWidth", false);
    flip(canvas, osc, "waveform", 2.0f); // Saw
    expectDimmedAndOperable(osc, "pulseWidth", true);
    flip(canvas, osc, "unison", 1.0f);
    expectDimmedAndOperable(osc, "detune", true);

    EXPECT_EQ(widget(osc, "detune")->getBounds(), detune) << "a dim keeps its cell";
    EXPECT_EQ(widget(osc, "pulseWidth")->getBounds(), pulse);
    EXPECT_EQ(osc.card->getBounds(), size) << "and never resizes the card";
}

// ---- Noise ------------------------------------------------------------------------------------------

TEST(SourcesDefaultLayout, NoiseHasATypeSwitchThenColorAndLevelInTheirLanes) {
    CardCanvas canvas;
    const auto noise = build(canvas, "Noise");
    EXPECT_EQ(kindOf(noise, "noiseType"), synth::CardBodyItem::Kind::Segmented);
    expectInSection(noise, "mode", {"noiseType", "poly"});
    expectInSection(noise, "shape", {"color"});
    expectInSection(noise, "out", {"level"});
    expectTopToBottom(noise, {"noiseType", "color"});
    EXPECT_FALSE(noise.body->hasMoreRow());
    EXPECT_FALSE(noise.body->hasFooter());
    expectModeRowPill(noise, "noiseType", "poly");
}

// ---- Sampler ----------------------------------------------------------------------------------------

TEST(SourcesDefaultLayout, SamplerHasItsWaveformThenTheModeRowAndTheLanes) {
    CardCanvas canvas;
    const auto sampler = build(canvas, "Sampler");
    EXPECT_EQ(sectionTitles(sampler), (std::vector<juce::String>{"", "Pitch", "Shape", "Out"}));
    EXPECT_EQ(kindOf(sampler, "playMode"), synth::CardBodyItem::Kind::Segmented);
    expectInSection(sampler, "mode", {"playMode", "loop", "reverse", "chords"});
    expectInSection(sampler, "pitch", {"pitch", "rootNote", "fine", "pitchSpread"});
    expectInSection(sampler, "shape", {"grainSize", "density", "spray", "scan"});
    for (const auto* paramId : {"start", "end"})
        EXPECT_EQ(widget(sampler, paramId), nullptr) << paramId << " is a handle on the waveform, not a body widget";
    expectInSection(sampler, "out", {"level"});
    EXPECT_TRUE(sampler.body->hasMoreRow()) << "Grain Shape, Stereo Spread and the unison knobs";
    EXPECT_FALSE(sampler.body->hasFooter());

    // The waveform and its load row are card chrome above the body: one panel, not two.
    int waveforms = 0;
    for (auto* child : sampler.card->getChildren())
        if (dynamic_cast<SampleWaveformComponent*>(child) != nullptr) {
            ++waveforms;
            EXPECT_LT(child->getBottom(), widget(sampler, "playMode")->getY());
        }
    EXPECT_EQ(waveforms, 1);

    for (const auto* paramId : {"loop", "reverse", "chords"})
        expectModeRowPill(sampler, "playMode", paramId);
}

TEST(SourcesDefaultLayout, SamplerGrainsDimUntilTheModeIsGranular) {
    CardCanvas canvas;
    const auto sampler = build(canvas, "Sampler");
    const auto size = sampler.card->getBounds();
    const auto grainSize = widget(sampler, "grainSize")->getBounds();
    expectInSection(sampler, "shape", {"grainSize", "density", "spray"});
    for (const auto* paramId : {"grainSize", "density", "spray"}) {
        EXPECT_TRUE(widget(sampler, paramId)->isVisible()) << paramId << " keeps its cell and its CV jack";
        expectDimmedAndOperable(sampler, paramId, true);
    }

    flip(canvas, sampler, "playMode", 1.0f);
    for (const auto* paramId : {"grainSize", "density", "spray"})
        expectDimmedAndOperable(sampler, paramId, false);
    flip(canvas, sampler, "playMode", 0.0f);
    expectDimmedAndOperable(sampler, "density", true);
    EXPECT_EQ(widget(sampler, "grainSize")->getBounds(), grainSize);
    EXPECT_EQ(sampler.card->getBounds(), size) << "a mode switch never resizes the card";
}

// Pitch Spread, Scan and Chords give their cells to Voices, Release and Release Sound in Instrument mode; Grain
// Shape and Stereo Spread wait in the More row. Whatever shows is dimmed (and still operable) unless the mode is
// Granular, and a mode switch never resizes the card or overlaps two controls.
TEST(SourcesDefaultLayout, SamplerGranularControlsDimUnlessGranularAndNeverResizeTheCard) {
    CardCanvas canvas;
    const auto sampler = build(canvas, "Sampler");
    ASSERT_TRUE(sampler.body->hasMoreRow());
    for (const auto* paramId : {"grainShape", "stereoSpread"})
        EXPECT_FALSE(widget(sampler, paramId)->isVisible()) << paramId << " waits in the folded More row";
    sampler.body->setMoreUnfolded(true);
    const auto size = sampler.card->getBounds();
    EXPECT_EQ(size.getWidth(), 404) << "a wider card would overlap a saved neighbour";

    const juce::StringArray granularOnly{"grainShape", "pitchSpread", "stereoSpread", "scan", "chords"};
    for (const float mode : {0.0f, 1.0f, 2.0f}) { // Sample, Granular, Instrument
        flip(canvas, sampler, "playMode", mode);
        for (const auto& paramId : granularOnly) {
            const bool replaced =
                mode == 2.0f && (paramId == "pitchSpread" || paramId == "scan" || paramId == "chords");
            EXPECT_EQ(widget(sampler, paramId)->isVisible(), !replaced) << paramId << " in mode " << mode;
            if (!replaced)
                expectDimmedAndOperable(sampler, paramId, mode != 1.0f);
        }
        EXPECT_EQ(sampler.card->getBounds(), size) << "a mode switch never resizes the card";
        const auto& items = sampler.body->getPlan().items;
        for (const auto& first : items)
            for (const auto& second : items)
                if (&first != &second && first.widget->isVisible() && second.widget->isVisible())
                    EXPECT_FALSE(first.widget->getBounds().intersects(second.widget->getBounds()))
                        << first.param->paramID << " over " << second.param->paramID << " in mode " << mode;
    }
}

// The More row holds the unison knobs and, in Sample and Granular, the Glide that Instrument mode has on its card.
TEST(SourcesDefaultLayout, SamplerMoreRowHoldsUnisonAndGlide) {
    CardCanvas canvas;
    const auto sampler = build(canvas, "Sampler");
    for (const auto* paramId : {"unison", "detune", "blend", "width", "sampleGlide"})
        EXPECT_FALSE(widget(sampler, paramId)->isVisible()) << paramId << " waits in the folded More row";
    auto* more = sampler.body->getMoreButton();
    EXPECT_EQ(more->getTitle(), "More controls (7)");
    sampler.body->setMoreUnfolded(true);
    const auto size = sampler.card->getBounds();

    for (const auto* paramId : {"detune", "blend", "width"})
        expectDimmedAndOperable(sampler, paramId, true);
    flip(canvas, sampler, "unison", 4.0f);
    for (const auto* paramId : {"detune", "blend", "width"})
        expectDimmedAndOperable(sampler, paramId, false);

    // Tab walks them in the order they were added, after the older More controls.
    const auto tabbable = sampler.card->createKeyboardFocusTraverser()->getAllComponents(sampler.card);
    std::vector<std::ptrdiff_t> at;
    for (const auto* paramId : {"stereoSpread", "unison", "detune", "blend", "width", "sampleGlide"}) {
        const auto found = std::find(tabbable.begin(), tabbable.end(), widget(sampler, paramId));
        ASSERT_NE(found, tabbable.end()) << paramId;
        at.push_back(found - tabbable.begin());
    }
    EXPECT_TRUE(std::is_sorted(at.begin(), at.end()));

    for (const float mode : {1.0f, 2.0f, 0.0f}) { // Granular, Instrument, Sample
        flip(canvas, sampler, "playMode", mode);
        EXPECT_EQ(widget(sampler, "sampleGlide")->isVisible(), mode != 2.0f) << mode;
        EXPECT_TRUE(widget(sampler, "unison")->isVisible()) << mode;
        EXPECT_EQ(more->getTitle(), mode == 2.0f ? "More controls (6)" : "More controls (7)");
        EXPECT_EQ(sampler.card->getBounds(), size) << "a mode switch never resizes the card";
    }
    flip(canvas, sampler, "playMode", 1.0f);
    flip(canvas, sampler, "chords", 1.0f);
    expectDimmedAndOperable(sampler, "sampleGlide", true);
    flip(canvas, sampler, "chords", 0.0f);
    expectDimmedAndOperable(sampler, "sampleGlide", false);
}

// A mode switch while the row is still opening: its Glide must end up as the new mode wants it, not as the fade
// found it.
TEST(SourcesDefaultLayout, SamplerModeSwitchWhileTheMoreRowOpensKeepsGlideRight) {
    struct AnimateOffScreen {
        AnimateOffScreen() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
        ~AnimateOffScreen() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(false); }
    } const animate;
    for (const bool startsInInstrument : {false, true}) {
        SCOPED_TRACE(startsInInstrument);
        CardCanvas canvas;
        const auto sampler = build(canvas, "Sampler");
        flip(canvas, sampler, "playMode", startsInInstrument ? 2.0f : 0.0f);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        sampler.body->setMoreUnfolded(true);
        synth::ui::FadeVisibility::stepAllForTest(0.5f);
        flip(canvas, sampler, "playMode", startsInInstrument ? 0.0f : 2.0f);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        EXPECT_EQ(widget(sampler, "sampleGlide")->isVisible(), startsInInstrument);
        EXPECT_TRUE(widget(sampler, "unison")->isVisible());
    }
}

// ---- LFO --------------------------------------------------------------------------------------------

TEST(SourcesDefaultLayout, LfoHasItsDesignedWidgetsInOrder) {
    CardCanvas canvas;
    const auto lfo = build(canvas, "LFO");
    EXPECT_EQ(kindOf(lfo, "shape"), synth::CardBodyItem::Kind::Choice) << "six values do not fit one switch";
    EXPECT_EQ(kindOf(lfo, "mode"), synth::CardBodyItem::Kind::Toggle) << "the Sync caption button, not a switch";
    EXPECT_EQ(kindOf(lfo, "rateHz"), synth::CardBodyItem::Kind::KnobLarge);
    expectTopToBottom(lfo, {"shape", "rateHz"});
    EXPECT_LT(widget(lfo, "shape")->getY(), widget(lfo, "phase")->getY()) << "the lanes are under the mode row";
    EXPECT_EQ(widget(lfo, "rateHz")->getHeight(), 80) << "the large dial";
    EXPECT_FALSE(lfo.body->hasMoreRow());
    for (const auto* paramId : {"bipolar", "retrig"})
        EXPECT_TRUE(isPill(widget(lfo, paramId))) << paramId;
}

TEST(SourcesDefaultLayout, LfoRateSwapsHzAndDivisionInOneCell) {
    CardCanvas canvas;
    const auto lfo = build(canvas, "LFO");
    auto* hz = widget(lfo, "rateHz");
    auto* division = widget(lfo, "rateSync");
    const auto size = lfo.card->getBounds();
    const auto level = widget(lfo, "level")->getBounds();

    // Sync is on by default: the division shows and the Hz dial waits in the same cell.
    EXPECT_TRUE(division->isVisible());
    EXPECT_FALSE(hz->isVisible());
    EXPECT_TRUE(lfo.body->isSwappedOut(*hz));
    EXPECT_EQ(hz->getBounds(), division->getBounds()) << "the length knob stands exactly where the Hz knob does";
    const auto hzTop = hz->getY();

    flip(canvas, lfo, "mode", 0.0f);
    EXPECT_TRUE(hz->isVisible());
    EXPECT_FALSE(division->isVisible());
    EXPECT_TRUE(lfo.body->isSwappedOut(*division));
    EXPECT_EQ(hz->getY(), hzTop);
    EXPECT_EQ(hz->getBounds(), division->getBounds());
    EXPECT_EQ(lfo.card->getBounds(), size) << "a swap never resizes the card";
    EXPECT_EQ(widget(lfo, "level")->getBounds(), level) << "nor moves a neighbour";
    EXPECT_FALSE(lfo.body->hasMoreRow()) << "a swapped-out control never joins More";
}

TEST(SourcesDefaultLayout, OscillatorFixedRateSwapsWithGlideInOneCell) {
    CardCanvas canvas;
    const auto osc = build(canvas, "Oscillator");
    auto* glide = widget(osc, "glide");
    auto* fixedRate = widget(osc, "fixedRate");
    const auto size = osc.card->getBounds();
    const auto glideBounds = glide->getBounds();

    // Follow notes is the default: Glide shows and Fixed rate waits in its cell.
    EXPECT_TRUE(glide->isVisible());
    EXPECT_FALSE(fixedRate->isVisible());
    EXPECT_TRUE(osc.body->isSwappedOut(*fixedRate));

    flip(canvas, osc, "rateMode", 1.0f);
    EXPECT_TRUE(fixedRate->isVisible());
    EXPECT_FALSE(glide->isVisible());
    EXPECT_EQ(fixedRate->getY(), glideBounds.getY());
    EXPECT_EQ(fixedRate->getX(), glideBounds.getX());
    EXPECT_EQ(osc.card->getBounds(), size) << "a swap never resizes the card";
    EXPECT_TRUE(osc.body->isSwappedOut(*glide));
}

TEST(SourcesDefaultLayout, LfoGlideDimsUnlessTheShapeIsSampleAndHold) {
    CardCanvas canvas;
    const auto lfo = build(canvas, "LFO");
    const auto glide = widget(lfo, "glide")->getBounds();
    const auto size = lfo.card->getBounds();
    expectDimmedAndOperable(lfo, "glide", true);
    flip(canvas, lfo, "shape", 4.0f); // S&H
    expectDimmedAndOperable(lfo, "glide", false);
    flip(canvas, lfo, "shape", 3.0f); // Square
    expectDimmedAndOperable(lfo, "glide", true);
    EXPECT_EQ(widget(lfo, "glide")->getBounds(), glide);
    EXPECT_EQ(lfo.card->getBounds(), size);
}

// Picking Custom on the Shape combo still opens the card's custom-wave editor.
TEST(SourcesDefaultLayout, LfoCustomShapeStillOpensTheCurveEditor) {
    CardCanvas canvas;
    const auto lfo = build(canvas, "LFO");
    auto editorVisible = [&] {
        for (auto* child : lfo.card->getChildren())
            if (child->getTitle() == "LFO custom wave")
                return child->isVisible();
        ADD_FAILURE() << "no custom wave editor on the card";
        return false;
    };
    EXPECT_FALSE(editorVisible());
    const int height = lfo.card->getHeight();

    flip(canvas, lfo, "shape", 5.0f); // Custom
    EXPECT_TRUE(editorVisible());
    EXPECT_GT(lfo.card->getHeight(), height);

    flip(canvas, lfo, "shape", 0.0f);
    EXPECT_FALSE(editorVisible());
    EXPECT_EQ(lfo.card->getHeight(), height);
}

// A segmented switch gives each value an equal share of the 256 px body; the look-and-feel squeezes a
// name to 70% of its width before it ellipsises, so every value must fit at that scale.
TEST(SourcesDefaultLayout, EverySegmentedValueFitsItsSegment) {
    CardCanvas canvas;
    for (const auto& [type, paramId] : std::vector<std::pair<juce::String, juce::String>>{
             {"Oscillator", "waveform"}, {"Noise", "noiseType"}, {"Sampler", "playMode"}}) {
        SCOPED_TRACE(type.toStdString());
        const auto card = build(canvas, type);
        auto* shape = dynamic_cast<synth::ui::CardSegmentedSwitch*>(widget(card, paramId));
        ASSERT_NE(shape, nullptr);
        for (int i = 0; i < shape->getNumSegments(); ++i) {
            auto* segment = shape->getSegment(i);
            const juce::Font font(juce::FontOptions(15.0f));
            EXPECT_LE(juce::GlyphArrangement::getStringWidth(font, segment->getButtonText()) * 0.7f,
                      (float)segment->getWidth() - 8.0f)
                << segment->getButtonText();
        }
    }
}

// ---- Every module of the family ----------------------------------------------------------------------

TEST(SourcesDefaultLayout, TheEstimateEqualsTheRealCardSize) {
    CardCanvas canvas;
    for (const juce::String type : {"Oscillator", "Noise", "Sampler", "Drum Kit", "Pluck", "Mallet", "LFO"}) {
        SCOPED_TRACE(type.toStdString());
        const auto card = build(canvas, type);
        const auto estimate = synth::measureDataDrivenCardSize(type);
        ASSERT_TRUE(estimate.has_value());
        EXPECT_EQ(*estimate, juce::Point<int>(card.card->getWidth(), card.card->getHeight()));
        const auto g = synth::cardbody::BodyGeometry::forCardWidth(card.card->getWidth());
        EXPECT_EQ(card.body->layout(100, g, false), card.body->layout(100, g, true));
    }
}

TEST(SourcesDefaultLayout, EveryControlIsReachableNamedAndHasATooltip) {
    CardCanvas canvas;
    for (const juce::String type : {"Oscillator", "Noise", "Sampler", "Drum Kit", "Pluck", "Mallet", "LFO"}) {
        SCOPED_TRACE(type.toStdString());
        const auto card = build(canvas, type);
        const auto tabbable = card.card->createKeyboardFocusTraverser()->getAllComponents(card.card);
        for (const auto& item : card.body->getPlan().items) {
            ASSERT_NE(item.param, nullptr);
            SCOPED_TRACE(item.param->paramID.toStdString());
            // The Song key pill is a group: its switch is the Tab stop.
            auto* pill = dynamic_cast<synth::ui::PitchKeyPill*>(item.widget);
            juce::Component* w = pill != nullptr ? &pill->getSwitch() : item.widget;
            ASSERT_NE(w, nullptr);
            EXPECT_TRUE(w->getWantsKeyboardFocus());
            EXPECT_TRUE(w->getTitle().isNotEmpty());
            auto* client = dynamic_cast<juce::SettableTooltipClient*>(w);
            ASSERT_NE(client, nullptr);
            EXPECT_TRUE(client->getTooltip().isNotEmpty());
            if (w->isVisible()) // a swapped-out or hidden-section control is not in the Tab order
                EXPECT_NE(std::find(tabbable.begin(), tabbable.end(), w), tabbable.end()) << "a Tab stop";
        }
        for (const auto& section : card.body->getPlan().sections)
            if (section.title.has_value())
                EXPECT_NE(*section.title, section.title->toUpperCase()) << "titles are sentence case";
    }
}

// Pluck's Body and Mallet's Resonator are the same idea, so their tooltips share their words; Mallet's Tremolo is a
// different sound and its tooltip says what it does instead.
TEST(SourcesDefaultLayout, BodyAndResonatorShareTheirTooltipWordsAndTremoloSaysWhatItDoes) {
    CardCanvas canvas;
    const auto tipOf = [&](const juce::String& type, const juce::String& paramId) -> juce::String {
        const auto card = build(canvas, type);
        for (const auto& item : card.body->getPlan().items)
            if (item.param != nullptr && item.param->paramID == paramId)
                if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(item.widget))
                    return client->getTooltip();
        return {};
    };
    const auto body = tipOf("Pluck", "body");
    const auto resonator = tipOf("Mallet", "resonator");
    const auto tremolo = tipOf("Mallet", "tremolo");
    const juce::String shared = "How much the instrument's body resonance rings under the note";
    EXPECT_TRUE(body.startsWith("Body. " + shared)) << body;
    EXPECT_TRUE(resonator.startsWith("Resonator. " + shared)) << resonator;
    EXPECT_TRUE(tremolo.startsWith("Tremolo. How deep the volume wobbles")) << tremolo;
    EXPECT_FALSE(tremolo.contains("body")) << "Tremolo is not a body resonance";
}

TEST(SourcesDefaultLayout, TheDefaultsOnlyNameParametersThatExistAndPolyOnlyInTheModeRow) {
    const auto& defaults = synth::DefaultCardLayouts::builtIn();
    for (const juce::String type :
         {"Oscillator", "Noise", "Sampler", "Drum Kit", "Pluck", "Mallet", "LFO", "Wavetable"}) {
        SCOPED_TRACE(type.toStdString());
        const auto* entry = defaults.find(type);
        ASSERT_NE(entry, nullptr);
        int revision = 2;
        if (type == "Drum Kit" || type == "Oscillator")
            revision = 4;
        else if (type == "Sampler")
            revision = 6; // Start and End left the card body for the waveform
        else if (type == "LFO")
            revision = 6; // Morph Z, then the large synced Rate knob, then Morph 4 to 6 joined
        else if (type == "Wavetable")
            revision = 4; // FM and its Ratio joined the Shape lane
        EXPECT_EQ(entry->defaultRevision, revision);
        auto module = synth::AIStateMapper::createModule(type);
        for (const auto& section : entry->layout.sections)
            for (const auto& item : section.items)
                if (const auto* param = std::get_if<synth::CardParamItem>(&item)) {
                    EXPECT_NE(findParameterByID(module.get(), param->paramId), nullptr) << param->paramId;
                    if (param->paramId == "poly")
                        EXPECT_EQ(section.id, synth::CardSection::kModeRowId) << "Poly is placed only in the mode row";
                    if (param->when.has_value())
                        EXPECT_NE(findParameterByID(module.get(), param->when->param), nullptr);
                }
    }
}

// ---- Joined Left/Right jacks -------------------------------------------------------------------------
// Pan, and the unison Width, are disabled (dimmed, with a tooltip saying how to get them back) while a split-block
// module's jacks are joined into a jack that carries a single leg: a Filter, a VCA, a poly Oscillator or Wavetable. A
// mono-mode Oscillator or Wavetable's joined jack owns both legs, so both knobs stay live there. Splitting the jacks,
// or a saved split module, has them enabled; effect modules keep their raw legs and are never affected.

namespace {

constexpr const char* kPanHint = "Split the Left/Right jacks to pan";
constexpr const char* kWidthHint = "Split the Left/Right jacks to spread the voices";

struct JoinedCard {
    NodeID id;
    ModuleComponent* card = nullptr;
    juce::AudioProcessor* module = nullptr;
};

JoinedCard buildJoined(CardCanvas& canvas, const juce::String& type, bool joined) {
    JoinedCard result;
    result.id = canvas.add(synth::AIStateMapper::createModule(type), 0, 0);
    result.module = canvas.processor(result.id);
    if (joined)
        findParameterByID(result.module, "dualIO")->setValueNotifyingHost(0.0f);
    canvas.editor.updateComponents();
    result.card = canvas.card(result.id);
    return result;
}

void setJoined(const JoinedCard& card, bool joined) {
    findParameterByID(card.module, "dualIO")->setValueNotifyingHost(joined ? 0.0f : 1.0f);
    card.card->getCardBody()->flushPendingConditionUpdate();
}

void setPoly(const JoinedCard& card, bool poly) {
    findParameterByID(card.module, "poly")->setValueNotifyingHost(poly ? 1.0f : 0.0f);
    card.card->getCardBody()->flushPendingConditionUpdate();
}

juce::Component* joinedWidget(const JoinedCard& card, const char* paramId) {
    return card.card->getCardBody()->findWidget(paramId);
}

void expectDisabled(const JoinedCard& card, const char* paramId, const char* hint) {
    SCOPED_TRACE(paramId);
    auto* w = joinedWidget(card, paramId);
    ASSERT_NE(w, nullptr);
    EXPECT_FALSE(w->isEnabled());
    EXPECT_TRUE(AppLookAndFeel::paintsDimmed(*w));
    auto* tip = dynamic_cast<juce::SettableTooltipClient*>(w);
    ASSERT_NE(tip, nullptr);
    EXPECT_EQ(tip->getTooltip(), juce::String(hint));
    EXPECT_FALSE(w->getTitle().isEmpty()) << "keeps its accessibility name";
}

void expectEnabled(const JoinedCard& card, const char* paramId, const char* hint) {
    SCOPED_TRACE(paramId);
    auto* w = joinedWidget(card, paramId);
    ASSERT_NE(w, nullptr);
    EXPECT_TRUE(w->isEnabled());
    auto* tip = dynamic_cast<juce::SettableTooltipClient*>(w);
    ASSERT_NE(tip, nullptr);
    EXPECT_NE(tip->getTooltip(), juce::String(hint));
    EXPECT_FALSE(w->getTitle().isEmpty());
}

} // namespace

// Regression test for FRO1230: Width (and Pan) were greyed on a joined Oscillator although its one jack now carries
// both legs, so a single cable hears the spread.
TEST(JoinedJackDisable, AMonoOscillatorOrWavetableKeepsPanAndWidthLiveOnItsJoinedJack) {
    for (const char* type : {"Oscillator", "Wavetable"}) {
        SCOPED_TRACE(type);
        CardCanvas canvas;
        const auto card = buildJoined(canvas, type, false);
        expectEnabled(card, "pan", kPanHint);
        expectEnabled(card, "width", kWidthHint);
        setJoined(card, true);
        expectEnabled(card, "pan", kPanHint);
        expectEnabled(card, "width", kWidthHint);
        // A joined poly jack still carries the left legs only: both knobs grey out, and come back with mono.
        setPoly(card, true);
        expectDisabled(card, "pan", kPanHint);
        expectDisabled(card, "width", kWidthHint);
        setPoly(card, false);
        expectEnabled(card, "pan", kPanHint);
        expectEnabled(card, "width", kWidthHint);
    }
}

// A poly Oscillator or Wavetable with split jacks (what an instrument track builds) keeps Width and Pan live.
TEST(JoinedJackDisable, ASplitPolyOscillatorOrWavetableKeepsPanAndWidthLive) {
    for (const char* type : {"Oscillator", "Wavetable"}) {
        SCOPED_TRACE(type);
        CardCanvas canvas;
        const auto card = buildJoined(canvas, type, false);
        setPoly(card, true);
        expectEnabled(card, "pan", kPanHint);
        expectEnabled(card, "width", kWidthHint);
    }
}

TEST(JoinedJackDisable, FilterPanFollowsTheJackSplit) {
    CardCanvas canvas;
    const auto card = buildJoined(canvas, "Filter", false);
    setJoined(card, true);
    expectDisabled(card, "pan", kPanHint);
    setJoined(card, false);
    expectEnabled(card, "pan", kPanHint);
}

TEST(JoinedJackDisable, ASavedJoinedPolyOscillatorLoadsWithPanAndWidthDisabledAndAMonoOneLive) {
    {
        CardCanvas canvas;
        const auto osc = buildJoined(canvas, "Oscillator", true);
        expectEnabled(osc, "pan", kPanHint);
        expectEnabled(osc, "width", kWidthHint);
    }
    CardCanvas canvas;
    auto module = synth::AIStateMapper::createModule("Oscillator");
    findParameterByID(module.get(), "poly")->setValueNotifyingHost(1.0f);
    JoinedCard osc;
    osc.id = canvas.add(std::move(module), 0, 0);
    osc.module = canvas.processor(osc.id);
    findParameterByID(osc.module, "dualIO")->setValueNotifyingHost(0.0f);
    canvas.editor.updateComponents();
    osc.card = canvas.card(osc.id);
    expectDisabled(osc, "pan", kPanHint);
    expectDisabled(osc, "width", kWidthHint);
}

// Regression test for FRO1130: a greyed Pan dropped out of the accessibility tree, because JUCE lists a container's
// children through a traverser that skips disabled components.
TEST(JoinedJackDisable, AGreyedPanStaysInTheAccessibilityTreeAsDisabled) {
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    CardCanvas canvas;
    const auto osc = buildJoined(canvas, "Filter", true);
    canvas.editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    canvas.editor.setVisible(true);
    auto* pan = joinedWidget(osc, "pan");
    ASSERT_NE(pan, nullptr);
    ASSERT_FALSE(pan->isEnabled());
    auto* handler = pan->getAccessibilityHandler();
    auto* cardHandler = osc.card->getAccessibilityHandler();
    if (handler == nullptr || cardHandler == nullptr) {
        canvas.editor.removeFromDesktop();
        GTEST_SKIP() << "this machine gave no accessibility handlers to a temporary window";
    }
    EXPECT_FALSE(handler->isIgnored());
    EXPECT_EQ(handler->getTitle(), juce::String("Pan"));
    EXPECT_FALSE(handler->getComponent().isEnabled()) << "the platform reports a disabled control from this";
    EXPECT_EQ(handler->getDescription(), juce::String(kPanHint));
    const auto kids = cardHandler->getChildren();
    EXPECT_NE(std::find(kids.begin(), kids.end(), handler), kids.end()) << "Pan is a child of its card in the tree";
    setJoined(osc, false);
    const auto after = cardHandler->getChildren();
    EXPECT_NE(std::find(after.begin(), after.end(), handler), after.end());
    canvas.editor.removeFromDesktop();
}

// The guard for the ax-tree-drop kind: every default card layout, joined so each disable rule applies, keeps
// every disabled control in its card's accessibility tree, named, reporting disabled. The types come from the module
// factory filtered by the default-layout registry, so a new module or rule is swept without an edit here; the
// controls are the rules' own disabled widgets plus any other visible disabled control found on the card.
TEST(JoinedJackDisable, EveryDisabledControlOnEveryDefaultCardStaysInTheAccessibilityTree) {
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    int cardsChecked = 0, disabledChecked = 0;
    for (const auto& type : synth::AIStateMapper::moduleFactoryTypeNames()) {
        if (synth::DefaultCardLayouts::builtIn().find(type) == nullptr)
            continue;
        if (const auto probe = synth::AIStateMapper::createModule(type);
            probe == nullptr || findParameterByID(probe.get(), "dualIO") == nullptr)
            continue; // no Dual I/O jack, so no joined-jack rule to apply
        SCOPED_TRACE(type);
        CardCanvas canvas;
        const auto card = buildJoined(canvas, type, true);
        if (card.card == nullptr || card.card->getCardBody() == nullptr)
            continue;
        canvas.editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        canvas.editor.setVisible(true);
        auto* cardHandler = card.card->getAccessibilityHandler();
        if (cardHandler == nullptr) {
            canvas.editor.removeFromDesktop();
            GTEST_SKIP() << "this machine gave no accessibility handlers to a temporary window";
        }
        std::vector<juce::Component*> disabled;
        for (const auto& rule : card.card->getCardBody()->getPlan().dimRules)
            if (rule.disabledHint.isNotEmpty() && rule.dims(*card.module))
                if (auto* w = card.card->getCardBody()->getPlan().items[(size_t)rule.item].widget;
                    w != nullptr && w->isShowing()) // one on a hidden tab or folded row is out of the tree for now
                    disabled.push_back(w);
        std::function<void(juce::Component&)> sweep = [&](juce::Component& parent) {
            for (auto* child : parent.getChildren()) {
                if (child->isShowing() && !child->isEnabled() && child->getAccessibilityHandler() != nullptr &&
                    !child->getAccessibilityHandler()->isIgnored() &&
                    std::find(disabled.begin(), disabled.end(), child) == disabled.end())
                    disabled.push_back(child);
                sweep(*child);
            }
        };
        sweep(*card.card);
        const auto kids = cardHandler->getChildren();
        for (auto* w : disabled) {
            SCOPED_TRACE(w->getComponentID());
            ASSERT_FALSE(w->isEnabled());
            auto* handler = w->getAccessibilityHandler();
            ASSERT_NE(handler, nullptr);
            EXPECT_FALSE(handler->isIgnored());
            EXPECT_FALSE(handler->getTitle().isEmpty()) << "a disabled control keeps its accessibility name";
            EXPECT_FALSE(handler->getComponent().isEnabled());
            EXPECT_NE(std::find(kids.begin(), kids.end(), handler), kids.end())
                << "a disabled control is a child of its card in the tree";
            ++disabledChecked;
        }
        ++cardsChecked;
        canvas.editor.removeFromDesktop();
    }
    EXPECT_GT(cardsChecked, 0) << "the registry gave no default card";
    EXPECT_GT(disabledChecked, 0) << "no default card had a disabled control, so nothing was guarded";
}

TEST(JoinedJackDisable, AnEffectModuleKeepsItsPanWhenJoined) {
    CardCanvas canvas;
    const auto delay = buildJoined(canvas, "Delay", true);
    auto* pan = joinedWidget(delay, "pan");
    ASSERT_NE(pan, nullptr);
    EXPECT_TRUE(pan->isEnabled());
    EXPECT_FALSE(AppLookAndFeel::paintsDimmed(*pan));
}
