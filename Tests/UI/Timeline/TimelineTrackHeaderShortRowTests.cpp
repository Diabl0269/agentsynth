// TimelineTrackHeaderShortRowTests.cpp -- the one-row layout of a short track header (
// docs/timeline/tracks.md#short-rows-use-one-row): what it hides leaves the Tab order and stays reachable from the menu
// and its keys, the Unbound warning stands beside the name, and the change fades both ways without a pop.
#include "TrackHeaderFitHost.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TrackFreezeButton.h"
#include "UI/Timeline/TrackTakesButton.h"
#include <gtest/gtest.h>

using synth::TimelineDoc;
using synth::TrackKind;
using synth::ui::FadeVisibility;
using synth::ui::TimelineTrackHeaderComponent;

namespace {

constexpr int kShort = 28;
constexpr int kTall = 56;

struct Host : trackheaderfit::EverythingHost {
    int polyRequests = 0, shown = 0;
    void setTrackPoly(synth::TrackId, bool) override { ++polyRequests; }
    void showTrackModule(synth::TrackId) override { ++shown; }
};

struct Fixture {
    TimelineDoc doc;
    synth::TrackId id;
    Host host;
    std::unique_ptr<TimelineTrackHeaderComponent> header;

    explicit Fixture(bool bound = true, TrackKind kind = TrackKind::Audio) {
        id = doc.addTrack(kind, "Vocal");
        if (bound)
            doc.setTrackBinding(id, "node-1");
        header = std::make_unique<TimelineTrackHeaderComponent>(doc, id, &host);
        header->setSize(240, kTall);
    }

    std::vector<juce::Component*> hideable() {
        return {&header->getBindingChip(),       &header->getChannelChip(),  &header->getVoiceToggle(),
                &header->getDrumMachineButton(), &header->getFreezeButton(), &header->getShowModuleButton()};
    }
};

juce::StringArray menuTexts(const juce::PopupMenu& menu) {
    juce::StringArray texts;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        texts.add(it.getItem().text);
    return texts;
}

std::vector<juce::Component*> tabStops(juce::Component& header) {
    return juce::KeyboardFocusTraverser().getAllComponents(&header);
}

bool contains(const std::vector<juce::Component*>& stops, juce::Component* c) {
    return std::find(stops.begin(), stops.end(), c) != stops.end();
}

} // namespace

TEST(TimelineTrackHeaderShortRow, HidesTheBottomRowControlsAndTakesThemOutOfTheTabOrder) {
    Fixture f;
    for (auto* control : f.hideable())
        EXPECT_TRUE(control->isVisible()) << control->getComponentID();
    EXPECT_TRUE(contains(tabStops(*f.header), &f.header->getShowModuleButton()));
    EXPECT_FALSE(f.header->isCompact());

    f.header->setSize(240, TimelineTrackHeaderComponent::kTwoRowMinHeight - 1);
    EXPECT_TRUE(f.header->isCompact());
    f.header->refreshFromDoc(); // a doc change must not bring them back
    const auto stops = tabStops(*f.header);
    for (auto* control : f.hideable()) {
        EXPECT_FALSE(control->isVisible()) << control->getComponentID();
        EXPECT_FALSE(contains(stops, control)) << control->getComponentID();
    }
    EXPECT_TRUE(f.header->getNameLabel().isVisible());
    EXPECT_TRUE(f.header->getMuteButton().isVisible());
    EXPECT_TRUE(f.header->getMonitorButton().isVisible());

    f.header->setSize(240, TimelineTrackHeaderComponent::kTwoRowMinHeight);
    for (auto* control : f.hideable()) {
        EXPECT_TRUE(control->isVisible()) << control->getComponentID();
        EXPECT_FLOAT_EQ(control->getAlpha(), 1.0f) << control->getComponentID();
    }
    EXPECT_TRUE(contains(tabStops(*f.header), &f.header->getShowModuleButton()));
}

TEST(TimelineTrackHeaderShortRow, EveryHiddenControlHasAMenuItemThatDoesTheSame) {
    Fixture f;
    f.header->getTakesButton().setTakes(3, false, "Vocal", {});
    f.header->getTakesButton().setShown(true);
    int takesPresses = 0, frozen = 0, drums = 0;
    f.header->getTakesButton().onClick = [&] { ++takesPresses; };
    f.header->onFreezeRequested = [&](synth::TrackId) { ++frozen; };
    f.header->onDrumMachineRequested = [&](synth::TrackId) { ++drums; };
    f.header->setSize(240, kShort);
    EXPECT_TRUE(f.header->getTakesButton().isVisible()) << "a short row keeps the Takes icon";

    const auto texts = menuTexts(f.header->buildContextMenu());
    for (const char* item :
         {"Track Input", "Show Channel in Mixer", "Poly Voices", "Open Drum Machine", "Show Module", "Show Takes"})
        EXPECT_TRUE(texts.contains(item)) << item;
    EXPECT_TRUE(texts.joinIntoString(",").containsIgnoreCase("Freeze"));

    f.header->applyContextMenuChoice(TimelineTrackHeaderComponent::kPolyVoicesMenuId);
    f.header->applyContextMenuChoice(TimelineTrackHeaderComponent::kShowModuleMenuId);
    f.header->applyContextMenuChoice(TimelineTrackHeaderComponent::kDrumMachineMenuId);
    f.header->applyContextMenuChoice(TimelineTrackHeaderComponent::kTakesMenuId);
    EXPECT_EQ(f.host.polyRequests, 1);
    EXPECT_EQ(f.host.shown, 1);
    EXPECT_EQ(drums, 1);
    EXPECT_EQ(takesPresses, 1);

    // The keys of the hidden controls still act.
    EXPECT_TRUE(f.header->keyPressed(juce::KeyPress('p', juce::ModifierKeys::noModifiers, 0)));
    EXPECT_EQ(f.host.polyRequests, 2);
    const int freezeMods =
        juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    EXPECT_TRUE(f.header->keyPressed(juce::KeyPress('f', freezeMods, 0)));
    EXPECT_EQ(frozen, 1);
}

TEST(TimelineTrackHeaderShortRow, AnUnboundTrackShowsAWarningMarkBesideItsName) {
    Fixture f(false);
    auto& mark = f.header->getUnboundMark();
    EXPECT_FALSE(mark.isVisible()) << "the chip says it on a tall row";
    f.header->setSize(240, kShort);
    ASSERT_TRUE(mark.isVisible());
    EXPECT_EQ(mark.getTitle(), "Unbound");
    EXPECT_TRUE(mark.getTooltip().isNotEmpty());
    EXPECT_TRUE(mark.onClick != nullptr);
    EXPECT_TRUE(contains(tabStops(*f.header), &mark));
    EXPECT_GE(mark.getX(), f.header->getNameLabel().getRight());
    EXPECT_LT(mark.getRight(), f.header->getMuteButton().getX());

    Fixture bound;
    bound.header->setSize(240, kShort);
    EXPECT_FALSE(bound.header->getUnboundMark().isVisible());
}

TEST(TimelineTrackHeaderShortRow, TheLayoutChangeFadesAndReversesWithoutAPop) {
    synth::ui::setReducedMotionForTest(false);
    FadeVisibility::setAnimateOffScreenForTest(true);
    {
        Fixture f;
        FadeVisibility::stepAllForTest(1.0f);
        f.header->setSize(240, 44);
        FadeVisibility::stepAllForTest(1.0f);
        const auto before = f.header->getNameLabel().getBounds();
        auto& chip = f.header->getBindingChip();

        f.header->setSize(240, 43);
        EXPECT_TRUE(f.header->isCompact());
        EXPECT_TRUE(chip.isVisible()) << "frame 0 still shows what is leaving";
        EXPECT_NEAR(f.header->getNameLabel().getBottom(), before.getBottom(), 2) << "no jump on the first frame";
        FadeVisibility::stepAllForTest(0.5f);
        const float halfway = chip.getAlpha();
        EXPECT_GT(halfway, 0.0f);
        EXPECT_LT(halfway, 1.0f);
        const auto halfName = f.header->getNameLabel().getBounds();

        f.header->setSize(240, 44); // dragged back mid-fade
        EXPECT_FALSE(f.header->isCompact());
        EXPECT_NEAR(chip.getAlpha(), halfway, 0.05f) << "the reversal starts from where it was";
        EXPECT_NEAR(f.header->getNameLabel().getHeight(), halfName.getHeight(), 2);
        FadeVisibility::stepAllForTest(1.0f);
        EXPECT_FLOAT_EQ(chip.getAlpha(), 1.0f);
        EXPECT_TRUE(chip.isVisible());
        EXPECT_EQ(f.header->getNameLabel().getBounds(), before);
    }
    {
        synth::ui::setReducedMotionForTest(true);
        Fixture f;
        f.header->setSize(240, kShort);
        EXPECT_FALSE(f.header->getBindingChip().isVisible()) << "Reduce Motion lands at once";
    }
    FadeVisibility::setAnimateOffScreenForTest(false);
    synth::ui::setReducedMotionForTest(std::nullopt);
}
