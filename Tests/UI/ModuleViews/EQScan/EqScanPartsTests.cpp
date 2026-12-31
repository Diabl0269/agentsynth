// EqScanPartsTests.cpp -- the parts of the whole-song scan's view on their own (docs/layout/visualizers.md
// #scanning-the-whole-song): the words, the toolbar button, a row's count, the lines at the foot of the list and the
// popover with a track's places. What they do together in the window is in AllEqsScanTests.cpp.

#include "../../../TestWait.h"
#include "ClashPlacesPopoverFixture.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/EQScan/EqClashCount.h"
#include "UI/ModuleViews/EQScan/EqScanButton.h"
#include "UI/ModuleViews/EQScan/EqScanResultLine.h"
#include "UI/ModuleViews/EQScan/EqScanText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <gtest/gtest.h>

namespace {
using namespace synth::ui;
using State = EqClashScan::State;

const juce::String kDash = juce::String::fromUTF8("\xE2\x80\x93");
const juce::KeyPress kLeft(juce::KeyPress::leftKey), kRight(juce::KeyPress::rightKey), kHome(juce::KeyPress::homeKey),
    kEnd(juce::KeyPress::endKey), kEscape(juce::KeyPress::escapeKey), kSpace(juce::KeyPress::spaceKey);

synth::ClashPlace bars(std::int64_t first, std::int64_t last, float hz = 1000.0f) {
    return {first, last, 0.0, 4.0, hz, 0.5f};
}

juce::Image paintOf(juce::Component& component) {
    return component.createComponentSnapshot(component.getLocalBounds(), true, 1.0f);
}

/** How many pixels are `wanted`, give or take what the edges blend. */
int pixelsNear(const juce::Image& image, juce::Colour wanted) {
    int found = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x) {
            const auto c = image.getPixelAt(x, y);
            if (c.getAlpha() > 200 && std::abs(c.getRed() - wanted.getRed()) < 24 &&
                std::abs(c.getGreen() - wanted.getGreen()) < 24 && std::abs(c.getBlue() - wanted.getBlue()) < 24)
                ++found;
        }
    return found;
}

/** Frames run with nothing on screen, stepped by hand; everything is put back afterwards. */
struct Animated {
    explicit Animated(AnimationMode mode = AnimationMode::full) {
        setAnimationMode(mode);
        FadeVisibility::setAnimateOffScreenForTest(true);
    }
    ~Animated() {
        FadeVisibility::setAnimateOffScreenForTest(false);
        setAnimationMode(AnimationMode::followSystem);
    }
};

struct Count {
    EqClashCount chip;
    explicit Count(int count = 3, bool stale = false) {
        chip.setSize(26, 27);
        show(count, stale);
    }
    void show(int count, bool stale = false) { chip.setLook({"Kick", "Bass", count, stale}, false); }
};

struct Places {
    std::vector<synth::ClashPlace> gone;
    double beat = 0.0;
    EqClashPlacesPopover popover;
    explicit Places(EqClashPlacesPopover::View view = synth::test::makeClashPlacesView())
        : popover(
              std::move(view), [this](const synth::ClashPlace& place) { gone.push_back(place); },
              [this] { return beat; }) {}
    juce::Button& row(int i) { return *popover.getRows()[(size_t)i]; }
};
} // namespace

// ---- The words ----

TEST(EqScanText, CountsOneAndMany) {
    EXPECT_EQ(scanPlacesText(1), "1 place in the song");
    EXPECT_EQ(scanPlacesText(3), "3 places in the song");
    EXPECT_EQ(scanCountText("Kick", "Bass", 3), "3 places in the song where Kick clashes with Bass");
    EXPECT_EQ(scanCountText("Kick", "Bass", 1), "1 place in the song where Kick clashes with Bass");
    EXPECT_EQ(scanResultText("Bass", 0), "Nothing clashes with Bass");
    EXPECT_EQ(scanResultText("Bass", 1), "1 track clashes with Bass");
    EXPECT_EQ(scanResultText("Bass", 3), "3 tracks clash with Bass");
}

TEST(EqScanText, NamesThePlaceByItsBarsAndItsPitch) {
    EXPECT_EQ(scanBarsText(bars(17, 24)), "Bars 17" + kDash + "24");
    EXPECT_EQ(scanBarsText(bars(17, 17)), "Bar 17");
    EXPECT_EQ(scanJumpText(bars(17, 24)), "Jump to bars 17" + kDash + "24");
    EXPECT_EQ(scanJumpText(bars(17, 17)), "Jump to bar 17");
    EXPECT_EQ(scanLoudestText(bars(1, 1, 2100.0f)), "loudest at 2.1 kHz");
    EXPECT_EQ(scanLoudestText(bars(1, 1, 82.0f)), "loudest at 82 Hz");
}

// ---- The button ----

TEST(EqScanButton, SaysWhatAPressDoesInEachState) {
    EqScanButton button;
    button.setSize(EqScanButton::idealWidth(), 24);
    struct Case {
        State state;
        const char* text;
        const char* tip;
        bool lit;
    };
    for (const auto& [state, text, tip, lit] : {Case{State::Idle, "Scan song", "Scan the song for clashes", false},
                                                Case{State::Scanning, "42%", "Stop the scan", false},
                                                Case{State::Done, "Scan song", "Scan the song for clashes", true},
                                                Case{State::Stale, "Scan again", "Scan the song for clashes", true}}) {
        SCOPED_TRACE(text);
        button.show({true, state, 42, {}});
        EXPECT_EQ(button.getButtonText(), text);
        EXPECT_EQ(button.getTooltip(), tip);
        EXPECT_EQ(button.getToggleState(), lit);
        EXPECT_TRUE(button.getTitle().isNotEmpty());
    }
}

TEST(EqScanButton, ItsWidthFitsEveryTextItEverShows) {
    const juce::Font font = synth::theme::AppLookAndFeel::uiFont(12.0f);
    for (const auto& text : {scanButtonText(State::Idle, 0), scanButtonText(State::Stale, 0),
                             scanButtonText(State::Scanning, 0), scanButtonText(State::Scanning, 100)})
        EXPECT_GE(EqScanButton::idealWidth() - EqScanButton::compactWidth(),
                  juce::GlyphArrangement::getStringWidthInt(font, text))
            << text;
}

TEST(EqScanButton, ARefusedScanSaysWhyAndStillAnswersAPress) {
    EqScanButton button;
    button.show({true, State::Idle, 0, "Stop recording to scan the song"});
    EXPECT_EQ(button.getTooltip(), "Stop recording to scan the song");
    EXPECT_TRUE(button.isEnabled()) << "a disabled button could not say why";
}

TEST(EqScanButton, TheIconAloneMovesItsWordsToTheTooltip) {
    EqScanButton button;
    button.setCompact(true);
    button.show({true, State::Scanning, 42, {}});
    EXPECT_TRUE(button.getTooltip().contains("42%")) << button.getTooltip();
    EXPECT_TRUE(button.getTooltip().contains("Stop the scan")) << button.getTooltip();
    EXPECT_LT(EqScanButton::compactWidth(), EqScanButton::idealWidth());
}

// ---- A row's count ----

TEST(EqScanCount, ItsWordsAreForTheMouseAndForAScreenReader) {
    Count count;
    EXPECT_EQ(count.chip.getButtonText(), "3");
    EXPECT_EQ(count.chip.getTooltip(), "3 places in the song where Kick clashes with Bass");
    EXPECT_EQ(count.chip.getTitle(), "3 places in the song where Kick clashes with Bass. Show them.");
    count.show(1);
    EXPECT_EQ(count.chip.getTooltip(), "1 place in the song where Kick clashes with Bass");
}

TEST(EqScanCount, ThePillIsWideEnoughForItsNumberAndNeverWiderThanItsColumn) {
    for (const int places : {1, 11, 99, 250}) {
        SCOPED_TRACE(places);
        Count count(places);
        const auto pill = count.chip.pill();
        EXPECT_EQ(pill.getHeight(), 17);
        EXPECT_GE(pill.getWidth(), 22);
        EXPECT_TRUE(count.chip.getLocalBounds().contains(pill)) << pill.toString();
    }
    EXPECT_EQ(Count(250).chip.getButtonText(), "99+");
}

TEST(EqScanCount, OpenFillsItWithTheClashColourAndStaleNeverDoes) {
    Count live, old(3, true);
    const auto clash = synth::theme::themeOf(live.chip).colors.error;
    const int outline = pixelsNear(paintOf(live.chip), clash);
    live.chip.setOpen(true);
    EXPECT_GT(pixelsNear(paintOf(live.chip), clash), outline + 80) << "filled";
    for (const bool open : {false, true}) {
        old.chip.setOpen(open);
        EXPECT_EQ(pixelsNear(paintOf(old.chip), clash), 0) << "open " << open;
    }
}

// ---- The lines at the foot ----

TEST(EqScanResultLine, ItTakesNoRoomWithNothingToSayAndMoreForANote) {
    EqScanResultLine line;
    EXPECT_EQ(line.getEasedHeight(), 0);
    line.show("2 tracks clash with Bass", {}, false);
    EXPECT_EQ(line.getEasedHeight(), EqScanResultLine::kLine);
    EXPECT_EQ(line.getText(), "2 tracks clash with Bass");
    line.show("Nothing clashes with Bass", "Solo is on: only soloed tracks were scanned", false);
    EXPECT_EQ(line.getEasedHeight(), EqScanResultLine::kLine + EqScanResultLine::kNote);
    line.show({}, {}, false);
    EXPECT_EQ(line.getEasedHeight(), 0);
    EXPECT_EQ(line.getText(), juce::String());
}

TEST(EqScanResultLine, ItGrowsInStepsAndReduceMotionLandsItsHeightAtOnce) {
    for (const auto mode : {AnimationMode::full, AnimationMode::reduced, AnimationMode::off}) {
        SCOPED_TRACE((int)mode);
        const Animated animated(mode);
        juce::Component parent;
        EqScanResultLine line;
        parent.addChildComponent(line);
        line.show("2 tracks clash with Bass", {}, true);
        if (mode == AnimationMode::full) {
            FadeVisibility::stepAllForTest(0.5f);
            EXPECT_GT(line.getEasedHeight(), 0);
            EXPECT_LT(line.getEasedHeight(), EqScanResultLine::kLine);
            FadeVisibility::stepAllForTest(1.0f);
        }
        EXPECT_EQ(line.getEasedHeight(), EqScanResultLine::kLine);
        FadeVisibility::stepAllForTest(1.0f);
    }
}

// ---- The popover ----

TEST(EqScanPlaces, ItShowsEightRowsThenScrolls) {
    for (const int places : {1, 8, 11}) {
        SCOPED_TRACE(places);
        Places rig(synth::test::makeClashPlacesView(places));
        EXPECT_EQ(rig.popover.getWidth(), 362);
        EXPECT_EQ((int)rig.popover.getRows().size(), places);
        auto& view = rig.popover.getViewport();
        EXPECT_EQ(view.getHeight(), 26 * juce::jmin(8, places));
        EXPECT_EQ(view.getViewedComponent()->getHeight(), 26 * places);
        EXPECT_EQ(view.getVerticalScrollBar().isVisible(), places > 8);
        for (auto* row : rig.popover.getRows())
            EXPECT_LE(row->getRight(), view.getMaximumVisibleWidth()) << "under the scroll bar";
    }
}

TEST(EqScanPlaces, ARowIsNamedByWhereItGoesAndGoesThere) {
    Places rig;
    EXPECT_EQ(rig.popover.getTitle(), "Kick and Bass");
    EXPECT_EQ(rig.row(0).getButtonText(), "Bars 1" + kDash + "4");
    EXPECT_EQ(rig.row(0).getTitle(), "Jump to bars 1" + kDash + "4");
    EXPECT_EQ(rig.row(0).getTooltip(), rig.row(0).getTitle());
    EXPECT_EQ(rig.row(0).getDescription(), "loudest at 82 Hz");
    EXPECT_EQ(rig.row(1).getDescription(), "loudest at 2.1 kHz, playing here");
    rig.row(3).onClick();
    ASSERT_EQ(rig.gone.size(), 1u);
    EXPECT_EQ(rig.gone[0].firstBar, 25);
}

TEST(EqScanPlaces, NoRowIsPlayingHereBeforeAJump) {
    auto view = synth::test::makeClashPlacesView();
    view.current.reset();
    Places rig(view);
    const auto lit = [&rig] {
        std::vector<int> rows;
        for (int i = 0; i < (int)rig.popover.getRows().size(); ++i)
            if (rig.row(i).getToggleState())
                rows.push_back(i);
        return rows;
    };
    EXPECT_TRUE(lit().empty()) << "the playhead at bar 1 is not a jump there";
    rig.popover.update("Kick", "Bass", 4, false);
    EXPECT_EQ(lit(), std::vector<int>{4});
    rig.popover.update("Kick", "Bass", std::nullopt, false);
    EXPECT_TRUE(lit().empty());
}

TEST(EqScanPlaces, LeftAndRightStepFromTheCurrentPlaceAndStopAtTheEnds) {
    Places rig;
    const auto press = [&](const juce::KeyPress& key) {
        EXPECT_TRUE(rig.popover.keyForTest(key));
        if (!rig.gone.empty())
            rig.popover.update("Kick", "Bass", (int)(rig.gone.back().firstBar - 1) / 8, false);
        return rig.popover.getView().current.value_or(-1);
    };
    EXPECT_EQ(press(kRight), 2);
    EXPECT_EQ(press(kLeft), 1);
    EXPECT_EQ(press(kLeft), 0);
    EXPECT_EQ(rig.gone.size(), 3u);
    EXPECT_EQ(press(kLeft), 0);
    EXPECT_EQ(rig.gone.size(), 3u) << "already there: the playhead is not thrown back to its start";
}

TEST(EqScanPlaces, TheFirstArrowGoesToTheFirstPlace) {
    auto view = synth::test::makeClashPlacesView();
    view.current.reset();
    for (const auto& key : {kLeft, kRight}) {
        Places rig(view);
        EXPECT_TRUE(rig.popover.keyForTest(key));
        ASSERT_EQ(rig.gone.size(), 1u);
        EXPECT_EQ(rig.gone[0].firstBar, 1);
    }
}

TEST(EqScanPlaces, OtherKeysGoToTheWindowAndEscapeStaysWithThePopover) {
    Places rig;
    std::vector<juce::KeyPress> passed;
    rig.popover.onKey = [&](const juce::KeyPress& key) {
        passed.push_back(key);
        return true;
    };
    EXPECT_TRUE(rig.popover.keyPressed(kSpace));
    EXPECT_FALSE(rig.popover.keyPressed(kEscape));
    EXPECT_EQ(passed, std::vector<juce::KeyPress>{kSpace});
    const juce::KeyPress altRight(juce::KeyPress::rightKey, juce::ModifierKeys::altModifier, 0);
    EXPECT_FALSE(rig.popover.keyForTest(altRight)) << "a shortcut, not a step";
    EXPECT_TRUE(rig.gone.empty());
}

TEST(EqScanPlaces, AStaleResultSaysSoInPlaceOfTheKeys) {
    Places rig;
    EXPECT_TRUE(rig.popover.getFootNote().startsWith("A click moves the playhead there and loops those bars."));
    rig.popover.update("Kick", "Bass", std::nullopt, true);
    EXPECT_TRUE(rig.popover.getFootNote().startsWith("The song changed since the scan"));
    EXPECT_EQ(rig.popover.getRows().size(), 11u) << "the older places stay";
}

TEST(EqScanPlaces, NothingInItOverlaps) {
    for (const bool sections : {true, false}) {
        auto view = synth::test::makeClashPlacesView();
        if (!sections)
            view.sections.clear();
        Places rig(view);
        int bottom = 0;
        for (auto* child : rig.popover.getChildren()) {
            EXPECT_GE(child->getY(), bottom);
            EXPECT_TRUE(rig.popover.getLocalBounds().contains(child->getBounds()));
            bottom = child->getBottom();
        }
        EXPECT_GE(rig.popover.getHeight() - bottom, 30) << "room for the two lines at the foot";
    }
}
