// The controls a drum clip got from the Drum Sequencer: Density and Chance of the picked drum beside "for <drum>",
// Variation and Move in the header, what a narrow header or lane row puts in More, and the marks of a pass.
// docs/timeline/drum-machine.md#density-chance-and-variation.

#include "../../TestWait.h"
#include "DrumMachineGrooveFixture.h"
#include "UI/DrumMachine/DrumClipExtras.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/HeaderMoreButton.h"
#include <algorithm>
#include <set>

using namespace drumtest;

namespace {

constexpr int kKick = 36, kSnare = 38;
const juce::KeyPress kUp(juce::KeyPress::upKey), kReturn(juce::KeyPress::returnKey);

struct ExtrasFixture : GrooveFixture {
    ExtrasFixture() {
        grid.setSize(1600, 420);
        grid.setSelectedPitch(kSnare);
    }
    synth::ui::DrumClipExtras& extras() { return grid.getClipExtras(); }
    synth::Clip::DrumRow row(int pitch) {
        for (const auto& r : c().drumRows)
            if (r.pitch == pitch)
                return r;
        return {};
    }
    std::vector<double> starts(int pitch) {
        std::vector<double> out;
        for (const auto& n : c().notes)
            if (n.pitch == pitch)
                out.push_back(n.startBeat);
        std::sort(out.begin(), out.end());
        return out;
    }
    int undoSteps() {
        int steps = 0;
        while (undo.canUndo() && undo.undo())
            ++steps;
        grid.refreshFromDoc();
        return steps;
    }
};

juce::StringArray menuTexts(const juce::PopupMenu& menu) {
    juce::StringArray out;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        out.add(it.getItem().text);
    return out;
}

bool hasItem(const juce::StringArray& texts, const juce::String& start) {
    return std::any_of(texts.begin(), texts.end(), [&](const juce::String& t) { return t.startsWith(start); });
}

const juce::PopupMenu::Item* findItem(const juce::PopupMenu& menu, const juce::String& start,
                                      juce::PopupMenu::Item& storage) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text.startsWith(start)) {
            storage = it.getItem();
            return &storage;
        }
    return nullptr;
}

} // namespace

TEST(DrumMachineClipExtras, AKeyStepOnEachFieldIsOneUndoStepAndGoesToThePickedDrumOrTheClip) {
    ExtrasFixture f;
    f.addHits(kSnare, {4, 12});
    EXPECT_EQ(f.extras().density.getValue(), 50);
    EXPECT_EQ(f.extras().chance.getValue(), 100);
    EXPECT_EQ(f.extras().variation.getValue(), 0);

    ASSERT_TRUE(f.extras().density.keyPressed(kUp));
    f.extras().density.focusLost(juce::Component::focusChangedByTabKey);
    EXPECT_GT(f.row(kSnare).density, 0.5);
    EXPECT_DOUBLE_EQ(f.row(kKick).density, 0.5) << "another drum keeps its own";
    EXPECT_EQ(f.undoSteps(), 1);
    EXPECT_DOUBLE_EQ(f.row(kSnare).density, 0.5);
    EXPECT_EQ(f.extras().density.getValue(), 50) << "the field shows the undo";

    ASSERT_TRUE(f.extras().chance.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    f.extras().chance.focusLost(juce::Component::focusChangedByTabKey);
    EXPECT_LT(f.row(kSnare).chance, 1.0);
    EXPECT_EQ(f.undoSteps(), 1);

    ASSERT_TRUE(f.extras().variation.keyPressed(kUp));
    f.extras().variation.focusLost(juce::Component::focusChangedByTabKey);
    EXPECT_GT(f.c().variation, 0.0);
    EXPECT_EQ(f.undoSteps(), 1);
    EXPECT_DOUBLE_EQ(f.c().variation, 0.0);
}

// Regression test for FRO3467: the lane chips' row lay over Density and Chance and took every click on them.
TEST(DrumMachineClipExtras, AClickOnEachControlReachesThatControl) {
    ExtrasFixture f;
    f.addHits(kSnare, {4, 12});
    f.grid.setVisible(true); // what is under a point is only asked of a component on show
    auto& x = f.extras();
    for (juce::Component* control : std::initializer_list<juce::Component*>{&x.density, &x.chance, &x.variation,
                                                                            x.moveLeft.get(), x.moveRight.get()}) {
        ASSERT_FALSE(control->getBounds().isEmpty()) << control->getComponentID();
        for (const int px : {2, control->getWidth() / 2, control->getWidth() - 3}) {
            const auto* hit = f.grid.getComponentAt(control->getPosition() + juce::Point<int>(px, 9));
            EXPECT_TRUE(hit == control || control->isParentOf(hit)) << control->getComponentID() << " at " << px;
        }
    }
}

TEST(DrumMachineClipExtras, TheLaneRowsFieldsFollowThePickedDrumAndStayWhereTheyAre) {
    ExtrasFixture f;
    f.addHits(kSnare, {4});
    ASSERT_TRUE(f.doc.setClipRowDensity(f.clip, kKick, 0.8));
    ASSERT_TRUE(f.doc.setClipRowChance(f.clip, kKick, 0.4));
    f.grid.refreshFromDoc();
    EXPECT_EQ(f.extras().density.getValue(), 50);
    const auto density = f.extras().density.getBounds(), chance = f.extras().chance.getBounds();
    ASSERT_FALSE(density.isEmpty());
    ASSERT_FALSE(chance.isEmpty());
    EXPECT_GT(chance.getX(), density.getRight());
    f.grid.setSelectedPitch(kKick);
    EXPECT_EQ(f.extras().density.getValue(), 80);
    EXPECT_EQ(f.extras().chance.getValue(), 40);
    EXPECT_TRUE(f.extras().density.getTitle().endsWith(" density"));
    EXPECT_NE(f.extras().density.getTitle(), "Snare density");
    EXPECT_EQ(f.extras().density.getBounds(), density) << "picking a drum moves no field";
    EXPECT_EQ(f.extras().chance.getBounds(), chance);
}

TEST(DrumMachineClipExtras, MoveTurnsTheBeatAWrappingHitComesInAtTheOtherEndAndUndoIsOneStep) {
    ExtrasFixture f;
    f.addHits(kSnare, {0, 5});
    f.addHits(kKick, {31});
    f.extras().moveRight->onClick();
    EXPECT_EQ(f.starts(kSnare), (std::vector<double>{0.25, 1.5}));
    EXPECT_EQ(f.starts(kKick), (std::vector<double>{0.0})) << "the hit past the end is on the first step";
    EXPECT_EQ(f.undoSteps(), 1);
    EXPECT_EQ(f.starts(kSnare), (std::vector<double>{0.0, 1.25}));
    f.extras().moveLeft->onClick();
    EXPECT_EQ(f.starts(kSnare), (std::vector<double>{1.0, 7.75}));
    EXPECT_EQ(f.starts(kKick), (std::vector<double>{7.5}));
}

TEST(DrumMachineClipExtras, ReturnOnAMoveArrowMovesTheBeatAndSpaceStaysTheTransports) {
    ExtrasFixture f;
    f.addHits(kSnare, {4});
    EXPECT_TRUE(f.extras().moveRight->getWantsKeyboardFocus());
    EXPECT_TRUE(static_cast<juce::Component&>(*f.extras().moveRight).keyPressed(kReturn));
    // A button's key press is posted.
    ASSERT_TRUE(synth::test::waitUntil([&] { return f.starts(kSnare) == std::vector<double>{1.25}; }));
    EXPECT_EQ(f.starts(kSnare), (std::vector<double>{1.25}));
    EXPECT_FALSE(
        static_cast<juce::Component&>(*f.extras().moveRight).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_EQ(f.starts(kSnare), (std::vector<double>{1.25}));
}

TEST(DrumMachineClipExtras, EveryOneIsATabStopWithANameAndATooltip) {
    ExtrasFixture f;
    f.addHits(kSnare, {4});
    const auto stops = f.grid.getTabWalk().getStops();
    auto& x = f.extras();
    juce::Component* const own[] = {&x.variation, x.moveLeft.get(), x.moveRight.get(), &x.density, &x.chance};
    std::ptrdiff_t last = -1;
    for (auto* part : own) {
        const auto found = std::find(stops.begin(), stops.end(), part);
        SCOPED_TRACE(part->getComponentID().toStdString());
        ASSERT_NE(found, stops.end());
        EXPECT_GT(found - stops.begin(), last) << "reading order";
        last = found - stops.begin();
        EXPECT_TRUE(part->getTitle().isNotEmpty());
        EXPECT_TRUE(dynamic_cast<juce::TooltipClient*>(part)->getTooltip().isNotEmpty());
    }
    EXPECT_EQ(x.moveLeft->getTooltip(), "Shift pattern one step left");
    EXPECT_EQ(x.moveRight->getTooltip(), "Shift pattern one step right");
}

TEST(DrumMachineClipExtras, AClipWithoutAHitGreysMoveAndTheEmptyGridGreysThemAll) {
    ExtrasFixture f;
    auto& x = f.extras();
    f.grid.refreshFromDoc();
    EXPECT_FALSE(x.moveLeft->isEnabled());
    EXPECT_EQ(x.moveLeft->getTooltip(), "Add a hit first");
    EXPECT_TRUE(x.variation.isEnabled());

    const auto empty = f.doc.addTrack(TrackKind::Midi, "New drums");
    ASSERT_TRUE(f.grid.openDraft(empty, 0.0));
    for (auto* field : x.fields()) {
        EXPECT_FALSE(field->isEnabled());
        EXPECT_EQ(field->getTooltip(), "Add a hit first");
    }
    for (auto* arrow : x.arrows()) {
        EXPECT_FALSE(arrow->isEnabled());
        EXPECT_EQ(arrow->getTooltip(), "Add a hit first");
    }
}

TEST(DrumMachineClipExtras, WhatTheHeaderAndTheLaneRowCannotHoldIsInMoreAndNothingOverlaps) {
    ExtrasFixture f;
    f.addHits(kSnare, {4});
    auto& x = f.extras();
    bool sawBoth = false, sawNeither = false, sawLaneInMenu = false;
    for (int width = 420; width <= 1700; width += 20) {
        f.grid.setSize(width, 420);
        SCOPED_TRACE(width);
        const bool variation = x.variation.getWidth() > 0, move = x.moveLeft->getWidth() > 0;
        const bool lane = x.density.getWidth() > 0;
        EXPECT_EQ(move, x.moveRight->getWidth() > 0) << "Move is one item";
        EXPECT_TRUE(variation || !move) << "Move yields first";
        EXPECT_EQ(lane, x.chance.getWidth() > 0);
        const bool more = f.grid.getMoreButton().isVisible() && f.grid.getMoreButton().getWidth() > 0;
        const auto texts = menuTexts(f.grid.getMoreButton().buildMenu());
        EXPECT_EQ(hasItem(texts, "Variation"), !variation);
        EXPECT_EQ(texts.contains("Move"), !move);
        EXPECT_EQ(hasItem(texts, "Snare density") || hasItem(texts, "Snare Synth density") ||
                      texts.joinIntoString("|").contains(" density"),
                  !lane);
        if (!variation || !move || !lane)
            EXPECT_TRUE(more) << "a control with no room has a menu to be in";
        sawBoth = sawBoth || (variation && move);
        sawNeither = sawNeither || !variation;
        sawLaneInMenu = sawLaneInMenu || !lane;
        std::vector<juce::Rectangle<int>> parts;
        for (juce::Component* part :
             {static_cast<juce::Component*>(&f.grid.getHumaniseField()), static_cast<juce::Component*>(&x.variation),
              static_cast<juce::Component*>(x.moveLeft.get()), static_cast<juce::Component*>(x.moveRight.get()),
              static_cast<juce::Component*>(&f.grid.getIdeasButton()), static_cast<juce::Component*>(&x.density),
              static_cast<juce::Component*>(&x.chance)})
            if (!part->getBounds().isEmpty())
                parts.push_back(part->getBounds());
        if (more)
            parts.push_back(f.grid.getMoreButton().getBounds());
        for (size_t i = 0; i < parts.size(); ++i) {
            EXPECT_TRUE(f.grid.getLocalBounds().contains(parts[i])) << i;
            for (size_t j = i + 1; j < parts.size(); ++j)
                EXPECT_FALSE(parts[i].intersects(parts[j])) << i << " and " << j;
        }
        if (variation)
            EXPECT_GE(f.grid.getIdeasButton().getWidth(), 56) << "a new field never squeezes Ideas";
    }
    EXPECT_TRUE(sawBoth);
    EXPECT_TRUE(sawNeither);
    EXPECT_TRUE(sawLaneInMenu);
}

TEST(DrumMachineClipExtras, MoresEntriesDoWhatTheControlsDo) {
    ExtrasFixture f;
    f.addHits(kSnare, {4});
    f.grid.setSize(520, 420);
    juce::PopupMenu::Item item;
    ASSERT_NE(findItem(f.grid.getMoreButton().buildMenu(), "Variation", item), nullptr);
    juce::PopupMenu::Item choice;
    ASSERT_NE(findItem(*item.subMenu, "25%", choice), nullptr);
    choice.action();
    EXPECT_DOUBLE_EQ(f.c().variation, 0.25);
    ASSERT_NE(findItem(f.grid.getMoreButton().buildMenu(), "Move", item), nullptr);
    ASSERT_NE(findItem(*item.subMenu, "One step right", choice), nullptr);
    choice.action();
    EXPECT_EQ(f.starts(kSnare), (std::vector<double>{1.25}));
    EXPECT_EQ(f.undoSteps(), 2);
}

// Kind motion-over-time: the hits slide one step, and one that goes round fades out at one end and in at the other.
TEST(DrumMachineClipExtras, MoveSlidesTheHitsAndAWrappingOneFadesInstead) {
    const AnimationModeGuard full(synth::ui::AnimationMode::full);
    ExtrasFixture f;
    f.addHits(kSnare, {4, 31});
    f.grid.forceBlockGlideForTest(true);
    DrumMachineComponent::setAnimateOffScreenForTest(true);
    f.extras().moveRight->onClick();
    const int row = f.grid.rowOfPitch(kSnare);
    const auto cell = f.grid.cellBounds(row, 5);
    f.grid.stepBlockGlideForTest(20.0);
    const auto moving = f.grid.drawnBlocksForTest(row, 5);
    ASSERT_FALSE(moving.empty());
    EXPECT_LT(moving.front().shape.getX(), (float)cell.getX()) << "still coming from the step before";
    EXPECT_GT(moving.front().shape.getX(), (float)f.grid.cellBounds(row, 4).getX() - 1.0f);
    const auto wrapped = f.grid.drawnBlocksForTest(row, 0);
    ASSERT_FALSE(wrapped.empty());
    EXPECT_LT(wrapped.front().shape.getX(), (float)f.grid.cellBounds(row, 1).getX())
        << "the hit that went round never flies across the grid";
    EXPECT_LT(f.grid.hitScaleForTest(row, 0), 1.0f) << "it grows in at the first step";
    DrumMachineComponent::setAnimateOffScreenForTest(false);
    f.grid.finishMotionsForTest();
}

TEST(DrumMachineClipExtras, TheMarksFollowTheClipTheKnobsAndThePass) {
    ExtrasFixture f;
    f.addHits(kSnare, {0, 3, 7, 9, 13, 20, 27, 30}, 80);
    auto& marks = f.extras().marks;
    EXPECT_EQ(marks.addedCount(), 0);
    EXPECT_EQ(marks.skippedCount(), 0);

    ASSERT_TRUE(f.doc.setClipRowDensity(f.clip, kSnare, 0.1));
    f.grid.refreshFromDoc();
    EXPECT_GT(marks.skippedCount(), 0);
    EXPECT_EQ(marks.addedCount(), 0);
    ASSERT_TRUE(f.doc.setClipRowDensity(f.clip, kSnare, 0.5));

    synth::DrumBeatNow now;
    synth::ui::KitRows rows;
    rows.beatNow = [&now] { return now; };
    rows.lanes.push_back({kSnare, "Snare"});
    f.grid.kitRowsProvider = [&rows](synth::ui::KitRows& out) {
        out = rows;
        return true;
    };
    f.grid.refreshKitRows();
    now.density = 0.95;
    f.grid.refreshKitRows();
    EXPECT_GT(marks.addedCount(), 0) << "the kit's Density knob adds hits to every clip it plays";
    EXPECT_EQ(marks.skippedCount(), 0);
    EXPECT_EQ(f.c().notes.size(), 8u) << "the drawn beat never changes";

    now = {0.5, 0.8, 0};
    f.grid.refreshKitRows();
    std::set<std::vector<std::pair<int, int>>> passes;
    for (int pass = 0; pass < 6; ++pass) {
        now.pass = pass;
        f.grid.refreshKitRows();
        std::vector<std::pair<int, int>> added;
        for (const auto& hit : marks.addedHits())
            added.emplace_back(hit.pitch, hit.step);
        passes.insert(added);
    }
    EXPECT_GT(passes.size(), 1u) << "Variation picks other hits on another pass";
}
