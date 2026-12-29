// EnvelopeSyncOnTitleTests.cpp
//
// The envelope cards' Sync button switches four faders, so it stands on the Time lane's title, at the lane's right end:
// 8 px between its drawn pill and the rule under it, 16 px between it and the Poly pill, the same place with Sync on or
// off and in both Controls looks. The LFO and the Delay, whose Sync switches one control, keep it in that control's
// caption. The guard for the title strip (Source/UI/Graph/CardBody/CardBodyLaneTitle.cpp).
#include "../../GraphEditor/GraphEditorTestHelpers.h"
#include "../CardBodyTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "UI/Graph/CardBody/CardBodyLaneTitle.h"
#include "UI/Graph/CardBody/CardBodyLanes.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardBody/DefaultLayouts/AdsrTimeTempo.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Layout/ActionTexts.h"
#include <algorithm>

using namespace cardbody_test;
using synth::AdsrTimeTempo;

namespace {

constexpr const char* kEnvelopes[] = {"ADSR", "Amp Env", "Filter Env"};
constexpr int kPillInset = 1; // the pill is drawn 1 px inside its component

struct Rig {
    CardCanvas canvas;
    NodeID id;

    explicit Rig(const juce::String& type, std::optional<AdsrTimeTempo> mode = std::nullopt) {
        std::optional<synth::CardLayout> layout;
        if (mode.has_value())
            layout = synth::withAdsrTimeTempo(synth::DefaultCardLayouts::builtIn().find(type)->layout, *mode);
        id = canvas.add(synth::AIStateMapper::createModule(type), 100, 100, std::move(layout));
        canvas.editor.updateComponents();
    }
    ModuleComponent& card() { return *canvas.card(id); }
    const synth::CardBodyPlan& plan() { return card().getCardBody()->getPlan(); }
    juce::Component& widget(const char* paramId) { return *card().getCardBody()->findWidget(paramId); }
    void sync(bool on) {
        findParameterByID(canvas.processor(id), "tempoSync")->setValueNotifyingHost(on ? 1.0f : 0.0f);
        card().getCardBody()->flushPendingConditionUpdate();
    }
    const synth::CardBodyPlan::Section& syncLane() {
        for (int s = 0; s < (int)plan().sections.size(); ++s)
            if (plan().sections[(size_t)s].visible && synth::cardbody::laneTitleSyncOf(plan(), s) >= 0)
                return plan().sections[(size_t)s];
        ADD_FAILURE() << "no lane holds Sync on its title";
        return plan().sections.front();
    }
};

} // namespace

TEST(EnvelopeSyncOnTitle, ThePillStandsEightPixelsOverTheRuleAndSixteenUnderPolyAtTheLanesRightEnd) {
    for (const char* type : kEnvelopes)
        for (const auto mode : {AdsrTimeTempo::Shared, AdsrTimeTempo::Separate})
            for (const bool on : {false, true}) {
                SCOPED_TRACE(juce::String(type).toStdString() + (on ? " synced" : " free"));
                Rig rig(type, mode);
                rig.sync(on);
                const auto& lane = rig.syncLane();
                const auto pill = rig.widget("tempoSync").getBounds().reduced(kPillInset);
                const auto poly = rig.widget("poly").getBounds().reduced(kPillInset);
                ASSERT_NE(lane.titleRule, nullptr);
                ASSERT_NE(lane.header, nullptr);
                EXPECT_EQ(lane.titleRule->getY() - pill.getBottom(), 8);
                EXPECT_EQ(pill.getY() - poly.getBottom(), 16);
                EXPECT_EQ(rig.widget("tempoSync").getRight(), lane.titleRule->getRight());
                EXPECT_EQ(lane.header->getBounds().getCentreY(), rig.widget("tempoSync").getBounds().getCentreY());
                for (const auto& other : rig.plan().sections)
                    if (other.lane && other.visible && other.titleRule != nullptr && other.header != nullptr) {
                        EXPECT_EQ(other.titleRule->getY(), lane.titleRule->getY()) << "one line for every lane";
                        EXPECT_EQ(other.header->getY(), lane.header->getY());
                    }
            }
}

TEST(EnvelopeSyncOnTitle, FlippingSyncMovesNothing) {
    for (const char* type : kEnvelopes)
        for (const auto mode : {AdsrTimeTempo::Shared, AdsrTimeTempo::Separate}) {
            SCOPED_TRACE(type);
            Rig rig(type, mode);
            const auto button = rig.widget("tempoSync").getBounds();
            const auto sustain = rig.widget("sustain").getBounds();
            const auto card = rig.card().getBounds();
            rig.sync(true);
            EXPECT_EQ(rig.widget("tempoSync").getBounds(), button);
            EXPECT_EQ(rig.widget("sustain").getBounds(), sustain);
            EXPECT_EQ(rig.card().getBounds(), card);
        }
}

TEST(EnvelopeSyncOnTitle, TheFiveFadersStandEvenlyNowThatNoCaptionHoldsTheButton) {
    Rig rig("ADSR");
    const char* const stages[] = {"attack", "hold", "decay", "sustain", "release"};
    const int step = rig.widget("hold").getBounds().getCentreX() - rig.widget("attack").getBounds().getCentreX();
    for (int i = 1; i < 5; ++i)
        EXPECT_EQ(rig.widget(stages[i]).getBounds().getCentreX() - rig.widget(stages[i - 1]).getBounds().getCentreX(),
                  step)
            << stages[i];
}

TEST(EnvelopeSyncOnTitle, TabReachesSyncJustBeforeAttack) {
    for (const auto mode : {AdsrTimeTempo::Shared, AdsrTimeTempo::Separate}) {
        Rig rig("ADSR", mode);
        const auto stops = rig.card().getKeyboardControls();
        const auto sync = std::find(stops.begin(), stops.end(), &rig.widget("tempoSync"));
        ASSERT_NE(sync, stops.end());
        ASSERT_NE(sync + 1, stops.end());
        EXPECT_EQ(*(sync + 1), &rig.widget("attack"));
    }
}

TEST(EnvelopeSyncOnTitle, ASyncThatSwitchesOneControlStaysInThatControlsCaption) {
    for (const char* type : {"LFO", "Delay"}) {
        Rig rig(type);
        for (int s = 0; s < (int)rig.plan().sections.size(); ++s)
            EXPECT_EQ(synth::cardbody::laneTitleSyncOf(rig.plan(), s), -1) << type;
    }
}

// The icon stands in the free end of the last jack row, so an output label must never reach it.
TEST(EnvelopeSyncOnTitle, TheGraphIconIsClearOfTheOutputLabelsAndTheHeader) {
    for (const char* type : kEnvelopes)
        for (const bool poly : {false, true}) {
            SCOPED_TRACE(juce::String(type).toStdString() + (poly ? " poly" : " mono"));
            Rig rig(type);
            if (auto* parameter = findParameterByID(rig.canvas.processor(rig.id), "poly"))
                parameter->setValueNotifyingHost(poly ? 1.0f : 0.0f);
            rig.canvas.editor.updateComponents();
            synth::ui::CardIconToggle* icon = nullptr;
            for (auto* child : rig.card().getChildren())
                if (auto* toggle = dynamic_cast<synth::ui::CardIconToggle*>(child);
                    toggle != nullptr && toggle->getTitle() == synth::ui::actiontext::kShowEnvelope)
                    icon = toggle;
            ASSERT_NE(icon, nullptr);
            const auto chip = icon->getBounds().reduced(synth::ui::kCardChipRoom);
            EXPECT_GE(chip.getY(), ModuleComponent::kHeaderHeight);
            auto* module = dynamic_cast<ModuleBase*>(rig.canvas.processor(rig.id));
            ASSERT_NE(module, nullptr);
            for (int i = 0; i < module->getVisibleOutputPortCount(); ++i) {
                const auto jack = rig.card().getPortCenter(i, false);
                EXPECT_TRUE(jack.y + 10 <= chip.getY() || jack.y - 10 >= chip.getBottom())
                    << "output " << i << " at " << jack.toString() << " meets the icon " << chip.toString();
            }
        }
}
