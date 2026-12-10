// The song cards' section blocks and track dots: each explains itself (bug kind sibling-gap: the guard walks both
// cards), the finished card's dots take the timeline's colour, and each row is one Tab stop with Left and Right inside.
#include "../../Accessibility/AccessibilityAudit.h"
#include "SongChatRig.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/PointerState.h"
#include "UI/Timeline/TrackColour.h"

using namespace synth;

namespace {

SongSession builtSongSession() {
    SongSession session;
    session.requestText = "a song";
    juce::String error;
    songsteps::PlanReply reply;
    EXPECT_TRUE(songsteps::parsePlanReply(song_chat_rig::kPlanData, reply, error)) << error;
    session.adoptPlan(reply, true);
    session.phase = SongSession::Phase::built;
    return session;
}

std::vector<juce::Component*> withIdPrefix(juce::Component& root, const juce::String& prefix) {
    std::vector<juce::Component*> out;
    for (auto* child : root.getChildren()) {
        const auto id = child->getComponentID();
        // The rows themselves ("songSummarySections", "songSummaryDots") are not one of the marks.
        if (id.startsWith(prefix) && id != "songSummarySections" && id != "songSummaryDots")
            out.push_back(child);
        for (auto* found : withIdPrefix(*child, prefix))
            out.push_back(found);
    }
    return out;
}

void expectEachExplains(const std::vector<juce::Component*>& items, size_t painted, const char* what) {
    EXPECT_EQ(items.size(), painted) << what << ": one component per painted mark";
    for (auto* item : items) {
        auto* client = dynamic_cast<juce::TooltipClient*>(item);
        ASSERT_NE(client, nullptr) << what;
        EXPECT_TRUE(client->getTooltip().isNotEmpty()) << what << " " << item->getComponentID();
        EXPECT_FALSE(item->getBounds().isEmpty()) << what << " " << item->getComponentID();
        bool clicks = false, childClicks = false;
        item->getParentComponent()->getInterceptsMouseClicks(clicks, childClicks);
        EXPECT_TRUE(clicks || childClicks) << "hover reaches the " << what;
    }
}

} // namespace

// Guard: every section block and track dot painted on either song card has a tooltip.
TEST(SongCardTips, EverySectionBlockAndTrackDotOnBothSongCardsHasATooltip) {
    auto planSession = builtSongSession();
    planSession.phase = SongSession::Phase::ready;
    SongPlanCard plan(planSession, {});
    plan.setSize(320, plan.getRequiredHeight(320));
    const auto sections = planSession.reply.plan.sections.size();
    expectEachExplains(withIdPrefix(plan, "songSection:"), sections, "plan card block");

    auto session = builtSongSession();
    BuildStepsCard card(session, {});
    card.setSize(320, card.getRequiredHeight(320));
    auto& summary = card.summaryForTesting();
    expectEachExplains(withIdPrefix(card, "songSummarySection"), summary.sectionShares().size(), "finished block");
    expectEachExplains(withIdPrefix(card, "songSummaryDot"), summary.trackDotColours().size(), "finished dot");
    bool clicks = false, childClicks = false;
    summary.getInterceptsMouseClicks(clicks, childClicks);
    EXPECT_FALSE(clicks) << "the summary's own background still passes clicks through";
    EXPECT_TRUE(childClicks);
    EXPECT_TRUE(summary.getDescription().contains("Intro, Drop")) << summary.getDescription();
    EXPECT_TRUE(summary.getDescription().contains("Kit")) << summary.getDescription();
}

TEST(SongCardTips, TheFinishedStripAndDotsAreOneTabStopEachWithLeftAndRight) {
    auto session = builtSongSession();
    session.reply.plan.tracks.push_back({});
    session.reply.plan.tracks.back().name = "reese bass";
    session.reply.plan.tracks.back().instrument = "Oscillator";
    BuildStepsCard card(session, {});
    card.setSize(320, card.getRequiredHeight(320));
    auto& strip = card.summaryForTesting().sectionStrip();
    auto& dots = card.summaryForTesting().trackDots();
    EXPECT_TRUE(strip.getWantsKeyboardFocus());
    EXPECT_TRUE(dots.getWantsKeyboardFocus());
    for (int i = 0; i < strip.blockCount(); ++i)
        EXPECT_FALSE(strip.block(i)->getWantsKeyboardFocus());
    for (int i = 0; i < dots.dotCount(); ++i)
        EXPECT_FALSE(dots.dot(i)->getWantsKeyboardFocus());

    EXPECT_TRUE(strip.getDescription().contains("Selected: Intro")) << strip.getDescription();
    EXPECT_TRUE(strip.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(strip.currentIndex(), 1);
    EXPECT_TRUE(strip.getDescription().contains("Selected: Drop")) << strip.getDescription();
    strip.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    EXPECT_EQ(strip.currentIndex(), 1) << "stops at the end";
    strip.keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
    EXPECT_EQ(strip.currentIndex(), 0);

    EXPECT_TRUE(dots.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(dots.currentIndex(), 1);
    EXPECT_EQ(dots.dot(1)->getTitle(), juce::String::fromUTF8("Reese bass \xC2\xB7 Oscillator"));
    EXPECT_TRUE(dots.getDescription().contains("Selected: Reese bass")) << dots.getDescription();
    EXPECT_FALSE(dots.keyPressed(juce::KeyPress(juce::KeyPress::tabKey)));
    for (const auto& gap : synth::test::auditAccessibility(card.summaryForTesting()))
        ADD_FAILURE() << gap.path;
}

// Bug kind index-identity: a project that already had tracks shifts the timeline's colours away from plan order.
TEST(SongCardTips, TheDotTakesTheBuiltTracksTimelineColourNotThePlanIndex) {
    song_chat_rig::SongRig rig("SongCardTipsColour");
    rig.doc.addTrack(TrackKind::Midi, "Old one");
    rig.doc.addTrack(TrackKind::Midi, "Old two");
    const auto kit = rig.doc.addTrack(TrackKind::Midi, "Kit");
    rig.doc.setTrackColour(kit, ui::trackPaletteColour(2).getARGB());
    ASSERT_TRUE(rig.chat->showSongCardForTesting(song_chat_rig::kPlanData, "built", 3, 3, {}, {}));
    ASSERT_NE(rig.buildCard(), nullptr);
    auto& summary = rig.buildCard()->summaryForTesting();
    ASSERT_EQ(summary.trackDotColours().size(), 1u);
    EXPECT_EQ(summary.trackDotColours()[0], ui::trackPaletteColour(2));

    rig.doc.setTrackColour(kit, ui::trackPaletteColour(5).getARGB());
    EXPECT_EQ(summary.trackDotColours()[0], ui::trackPaletteColour(5)) << "a recolour shows at the next paint";
}

// A sighted keyboard user sees the tip: it shows beside the row for the ringed mark, follows Left and Right, and goes
// with Escape or the focus. A mouse press shows none here (hover has it), and "Show info tooltips" off hides it.
TEST(SongCardTips, TheRingedBlockOrDotShowsItsTipForTheKeyboard) {
    juce::PropertiesFile::Options options;
    options.applicationName = "SongCardKeyboardTipTest";
    options.filenameSuffix = "test";
    juce::ApplicationProperties properties;
    properties.setStorageParameters(options);
    properties.getUserSettings()->clear();

    auto session = builtSongSession();
    juce::Component window;
    window.setSize(500, 600);
    ui::AppTooltipWindow tips(&window, &properties);
    BuildStepsCard card(session, {});
    window.addAndMakeVisible(card);
    card.setBounds(40, 40, 320, card.getRequiredHeight(320));

    auto check = [&](auto& row, juce::Component& first, juce::Component& second) {
        auto tipOf = [](juce::Component& c) { return dynamic_cast<juce::TooltipClient&>(c).getTooltip(); };
        row.focusGained(juce::Component::focusChangedByMouseClick);
        EXPECT_TRUE(tips.focusTipText().isEmpty()) << "a click shows no keyboard tip";
        row.focusGained(juce::Component::focusChangedByTabKey);
        EXPECT_EQ(tips.focusTipText(), tipOf(first));
        EXPECT_TRUE(row.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
        EXPECT_EQ(tips.focusTipText(), tipOf(second));
        EXPECT_TRUE(row.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        EXPECT_TRUE(tips.focusTipText().isEmpty());
        EXPECT_FALSE(row.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))) << "Escape passes on with no tip up";
        row.focusGained(juce::Component::focusChangedDirectly);
        row.focusLost(juce::Component::focusChangedDirectly);
        EXPECT_TRUE(tips.focusTipText().isEmpty());
        row.setCurrent(0);

        properties.getUserSettings()->setValue(ui::kShowInfoTooltipsKey, false);
        row.focusGained(juce::Component::focusChangedByTabKey);
        EXPECT_TRUE(tips.focusTipText().isEmpty()) << "info tooltips are off";
        properties.getUserSettings()->setValue(ui::kShowInfoTooltipsKey, true);
    };

    auto& strip = card.summaryForTesting().sectionStrip();
    check(strip, *strip.block(0), *strip.block(1));

    session.reply.plan.tracks.push_back(session.reply.plan.tracks.front());
    session.reply.plan.tracks.back().name = "reese bass";
    BuildStepsCard twoTracks(session, {});
    window.addAndMakeVisible(twoTracks);
    twoTracks.setBounds(40, 300, 320, twoTracks.getRequiredHeight(320));
    auto& dots = twoTracks.summaryForTesting().trackDots();
    check(dots, *dots.dot(0), *dots.dot(1));
    properties.getUserSettings()->clear();
}

// A mouse left resting over something with a tooltip must not take the keyboard's tip away: juce shows that hover tip
// again by itself half a second after any tip is hidden. Moving the mouse hands the tip back to hover.
TEST(SongCardTips, ARestingMouseDoesNotReplaceTheKeyboardTipAndAMovedOneDoes) {
    struct PointerReset {
        ~PointerReset() { ui::clearSyntheticPointer(); }
    } reset;
    auto session = builtSongSession();
    juce::Component window;
    window.setSize(500, 600);
    ui::AppTooltipWindow tips(&window);
    BuildStepsCard card(session, {});
    window.addAndMakeVisible(card);
    card.setBounds(40, 40, 320, card.getRequiredHeight(320));
    juce::TextButton hovered;
    hovered.setTooltip("Patch canvas");
    window.addAndMakeVisible(hovered);

    ui::setSyntheticPointer({10, 10});
    const auto hoverTip = tips.getTipFor(hovered);
    auto& strip = card.summaryForTesting().sectionStrip();
    strip.focusGained(juce::Component::focusChangedByTabKey);
    ASSERT_FALSE(tips.focusTipText().isEmpty());
    EXPECT_TRUE(tips.getTipFor(hovered).isEmpty()) << "the pointer has not moved";
    ui::setSyntheticPointer({60, 60});
    EXPECT_EQ(tips.getTipFor(hovered), hoverTip);
}

// The card leaving its window (a chat redraw, the AI panel moving to its own window) takes the tip with it.
TEST(SongCardTips, TheKeyboardTipDoesNotStayBehindWhenTheCardLeavesItsWindow) {
    auto session = builtSongSession();
    juce::Component window;
    window.setSize(500, 600);
    ui::AppTooltipWindow tips(&window);
    BuildStepsCard card(session, {});
    window.addAndMakeVisible(card);
    card.setBounds(40, 40, 320, card.getRequiredHeight(320));
    auto& strip = card.summaryForTesting().sectionStrip();
    strip.focusGained(juce::Component::focusChangedByTabKey);
    ASSERT_FALSE(tips.focusTipText().isEmpty());
    window.removeChildComponent(&card);
    strip.focusLost(juce::Component::focusChangedDirectly);
    EXPECT_TRUE(tips.focusTipText().isEmpty());
}

// The finished card's lead dot says which kind of lead it is, even when the name and kind are long.
TEST(SongCardTips, TheLeadDotNamesItsKindOfLeadAndOtherDotsKeepTheShortRule) {
    auto session = builtSongSession();
    auto addTrack = [&](const char* name, const char* role, const char* instrument, const char* sound) {
        session.reply.plan.tracks.push_back({});
        auto& t = session.reply.plan.tracks.back();
        t.name = name;
        t.role = role;
        t.instrument = instrument;
        t.sound = sound;
    };
    addTrack("lead", "lead", "Supersaw", "bright detuned saw");
    addTrack("Hook line", "lead", "", "A very long free text description of a sound");
    addTrack("pad", "pad", "A very long instrument name for a pad", "");
    BuildStepsCard card(session, {});
    card.setSize(320, card.getRequiredHeight(320));
    auto& dots = card.summaryForTesting().trackDots();
    ASSERT_EQ(dots.dotCount(), 4);
    EXPECT_EQ(dots.dot(1)->getTitle(), juce::String::fromUTF8("Lead \xC2\xB7 Supersaw"));
    const auto fallback = dots.dot(2)->getTitle();
    EXPECT_TRUE(fallback.startsWith(juce::String::fromUTF8("Hook line \xC2\xB7 A very long"))) << fallback;
    EXPECT_LE(fallback.length(), 40);
    EXPECT_EQ(dots.dot(3)->getTitle(), "Pad") << "a non-lead keeps the one-short-line rule";
}
