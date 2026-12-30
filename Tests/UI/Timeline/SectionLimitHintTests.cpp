// SectionLimitHintTests.cpp -- the hint beside the pointer while a drag is held by its section's end: its fade, and a
// guard on every place that still says the same thing with a toast.
#include "../../TestWait.h"
#include "../Layout/NativeWindowTestGuard.h"
#include "TestPaths.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/SectionLimitHint.h"
#include <gtest/gtest.h>
#include <map>
#include <vector>

using synth::ui::SectionLimitHint;

TEST(SectionLimitHintTest, ShowsWhileCappedAndRemembersItUntilTheNextPress) {
    juce::Component owner;
    owner.setBounds(0, 0, 300, 100);
    owner.setVisible(true);
    SectionLimitHint hint(owner);
    hint.update("Held", {50.0f, 50.0f});
    EXPECT_EQ(hint.getShownText(), "Held");
    hint.update(nullptr, {40.0f, 50.0f});
    EXPECT_TRUE(hint.getShownText().isEmpty());
    EXPECT_TRUE(hint.wasShown());
    hint.press();
    EXPECT_FALSE(hint.wasShown());
}

TEST(SectionLimitHintTest, StaysInsideTheOwnerNearTheTopRightCorner) {
    juce::Component owner;
    owner.setBounds(0, 0, 300, 100);
    SectionLimitHint hint(owner);
    hint.update("Hold Option to grow the section", {299.0f, 1.0f});
    EXPECT_TRUE(owner.getLocalBounds().contains(hint.getBounds())) << hint.getBounds().toString();
}

TEST(SectionLimitHintTest, HidingTheOwnerHidesTheHint) {
    juce::Component owner;
    owner.setVisible(true);
    SectionLimitHint hint(owner);
    hint.update("Held", {5.0f, 5.0f});
    owner.setVisible(false);
    EXPECT_TRUE(hint.getShownText().isEmpty());
}

namespace {

// Opacities the hint takes over 400 ms in a real window; empty when this environment has no window.
std::vector<float> opacitiesAfterShowing(bool reduceMotion) {
    if (nativeWindowsAbortHere())
        return {};
    juce::Component owner;
    owner.setBounds(200, 200, 240, 80);
    owner.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    owner.setVisible(true);
    if (!owner.isShowing())
        return {};
    synth::ui::setReducedMotionForTest(reduceMotion);
    SectionLimitHint hint(owner);
    hint.update("Held", {50.0f, 50.0f});
    std::vector<float> seen{hint.getOpacity()};
    synth::test::waitUntil(
        [&] {
            seen.push_back(hint.getOpacity());
            return seen.back() >= 1.0f;
        },
        400, 5);
    synth::ui::setReducedMotionForTest({});
    return seen;
}

bool hasIntermediate(const std::vector<float>& opacities) {
    for (float o : opacities)
        if (o > 0.0f && o < 1.0f)
            return true;
    return false;
}

} // namespace

TEST(SectionLimitHintTest, FadesInThroughIntermediateOpacities) {
    const auto seen = opacitiesAfterShowing(false);
    if (seen.empty() || seen.back() <= 0.0f)
        GTEST_SKIP() << "no native window or no display frames in this environment";
    EXPECT_TRUE(hasIntermediate(seen));
}

TEST(SectionLimitHintTest, ReduceMotionLandsAtOnce) {
    const auto seen = opacitiesAfterShowing(true);
    if (seen.empty())
        GTEST_SKIP() << "no native window in this environment";
    EXPECT_FLOAT_EQ(seen.front(), 1.0f);
}

// Every use of a section-cap toast is listed here with how it is reached. A new use fails until it is listed: a drag
// shows the hint beside the pointer (SectionLimitHint) instead of a toast; anything without a drag toasts.
TEST(SectionCapToastRegistry, EveryToastSiteSaysWhetherADragReachesIt) {
    struct Site {
        int trimmed;
        int edgeHeld;
        const char* kind;
    };
    const std::map<juce::String, Site> known{
        {"MainComponent/MainComponentSequencerClips.cpp",
         {1, 0, "a pattern put in the song: a press, or a drop whose drag shows no hint"}},
        {"UI/PianoRoll/PianoRollComponent/PianoRollAudition.cpp",
         {0, 2, "drag: silent when the hint showed; toast otherwise"}},
        {"UI/Timeline/TimelineClipLaneArea/TimelineClipLaneEditTools.cpp", {1, 0, "non-drag: context menu duplicate"}},
        {"UI/Timeline/TimelineClipLaneArea/TimelineClipLaneKeyboard.cpp", {1, 0, "non-drag: keyboard nudge"}},
        {"UI/Timeline/TimelinePanelComponent/TimelinePanelClipClipboard.cpp", {2, 0, "non-drag: paste and duplicate"}},
    };

    const auto source = juce::File(TESTS_ROOT_DIR).getSiblingFile("Source");
    std::map<juce::String, std::pair<int, int>> found;
    const auto count = [](const juce::String& text, const juce::String& needle) {
        int n = 0;
        for (int at = text.indexOf(needle); at >= 0; at = text.indexOf(at + 1, needle))
            ++n;
        return n;
    };
    for (const auto& file : source.findChildFiles(juce::File::findFiles, true, "*.cpp;*.h")) {
        if (file.getFileName() == "SectionCapMessages.h")
            continue;
        const auto text = file.loadFileAsString();
        const int trimmed = count(text, "kClipEndTrimmedBySectionToast");
        const int held = count(text, "kClipEdgeHeldBySectionToast");
        if (trimmed + held > 0)
            found[file.getRelativePathFrom(source).replaceCharacter('\\', '/')] = {trimmed, held};
    }

    EXPECT_EQ(found.size(), known.size());
    for (const auto& [path, counts] : found) {
        const auto site = known.find(path);
        ASSERT_NE(site, known.end()) << "unlisted section-cap toast in " << path;
        EXPECT_EQ(counts.first, site->second.trimmed) << path;
        EXPECT_EQ(counts.second, site->second.edgeHeld) << path;
    }
}
