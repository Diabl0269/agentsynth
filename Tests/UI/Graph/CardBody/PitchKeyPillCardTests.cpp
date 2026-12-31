// PitchKeyPillCardTests.cpp -- the Song key switch on the Oscillator, Wavetable, Sampler, Pluck and Mallet cards as the
// user meets it: it stands on the Pitch lane's title at the right end and covers nothing, whatever layout the
// card has; it reads Song key, Own key or No key; turning it on brings the arrow and the landing marks; Tab goes
// switch, arrow, knob; a pick is one undo step; and the ring round the pitch knob shows where the movement lands.
#include "../../../TestAudioHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "CardBodyTestHelpers.h"
#include "Modules/PitchKey/PitchKeySwitch.h"
#include "Music/SongKey.h"
#include "UI/Graph/CardBody/DefaultLayouts/DefaultCardLayoutsFamilies.h"
#include "UI/Graph/CardWidgets/PitchKeyPill.h"
#include "UI/Graph/CardWidgets/PitchLandingMarks.h"
#include "UI/Graph/ModuleComponent/CardKeyPickers.h"
#include "UI/Layout/KeyPicker/FollowKeyPicker.h"
#include "UI/Layout/KeyPicker/KeyPicker.h"
#include "UI/Layout/ReducedMotion.h"
#include <algorithm>

using namespace cardbody_test;
using synth::makeScale;
using synth::scalePresetIndex;
using synth::ui::PitchKeyPill;

namespace ids = synth::pitch_key_ids;

namespace {

constexpr const char* kTypes[] = {"Oscillator", "Wavetable", "Sampler", "Pluck", "Mallet"};

const char* pitchOf(const juce::String& type) {
    return type == "Sampler" ? "pitch" : type == "Pluck" || type == "Mallet" ? "tune" : "coarse";
}

struct KeyCard {
    CardCanvas canvas;
    NodeID id;

    explicit KeyCard(const juce::String& type = "Sampler", std::optional<synth::CardLayout> layout = std::nullopt) {
        id = canvas.add(synth::AIStateMapper::createModule(type), 40, 40, std::move(layout));
        canvas.editor.updateComponents();
        canvas.undo.getUndoManager().clearUndoHistory();
    }
    ModuleComponent& card() { return *canvas.card(id); }
    synth::CardBody& body() { return *card().getCardBody(); }
    PitchKeyPill* pill() { return dynamic_cast<PitchKeyPill*>(body().findWidget(ids::kSwitch)); }
    synth::PitchKeySwitch& pitchKey() { return *dynamic_cast<ModuleBase*>(canvas.processor(id))->getPitchKey(); }
    void songKey(std::optional<synth::MusicalScale> key) {
        canvas.engine.getTransport().setSongKey(key);
        tick();
    }
    void tick() { card().timerCallback(); }
    void turn(bool on) {
        findParameterByID(canvas.processor(id), ids::kSwitch)->setValueNotifyingHost(on ? 1.0f : 0.0f);
        tick();
    }
    juce::Rectangle<int> onCard(juce::Component& c) { return card().getLocalArea(&c, c.getLocalBounds()); }
};

synth::MusicalScale dDorian() { return makeScale(2, scalePresetIndex("Dorian")); }

struct MotionOn {
    MotionOn() { synth::ui::setReducedMotionForTest(false); }
    ~MotionOn() { synth::ui::setReducedMotionForTest(std::nullopt); }
};

} // namespace

TEST(PitchKeyPillCard, StandsAtTheRightEndOfThePitchTitleAndCoversNothing) {
    for (const char* type : kTypes) {
        SCOPED_TRACE(type);
        KeyCard c(type);
        auto* pill = c.pill();
        ASSERT_NE(pill, nullptr);
        ASSERT_TRUE(pill->isVisible());
        EXPECT_EQ(pill->getWidth(), PitchKeyPill::kWidth);
        const synth::CardBodyPlan::Section* lane = nullptr;
        for (const auto& section : c.body().getPlan().sections)
            if (section.titlePitchKey >= 0)
                lane = &section;
        ASSERT_NE(lane, nullptr);
        ASSERT_NE(lane->header, nullptr);
        ASSERT_NE(lane->titleRule, nullptr);
        auto* title = dynamic_cast<juce::Label*>(lane->header);
        ASSERT_NE(title, nullptr);
        EXPECT_EQ(title->getText(), "Pitch");
        EXPECT_EQ(title->getJustificationType(), juce::Justification(juce::Justification::centredLeft));
        const auto pillArea = c.onCard(*pill);
        EXPECT_EQ(pillArea.getRight(), c.onCard(*lane->titleRule).getRight());
        EXPECT_LT(pillArea.getBottom(), c.onCard(*lane->titleRule).getY());
        EXPECT_LE(c.onCard(*lane->header).getRight() + 8, pillArea.getX());
        EXPECT_GE(lane->header->getWidth(), juce::GlyphArrangement::getStringWidthInt(title->getFont(), "Pitch"));
        EXPECT_EQ(c.onCard(*lane->header).getCentreY(), pillArea.getCentreY());
        for (const auto& other : c.body().getPlan().sections)
            if (&other != lane && other.lane && other.visible && other.header != nullptr) {
                EXPECT_EQ(other.header->getY(), lane->header->getY()) << "one line for every lane title";
            }
        for (const auto& item : c.body().getPlan().items)
            if (item.widget != nullptr && item.widget != pill && item.widget->isVisible()) {
                EXPECT_FALSE(c.onCard(*item.widget).intersects(pillArea)) << item.captionText();
            }
    }
}

TEST(PitchKeyPillCard, TurningItOnMovesNothing) {
    for (const char* type : kTypes) {
        SCOPED_TRACE(type);
        KeyCard c(type);
        c.songKey(dDorian());
        const auto card = c.card().getBounds();
        const auto knob = c.body().findWidget(pitchOf(type))->getBounds();
        const auto pill = c.pill()->getBounds();
        c.turn(true);
        EXPECT_EQ(c.card().getBounds(), card);
        EXPECT_EQ(c.body().findWidget(pitchOf(type))->getBounds(), knob);
        EXPECT_EQ(c.pill()->getBounds(), pill);
    }
}

TEST(PitchKeyPillCard, ACustomLayoutSavedBeforeTheSwitchHasItWhereverItsPitchIs) {
    synth::CardLayout layout;
    layout.sections = {synth::cardlayout::lane("a", "Loud", {synth::cardlayout::param("level")}),
                       synth::cardlayout::lane(
                           "b", "Tune", {synth::cardlayout::param("pitch"), synth::cardlayout::param("pitchSpread")})};
    KeyCard c("Sampler", layout);
    ASSERT_NE(c.pill(), nullptr);
    EXPECT_FALSE(c.pitchKey().isOn());
    for (const auto& section : c.body().getPlan().sections)
        EXPECT_EQ(section.titlePitchKey >= 0, section.id == "b");
    for (const int index : c.body().getPlan().more)
        EXPECT_FALSE(c.body().getPlan().items[(size_t)index].pitchKey) << "never twice";
}

TEST(PitchKeyPillCard, WithNoTitleToStandOnItIsInTheMoreRow) {
    synth::CardLayout layout;
    layout.sections = {synth::cardlayout::section("main", std::nullopt, {synth::cardlayout::param("pitch")})};
    KeyCard c("Sampler", layout);
    const auto& plan = c.body().getPlan();
    EXPECT_TRUE(
        std::any_of(plan.more.begin(), plan.more.end(), [&](int index) { return plan.items[(size_t)index].pitchKey; }));
}

TEST(PitchKeyPillCard, TheKeyBehindItGetsNoControlsOfItsOwn) {
    for (const char* type : kTypes) {
        KeyCard c(type);
        for (const char* hidden : {ids::kFollow, ids::kRoot, ids::kScale, ids::kCustomMask})
            EXPECT_EQ(c.body().findWidget(hidden), nullptr) << type << " " << hidden;
    }
}

TEST(PitchKeyPillCard, ItsWordTipAndNameSayWhichKey) {
    KeyCard c;
    auto& pill = *c.pill();
    c.tick();
    EXPECT_EQ(pill.getWord(), "Song key") << "off";
    c.turn(true);
    EXPECT_EQ(pill.getWord(), "No key");
    EXPECT_TRUE(pill.getSwitch().getTooltip().startsWith("The song has no key."));
    EXPECT_TRUE(pill.getArrow().isVisible()) << "the way to a key";
    c.songKey(dDorian());
    EXPECT_EQ(pill.getWord(), "Song key");
    EXPECT_TRUE(pill.getSwitch().getTooltip().startsWith("D Dorian, the song key."));
    EXPECT_EQ(pill.getSwitch().getDescription(), "Follows the song key, D Dorian");
    c.pitchKey().setOwnKey(makeScale(9, scalePresetIndex("Phrygian")));
    c.tick();
    EXPECT_EQ(pill.getWord(), "Own key");
    EXPECT_TRUE(pill.getSwitch().getTooltip().startsWith("A Phrygian, its own key."));
    EXPECT_TRUE(pill.getArrow().getTooltip().contains("A Phrygian"));
    c.songKey(std::nullopt);
    EXPECT_EQ(pill.getWord(), "Own key") << "its own key needs no song key";
}

TEST(PitchKeyPillCard, TheMarksShowOnlyWhileThereIsAKeyToLandOn) {
    for (const char* type : kTypes) {
        SCOPED_TRACE(type);
        KeyCard c(type);
        c.songKey(std::nullopt);
        auto* marks = c.pill()->getMarks();
        ASSERT_NE(marks, nullptr);
        EXPECT_FALSE(marks->isVisible());
        c.turn(true);
        EXPECT_FALSE(marks->isVisible()) << "no key";
        c.songKey(dDorian());
        marks->finishFadeForTest();
        EXPECT_TRUE(marks->isVisible());
        EXPECT_EQ(marks->getStrength(), 1.0f);
        EXPECT_EQ(marks->getBounds(), c.body().findWidget(pitchOf(type))->getBounds());
        bool self = true, children = true;
        marks->getInterceptsMouseClicks(self, children);
        EXPECT_FALSE(self) << "the knob takes the press";
        c.turn(false);
        marks->finishFadeForTest();
        EXPECT_FALSE(marks->isVisible());
    }
}

TEST(PitchKeyPillCard, AClickShowsAtOnceAndTheArrowFadesIn) {
    MotionOn motion;
    KeyCard c;
    c.songKey(dDorian());
    auto& pill = *c.pill();
    EXPECT_EQ(pill.getReveal(), 0.0f);
    pill.getSwitch().setToggleState(true, juce::sendNotificationSync);
    EXPECT_TRUE(c.pitchKey().isOn());
    pill.finishMotionForTest();
    EXPECT_EQ(pill.getReveal(), 1.0f);
    EXPECT_EQ(pill.getFill(), 1.0f);
    EXPECT_EQ(pill.getPillBounds().getWidth(), PitchKeyPill::kWidth);
    EXPECT_EQ(pill.getPillBounds().getRight(), pill.getWidth()) << "the arrow side stays put";
}

TEST(PitchKeyPillCard, TabGoesSwitchArrowKnob) {
    for (const char* type : kTypes) {
        SCOPED_TRACE(type);
        KeyCard c(type);
        c.songKey(dDorian());
        const auto at = [&](juce::Component& stop) {
            const auto stops = c.card().getKeyboardControls();
            return (int)(std::find(stops.begin(), stops.end(), &stop) - stops.begin());
        };
        auto& knob = *c.body().findWidget(pitchOf(type));
        const bool octaveFirst = juce::String(pitchOf(type)) == "coarse"; // Octave stands before Coarse
        const int first = at(knob) - (octaveFirst ? 1 : 0);
        EXPECT_EQ(at(c.pill()->getSwitch()) + 1, first) << "off, the arrow is no stop";
        c.turn(true);
        c.pill()->finishMotionForTest();
        EXPECT_EQ(at(c.pill()->getSwitch()) + 1, at(c.pill()->getArrow()));
        EXPECT_EQ(at(c.pill()->getArrow()) + 1, first + 1);
    }
}

TEST(PitchKeyPillCard, PickingAnOwnKeyIsOneUndoStep) {
    KeyCard c;
    c.songKey(dDorian());
    c.turn(true);
    c.canvas.undo.getUndoManager().clearUndoHistory();
    std::unique_ptr<juce::Component> held;
    c.pill()->getPicker().launcher = [&](std::unique_ptr<juce::Component> picker, juce::Rectangle<int>) {
        held = std::move(picker);
    };
    c.pill()->getArrow().onClick();
    auto* picker = dynamic_cast<synth::ui::KeyPicker*>(held.get());
    ASSERT_NE(picker, nullptr);
    picker->setQuery("a phr");
    picker->pickHighlighted();
    ASSERT_TRUE(c.pitchKey().getOwnKey().has_value());
    EXPECT_FALSE(c.pitchKey().followsSongKey());
    EXPECT_EQ(c.pill()->getWord(), "Own key");
    ASSERT_TRUE(c.canvas.undo.undo());
    synth::PitchKeySwitch* after = nullptr;
    for (auto* node : c.canvas.engine.getGraph().getNodes())
        if (auto* m = dynamic_cast<ModuleBase*>(node->getProcessor()); m != nullptr && m->getPitchKey() != nullptr)
            after = m->getPitchKey();
    ASSERT_NE(after, nullptr);
    EXPECT_TRUE(after->followsSongKey());
    EXPECT_FALSE(after->getOwnKey().has_value());
    EXPECT_TRUE(after->isOn()) << "only the pick is undone";
}

TEST(PitchKeyPillCard, TheRingShowsWhereTheMovementLands) {
    KeyCard c; // the Sampler's Pitch jack moves 48 semitones per unit; nothing held yet, so from middle C
    c.songKey(dDorian());
    const float moved = 3.4f / 48.0f; // C + 3.4: D#4 is out of D Dorian, E is nearer than D
    EXPECT_FLOAT_EQ(synth::ui::landedModSignal(c.card(), "pitch", moved), moved) << "off";
    c.turn(true);
    EXPECT_NEAR(synth::ui::landedModSignal(c.card(), "pitch", moved) * 48.0f, 4.0f, 1.0e-4f);
    EXPECT_FLOAT_EQ(synth::ui::landedModSignal(c.card(), "fine", moved), moved) << "a cable into Fine is not landed";
    EXPECT_EQ(synth::ui::landedModSignal(c.card(), "pitch", 0.0f), 0.0f);
    c.songKey(std::nullopt);
    EXPECT_FLOAT_EQ(synth::ui::landedModSignal(c.card(), "pitch", moved), moved) << "no key";
    for (const char* type : {"Oscillator", "Wavetable"}) {
        KeyCard osc(type);
        osc.songKey(dDorian());
        osc.turn(true);
        EXPECT_NEAR(synth::ui::landedModSignal(osc.card(), "coarse", 3.4f / 12.0f) * 24.0f, 4.0f, 1.0e-4f)
            << type << ": the ring ends 4 of the knob's 24 semitones on";
        osc.turn(false);
        EXPECT_NEAR(synth::ui::landedModSignal(osc.card(), "coarse", 3.4f / 12.0f) * 24.0f, 3.4f, 1.0e-4f)
            << type << ": off, the same scale";
        EXPECT_FLOAT_EQ(synth::ui::modRingTravel(osc.card(), "coarse"), 0.5f);
        EXPECT_FLOAT_EQ(synth::ui::modRingTravel(osc.card(), "fine"), 1.0f);
    }
}

TEST(PitchKeyPillCard, AFixedRateHasNoKeyAndSaysWhy) {
    KeyCard c("Oscillator");
    c.songKey(dDorian());
    c.turn(true);
    auto& pill = *c.pill();
    ASSERT_TRUE(pill.landingKey().active);
    findParameterByID(c.canvas.processor(c.id), "rateMode")->setValueNotifyingHost(1.0f);
    c.tick();
    pill.finishMotionForTest();
    pill.getMarks()->finishFadeForTest();
    EXPECT_FALSE(pill.landingKey().active);
    EXPECT_FALSE(pill.getMarks()->isVisible());
    EXPECT_EQ(pill.getWord(), "No key");
    EXPECT_EQ(pill.getFill(), 0.0f);
    EXPECT_TRUE(pill.getSwitch().getTooltip().contains("Fixed rate"));
    findParameterByID(c.canvas.processor(c.id), "rateMode")->setValueNotifyingHost(0.0f);
    c.tick();
    EXPECT_EQ(pill.getWord(), "Song key");
}
