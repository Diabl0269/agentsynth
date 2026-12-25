// AIChatCardActionRowTests.cpp
// The one placement rule for every AI card's action row (CardActionRow.h): quiet link or stop button at the far left,
// an outlined second action left of the primary, the primary filled in the right corner, one row, nothing overlapping.
// Guards the kind "sibling-gap" for the edit-plan, song-plan and build-steps cards; and the plan card's selectable text
// (copy, not a Tab stop, no outline of its own).

#include "../../Accessibility/TabOrderHelpers.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "SongChatRig.h"
#include "UI/Assistant/AIChatComponent/BuildStepsCard.h"
#include "UI/Assistant/AIChatComponent/CardActionRow.h"
#include "UI/Assistant/AIChatComponent/FollowUpRow.h"
#include "UI/Assistant/AIChatComponent/GlyphTextButton.h"
#include "UI/Assistant/AIChatComponent/SelectableChatText.h"
#include "UI/Assistant/AIChatComponent/SongPlanCard.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/StopButton.h"
#include "UI/Theme/ReadableText.h"
#include "UI/Theme/ThemeManager.h"

using namespace plan_rig;

namespace {

constexpr const char* kRowPlan =
    R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"pad"},
                {"name":"Drop","bars":32,"energy":5,"chords":"Am F","description":"break"}],
    "tracks":[{"name":"Drum kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Intro"]}],
    "lanes":[]},
    "price":{"units":5,"estimatedUsd":0.02},
    "steps":[{"id":"track:Drum kit","kind":"track","label":"Drum kit sound"}],"token":"tok"})";

synth::SongSession rowSession() {
    synth::SongSession session;
    juce::String error;
    EXPECT_TRUE(synth::songsteps::parsePlanReply(kRowPlan, session.reply, error)) << error;
    session.adoptPlan(session.reply, true);
    session.requestText = "dark drum and bass";
    return session;
}

// The card's inner box: what a row may fill.
juce::Rectangle<int> innerOf(juce::Component& card, int pad) { return card.getLocalBounds().reduced(pad); }

void expectOneRow(juce::Component& card, juce::Component& link, juce::Component* middle, juce::Component* primary,
                  const juce::String& label, int pad = 8) {
    SCOPED_TRACE(label.toStdString());
    EXPECT_TRUE(card.getLocalBounds().contains(link.getBounds()));
    EXPECT_EQ(link.getX(), innerOf(card, pad).getX()) << "the quiet link is at the far left";
    std::vector<juce::Component*> parts{&link};
    if (middle != nullptr)
        parts.push_back(middle);
    if (primary != nullptr)
        parts.push_back(primary);
    for (size_t i = 0; i < parts.size(); ++i) {
        EXPECT_TRUE(card.getLocalBounds().contains(parts[i]->getBounds())) << "part " << i << " inside the card";
        EXPECT_EQ(parts[i]->getY(), link.getY()) << "part " << i << " on the same row";
        EXPECT_EQ(parts[i]->getHeight(), link.getHeight());
        if (i > 0) {
            EXPECT_GT(parts[i]->getX(), parts[i - 1]->getX()) << "quiet to loud, left to right";
            EXPECT_FALSE(parts[i]->getBounds().intersects(parts[i - 1]->getBounds()))
                << "no overlap: " << parts[i - 1]->getBounds().toString() << " vs " << parts[i]->getBounds().toString()
                << " card " << card.getWidth();
        }
    }
    if (primary != nullptr)
        EXPECT_EQ(primary->getRight(), innerOf(card, pad).getRight()) << "the primary sits in the right corner";
}

} // namespace

TEST_F(AIChatComponentTest, EditPlanCardActionsShareOneRowAtNarrowAndWideChats) {
    for (const int chatWidth : {280, 340}) {
        for (const int variant : {0, 1, 2}) { // save enabled, save off, refused (both off)
            PlanRig rig;
            rig.chat->setSize(chatWidth, 700);
            rig.provider->answer = variant == 0 ? kPatchOnly : kPlan;
            if (variant == 2)
                rig.provider->answer = R"({"mode": "merge", "nodes": [], "connections": [],
                    "timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Theremin"}]})";
            rig.send("make something");
            rig.chat->setSize(chatWidth, 700);
            const juce::String label = "chat " + juce::String(chatWidth) + " variant " + juce::String(variant);
            const auto cards = rig.findTitled("Edit plan");
            const auto links = rig.findTitled("Show details");
            ASSERT_FALSE(cards.empty()) << label;
            ASSERT_FALSE(links.empty()) << label;
            auto* apply = variant == 2 ? findButtonTitled(rig, "Apply is off") : rig.applyButton();
            auto* save = findButtonTitled(rig, "Save patch as preset");
            ASSERT_NE(apply, nullptr) << label;
            ASSERT_NE(save, nullptr) << label;
            EXPECT_EQ(apply->isEnabled(), variant != 2) << label;
            EXPECT_EQ(save->isEnabled(), variant == 0) << label;
            expectOneRow(*cards.front(), *links.front(), save, apply, label);
        }
    }
}

TEST_F(AIChatComponentTest, EditPlanTabOrderIsDetailsThenSaveThenApply) {
    PlanRig rig;
    rig.provider->answer = kPatchOnly;
    rig.send("make me a simple oscillator patch");
    const auto names = synth::test::walkTabOrder(*rig.chat).names();
    const int details = names.indexOf("Show details");
    const int save = names.indexOf("Save patch as preset");
    const int apply = names.indexOf("Apply edit plan");
    EXPECT_GE(details, 0);
    EXPECT_LT(details, save);
    EXPECT_LT(save, apply);
    EXPECT_EQ(names.indexOf("This answer was helpful"), apply + 1) << "thumbs follow Apply";
    for (const auto* id : {"planHeaderText", "planPreviewText"})
        for (const auto& n : names)
            EXPECT_NE(n, juce::String(id));
}

TEST_F(AIChatComponentTest, EverySongCardKeepsItsQuietLinkLeftmostAndPrimaryRightmost) {
    for (const int width : {280, 340}) {
        auto session = rowSession();
        synth::SongPlanCard plan(session, {});
        plan.setSize(width, plan.getRequiredHeight(width));
        auto& cancel = plan.cancelLinkForTesting();
        juce::Component* build = nullptr;
        for (auto* c : plan.getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*>(c);
                b != nullptr && b->getButtonText().startsWith("Build song"))
                build = b;
        ASSERT_NE(build, nullptr);
        expectOneRow(plan, cancel, nullptr, build, "song plan " + juce::String(width), synth::SongCardBase::kPadding);
        EXPECT_EQ(build->findColour(juce::TextButton::buttonColourId), synth::theme::themeOf(plan).colors.accent)
            << "the primary is filled with the accent";

        auto running = rowSession();
        running.phase = synth::SongSession::Phase::building;
        running.buildStartMs = juce::Time::getMillisecondCounter();
        synth::BuildStepsCard card(running, {});
        card.setSize(width, card.getRequiredHeight(width));
        card.setSize(width, card.getRequiredHeight(width));
        auto& link = card.cancelButtonForTesting();
        EXPECT_EQ(link.getX(), synth::SongCardBase::kPadding) << "build card: Cancel is the far-left link";
        EXPECT_EQ(link.getHeight(), synth::ui::cardactions::kButtonHeight);
        EXPECT_TRUE(card.getLocalBounds().contains(link.getBounds()));
    }
}

// Every card that can be cancelled draws Cancel as the same outlined stop button, 24 px tall in the 28 px row, a Tab
// stop that comes before the primary; the tone reads on the panel in all four themes (the kind: action-drift).
TEST_F(AIChatComponentTest, CancelOnEverySongCardIsTheSameOutlinedStopButton) {
    auto session = rowSession();
    synth::SongPlanCard plan(session, {});
    plan.setSize(340, plan.getRequiredHeight(340));
    auto running = rowSession();
    running.phase = synth::SongSession::Phase::building;
    running.buildStartMs = juce::Time::getMillisecondCounter();
    synth::BuildStepsCard build(running, {});
    build.setSize(340, build.getRequiredHeight(340));
    build.setSize(340, build.getRequiredHeight(340));

    struct Entry {
        juce::Component* card;
        juce::Component* cancel;
        const char* name;
    };
    for (const auto& e : {Entry{&plan, &plan.cancelLinkForTesting(), "song plan"},
                          Entry{&build, &build.cancelButtonForTesting(), "build steps"}}) {
        SCOPED_TRACE(e.name);
        auto* stop = dynamic_cast<synth::ui::StopButton*>(e.cancel);
        ASSERT_NE(stop, nullptr) << "Cancel is a StopButton, not a text link";
        EXPECT_EQ(stop->getHeight(), synth::ui::cardactions::kButtonHeight);
        EXPECT_EQ(stop->getWidth(), stop->getIdealWidth());
        EXPECT_TRUE(stop->getWantsKeyboardFocus());
        const auto names = synth::test::walkTabOrder(*e.card).names();
        EXPECT_TRUE(names.contains(stop->getTitle())) << "Tab reaches Cancel";
        if (e.card == &plan) {
            int buildAt = -1;
            for (int i = 0; i < names.size(); ++i)
                if (names[i].startsWith("Build song"))
                    buildAt = i;
            ASSERT_GE(buildAt, 0);
            EXPECT_LT(names.indexOf(stop->getTitle()), buildAt) << "Cancel comes before the primary";
        }
    }
}

TEST_F(AIChatComponentTest, PlanCardTextIsSelectableCopiesAndIsNotATabStop) {
    PlanRig rig;
    rig.provider->answer = kPatchOnly;
    rig.send("make me a simple oscillator patch");
    juce::Component* card = rig.findTitled("Edit plan").front();
    for (const auto* id : {"planHeaderText", "planPreviewText"}) {
        synth::SelectableChatText* text = nullptr;
        for (auto* c : card->getChildren())
            if (c->getComponentID() == id)
                text = dynamic_cast<synth::SelectableChatText*>(c);
        ASSERT_NE(text, nullptr) << id;
        EXPECT_FALSE(text->getWantsKeyboardFocus()) << "not a Tab stop";
        text->selectAll();
        EXPECT_EQ(text->getHighlightedText(), text->getText()) << id << ": the whole text selects";
        if (clipboardRoundTrips()) { // a headless Linux runner has no system clipboard
            EXPECT_EQ(synth::test::copyAndRead(
                          [&] {
                              juce::SystemClipboard::copyTextToClipboard("");
                              text->keyPressed(juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0));
                          },
                          text->getText()),
                      text->getText())
                << id;
        }
        EXPECT_NE(synth::ui::neighbourStop(*card, text, +1), text);
        for (auto* stop : synth::ui::focusableDescendants(*card))
            EXPECT_NE(stop, text) << "skipped by Up/Down stepping";
    }
}

TEST_F(AIChatComponentTest, SelectableChatTextCountsOnlyKeyFocusAsKeyboardFocus) {
    synth::SelectableChatText text;
    EXPECT_FALSE(text.focusedByKeyboard());
    text.focusGained(juce::Component::focusChangedByMouseClick);
    EXPECT_FALSE(text.focusedByKeyboard()) << "a click to select is no reason for a ring";
    text.focusLost(juce::Component::focusChangedByMouseClick);
    text.focusGained(juce::Component::focusChangedByTabKey);
    EXPECT_TRUE(text.focusedByKeyboard());
    text.focusLost(juce::Component::focusChangedByTabKey);
    EXPECT_FALSE(text.focusedByKeyboard());
}

// Bug kind sibling-gap: every rating row sits on the same side, at the card content's right edge, with the same gap.
TEST_F(AIChatComponentTest, TheRatingRowIsRightAlignedOnTheSongCardAndTheEditPlanCard) {
    constexpr int kWidth = 340;
    auto session = rowSession();
    session.phase = synth::SongSession::Phase::built;
    synth::BuildStepsCard song(session, {});
    song.setSize(kWidth, song.getRequiredHeight(kWidth));
    auto& songUp = song.thumbForTesting(true);
    auto& songDown = song.thumbForTesting(false);
    EXPECT_EQ(songDown.getRight(), innerOf(song, synth::SongCardBase::kPadding).getRight());
    EXPECT_EQ(songUp.getY(), songDown.getY());
    EXPECT_EQ(songDown.getX() - songUp.getRight(), synth::ThumbButton::kGap);

    PlanRig rig;
    rig.chat->setSize(kWidth, 700);
    rig.provider->answer = kPatchOnly;
    rig.send("make something");
    rig.chat->setSize(kWidth, 700);
    auto* card = rig.findTitled("Edit plan").front();
    auto* up = rig.findTitled("This answer was helpful").front();
    auto* down = rig.findTitled("This answer missed the mark").front();
    EXPECT_EQ(down->getRight(), innerOf(*card, 8).getRight()) << "the edit-plan card agrees with the song card";
    EXPECT_EQ(up->getY(), down->getY());
    EXPECT_EQ(down->getX() - up->getRight(), synth::ThumbButton::kGap);
}

// Bug kind measured-font-not-drawn-font: a sweep over the AI panel's text buttons. Each label, in the font the app's
// look and feel draws it with, fits the area drawButtonText gives it, so drawFittedText never squashes it.
namespace {

using synth::theme::AppLookAndFeel;

int sweep(juce::Component& root, AppLookAndFeel& lf, const juce::String& where) {
    int checked = 0;
    for (auto* child : root.getChildren()) {
        if (!child->isVisible())
            continue;
        if (auto* button = dynamic_cast<juce::TextButton*>(child);
            button != nullptr && button->getButtonText().isNotEmpty() && !button->getBounds().isEmpty()) {
            const auto font = lf.getTextButtonFont(*button, button->getHeight());
            int room = AppLookAndFeel::textButtonLabelArea(*button).getWidth();
            if (auto* glyph = dynamic_cast<synth::GlyphTextButton*>(button); glyph != nullptr && glyph->getGlyph())
                room = button->getWidth() - 8 - glyph->glyphWidth();
            EXPECT_LE(juce::GlyphArrangement::getStringWidth(font, button->getButtonText()), (float)room)
                << where << ": \"" << button->getButtonText() << "\" in a " << button->getWidth() << " px button";
            ++checked;
        }
        checked += sweep(*child, lf, where);
    }
    return checked;
}

struct ScopedAppLook {
    ScopedAppLook() { juce::LookAndFeel::setDefaultLookAndFeel(&lf); }
    ~ScopedAppLook() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
    AppLookAndFeel lf;
};

TEST_F(AIChatComponentTest, TheHiddenModelPickerIsNoKeyboardStopOnTheHostedService) {
    PlanRig rig(/*hosted=*/true);
    int stops = 0;
    for (auto* c : synth::ui::focusableDescendants(*rig.chat)) {
        ++stops;
        EXPECT_NE(c->getTitle(), "AI model");
    }
    EXPECT_GT(stops, 0) << "the panel has keyboard stops to walk";
}

} // namespace

TEST(AIChatButtonTextFit, FollowUpChipsDrawTheirTextUnsquashed) {
    ScopedAppLook look;
    synth::FollowUpRow row;
    row.showChips(1, {"Make it darker", "Change the key", "Why did you pick this tempo?"});
    for (const int width : {240, 380}) {
        row.setSize(width, row.heightFor(width));
        EXPECT_GE(sweep(row, look.lf, "follow-ups " + juce::String(width)), 3);
        for (int i = 0; i < row.chipCount(); ++i) {
            auto& chip = row.chip(i);
            const auto font = look.lf.getTextButtonFont(chip, chip.getHeight());
            const float text = juce::GlyphArrangement::getStringWidth(font, chip.getButtonText());
            if (chip.getWidth() < width)
                EXPECT_GE((float)chip.getWidth() - text, 23.0f) << "about 12 px at each side";
            EXPECT_FALSE(chip.findColour(juce::TextButton::buttonColourId).isTransparent()) << "chips are filled";
        }
    }
}

TEST(AIChatButtonTextFit, EveryTextButtonOnTheCardsFitsAtTheNarrowestChat) {
    ScopedAppLook look;
    for (const int chatWidth : {280, 340}) {
        const auto at = " at " + juce::String(chatWidth);
        {
            plan_rig::PlanRig rig;
            rig.provider->answer = plan_rig::kPatchOnly;
            rig.chat->setSize(chatWidth, 700);
            rig.send("make me a simple oscillator patch");
            rig.chat->setSize(chatWidth, 700);
            EXPECT_GT(sweep(*rig.chat, look.lf, "edit plan" + at), 0);
        }
        for (const char* phase : {"plan", "building", "built"}) {
            song_chat_rig::SongRig rig("AIChatButtonTextFit");
            rig.chat->setSize(chatWidth, 700);
            ASSERT_TRUE(rig.chat->showSongCardForTesting(song_chat_rig::kPlanData, phase, 3, 1, {}, {}));
            rig.chat->setSize(chatWidth, 700);
            EXPECT_GT(sweep(*rig.chat, look.lf, juce::String("song ") + phase + at), 0);
        }
    }
}

// A filled chip's border stands off the chat's background in every built-in theme (WCAG 1.4.11, 3:1).
TEST(AIChatFollowUpChips, TheBorderStandsOffTheChatBackgroundInEveryTheme) {
    synth::theme::ThemeManager themes;
    themes.initialise(nullptr);
    int builtIns = 0;
    for (const auto& theme : themes.getThemes()) {
        if (theme.isUserTheme)
            continue;
        ++builtIns;
        ScopedAppLook look;
        look.lf.applyTheme(theme);
        synth::FollowUpRow row;
        row.showChips(1, {"Make it darker"});
        row.setSize(300, row.heightFor(300));
        auto& chip = row.chip(0);
        ASSERT_TRUE(chip.isColourSpecified(juce::ComboBox::outlineColourId)) << theme.name;
        const auto border = chip.findColour(juce::ComboBox::outlineColourId);
        EXPECT_GE(synth::theme::contrastBetween(border, theme.colors.bg0), 3.0) << theme.name;

        // And it is what gets painted: the middle of the top edge is that colour, not the theme's hairline.
        const auto image = chip.createComponentSnapshot(chip.getLocalBounds(), false, 1.0f);
        const auto edge = image.getPixelAt(chip.getWidth() / 2, 0);
        EXPECT_GE(synth::theme::contrastBetween(edge.withAlpha(1.0f), theme.colors.bg0), 2.0) << theme.name;
    }
    EXPECT_GE(builtIns, 4);
}

// The hide button has one fixed place: the right end of the "Suggested follow-ups" header, whatever the chips do.
TEST(AIChatFollowUpChips, TheHideButtonSitsAtTheRightEndOfTheHeaderWhateverTheChipsDo) {
    ScopedAppLook look;
    for (const int width : {240, 380}) {
        juce::Rectangle<int> firstHide;
        for (const int count : {1, 2, 3}) {
            synth::FollowUpRow row;
            std::vector<juce::String> texts{"Make it darker", "Change the key", "Why did you pick this tempo?"};
            texts.resize((size_t)count);
            row.showChips(1, texts);
            row.setSize(width, row.heightFor(width));
            const auto where = juce::String(width) + " px, " + juce::String(count) + " chips";
            EXPECT_EQ(row.header().getText(), "Suggested follow-ups") << where;
            EXPECT_EQ(row.hideButton().getRight(), width) << where;
            EXPECT_EQ(row.hideButton().getY(), 0) << where;
            EXPECT_EQ(row.header().getY(), 0) << where;
            EXPECT_LE(row.header().getRight(), row.hideButton().getX())
                << where << ": the label never runs under the X";
            for (int i = 0; i < row.chipCount(); ++i)
                EXPECT_GE(row.chip(i).getY(), row.hideButton().getBottom()) << where << ": chips sit below the header";
            if (firstHide.isEmpty())
                firstHide = row.hideButton().getBounds();
            EXPECT_EQ(row.hideButton().getBounds(), firstHide) << where << ": the X does not follow the chips";
        }
    }
}

// The header's text and the X are centred on the same line, so neither reads higher than the other.
TEST(AIChatFollowUpChips, TheHeaderLabelAndTheHideButtonShareOneCentreLine) {
    ScopedAppLook look;
    synth::FollowUpRow row;
    row.showChips(1, {"Make it darker"});
    row.setSize(300, row.heightFor(300));
    EXPECT_EQ(row.header().getBounds().getCentreY(), row.hideButton().getBounds().getCentreY());
    EXPECT_TRUE(row.header().getJustificationType().testFlags(juce::Justification::verticallyCentred));
}

// Once hidden, the header goes with the chips: only the note and its link remain.
TEST(AIChatFollowUpChips, TheHiddenNoteHasNoHeaderLine) {
    ScopedAppLook look;
    synth::FollowUpRow row;
    row.showChips(1, {"Make it darker"});
    row.setSize(300, row.heightFor(300));
    const int withChips = row.heightFor(300);
    row.showNote();
    EXPECT_LT(row.heightFor(300), withChips);
    EXPECT_EQ(row.heightFor(300), synth::ui::cardactions::kButtonHeight) << "the note is one line";
}

// Every adjusted item is named: under the rows up to three, above that the first two and a count, and Show details
// lists them all. A count with no way to read it is never shown.
TEST_F(AIChatComponentTest, ARepairedPlanNamesEveryAdjustedItemUnderTheRowsOrInShowDetails) {
    for (const int bad : {2, 5}) {
        PlanRig rig;
        // Every note reads differently, so no line can stand for another: a setting the Filter lacks and a lane that
        // names its module twice are skipped; past three, the rest are the app's repairs.
        juce::String lanes = R"(,{"op": "writeLane", "nodeId": 7002, "paramId": "wobble",
                                  "points": [{"beat": 0, "value": 1}]},
                                 {"op": "writeLane", "nodeId": 7002, "nodeUuid": "x", "paramId": "cutoff",
                                  "points": [{"beat": 0, "value": 500}]})";
        if (bad > 3) // a sweep aimed at a module the answer never made is moved to the new track's Filter
            lanes
                << R"(,{"op": "writeLane", "nodeId": 4242, "paramId": "cutoff", "points": [{"beat": 0, "value": 500}]})";
        // "replace" next to a new track and a stray module id are two more repairs.
        const juce::String mode = bad > 3 ? "replace" : "merge", stray = bad > 3 ? R"("nodeId": 9, )" : "";
        rig.provider->answer = R"({"nodes": [], "connections": [], "mode": ")" + mode + R"(", "timelineOps": [
                {"op": "addInstrumentTrack", )" +
                               stray + R"("name": "Bass", "instrument": "Oscillator",
                 "inserts": [{"type": "Filter", "id": 7002}]},
                {"op": "placeClips", "track": "Bass", "clips": [{"startBeat": 0, "lengthBeats": 4, "notes": [
                    {"startBeat": 0, "lengthBeats": 1, "pitch": 36, "velocity": 100}]}]})" +
                               lanes + "]}";
        rig.send("a bass track");

        const auto found = rig.findTitled("Parts of this plan that were left out or adjusted");
        ASSERT_EQ(found.size(), 1u);
        auto* label = dynamic_cast<synth::SelectableChatText*>(found.front());
        ASSERT_NE(label, nullptr);
        const auto notes = juce::StringArray::fromLines(label->getDescription());
        ASSERT_EQ(notes.size(), bad) << label->getDescription();
        auto distinct = notes;
        distinct.removeDuplicates(false);
        ASSERT_EQ(distinct.size(), bad) << label->getDescription();
        for (int i = 0; i < (bad <= 3 ? bad : 2); ++i)
            EXPECT_TRUE(label->getText().contains("- " + notes[i])) << label->getText();
        EXPECT_EQ(label->getText().contains("more in Show details"), bad > 3) << label->getText();

        const auto toggles = rig.findTitled("Show details");
        ASSERT_EQ(toggles.size(), 1u);
        dynamic_cast<juce::Button*>(toggles.front())->onClick();
        juce::String details;
        std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
            if (auto* editor = dynamic_cast<juce::TextEditor*>(&c);
                editor != nullptr && editor != label && editor->getText().startsWith("- "))
                details = editor->getText();
            for (auto* child : c.getChildren())
                walk(*child);
        };
        walk(*rig.chat);
        for (const auto& note : notes)
            EXPECT_TRUE(details.contains(note)) << details;
    }
}
