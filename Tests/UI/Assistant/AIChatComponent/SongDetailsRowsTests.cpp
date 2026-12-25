// The built song card's Details rows: your melody and the track that plays it, each part in its track's colour, and a
// Show clip button that exists only while the melody's clip is in the project (bug kind hidden-target-no-hint).
#include "SongChatRig.h"
#include "UI/Timeline/TrackColour.h"

using namespace synth;

namespace {

// A plan whose "Lead" track plays the melody "Hum melody", the shape a server that built around it answers with.
const char* kMelodyPlan =
    R"({"plan":{"title":"Around the hum","bpm":120,"key":"A minor","special":"",
    "melody":{"track":"Lead","name":"Hum melody","bars":4,"notes":"0:1:69:100 1:1:72:90","bpm":120},
    "sections":[{"name":"Verse","bars":16,"energy":2,"chords":"Am F","description":"pad and bass"}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"punchy","sections":["Verse"]},
              {"name":"Lead","role":"lead","instrument":"Oscillator","sound":"bright","sections":["Verse"]}],"lanes":[]},
    "price":{"units":5,"estimatedUsd":0.02},"steps":[{"id":"sections","kind":"sections","label":"Laying out"}],"token":"tok"})";

void mouseClick(juce::Component& comp) {
    const auto pos = comp.getLocalBounds().getCentre().toFloat();
    auto event = [&] {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys(), 1.0f,
                                0.0f, 0.0f, 0.0f, 0.0f, &comp, &comp, juce::Time::getCurrentTime(), pos,
                                juce::Time::getCurrentTime(), 1, false);
    };
    comp.mouseEnter(event());
    comp.mouseDown(event());
    comp.mouseUp(event());
}

// A rig whose project holds the melody clip on a "Lead" track (coloured palette 4) and the built song's "Kit" track.
struct MelodyRig : song_chat_rig::SongRig {
    MelodyRig()
        : SongRig("SongDetailsRowsTest") {
        const auto lead = doc.addTrack(TrackKind::Midi, "Lead");
        doc.setTrackColour(lead, ui::trackPaletteColour(4).getARGB());
        clip = doc.addClip(lead, 0.0, 16.0, "Hum melody");
        const auto kit = doc.addTrack(TrackKind::Midi, "Kit");
        doc.setTrackColour(kit, ui::trackPaletteColour(1).getARGB());
    }

    BuildStepsCard* show(std::int64_t melodyClip) {
        EXPECT_TRUE(chat->showSongCardForTesting(kMelodyPlan, "built", 3, 3, "Hum melody", {}, melodyClip));
        auto* card = buildCard();
        EXPECT_NE(card, nullptr);
        if (card == nullptr)
            return nullptr;
        card->toggleDetailsForTesting();
        card->setSize(400, card->getRequiredHeight(400));
        return card;
    }

    ClipId clip;
};

} // namespace

TEST(SongDetailsRows, TheCardNamesYourMelodyAndTheTrackThatPlaysItAndEachPartTakesItsTrackColour) {
    MelodyRig rig;
    auto* card = rig.show(rig.clip.value);
    ASSERT_NE(card, nullptr);
    auto& rows = card->detailsRowsForTesting();
    const auto text = rows.plainText();
    EXPECT_TRUE(text.contains("Your request: A song for the card"));
    EXPECT_TRUE(text.contains("Your melody \"Hum melody\" plays on Lead"));
    EXPECT_EQ(rows.partRowCount(), 2);
    EXPECT_EQ(rows.partColour("Lead"), ui::trackPaletteColour(4)) << "the colour the track has in the project";
    EXPECT_EQ(rows.partColour("Kit"), ui::trackPaletteColour(1));

    rig.doc.setTrackColour(rig.doc.getTracks()[0].id, ui::trackPaletteColour(6).getARGB());
    EXPECT_EQ(rows.partColour("Lead"), ui::trackPaletteColour(6)) << "a recolour shows at the next paint";
}

TEST(SongDetailsRows, ShowClipIsOfferedForAClipThatIsThereAndAClickHandsItsIdToTheHost) {
    MelodyRig rig;
    std::vector<ClipId> shown;
    rig.chat->onShowMelodyClip = [&](ClipId id) { shown.push_back(id); };
    auto* card = rig.show(rig.clip.value);
    ASSERT_NE(card, nullptr);
    auto& button = card->detailsRowsForTesting().showClipButton();
    ASSERT_TRUE(button.isVisible());
    EXPECT_EQ(button.getComponentID(), juce::String("songCardShowMelodyClip"));
    EXPECT_EQ(button.getTitle(), juce::String("Show your melody clip"));
    EXPECT_TRUE(button.getTooltip().isNotEmpty());
    EXPECT_TRUE(button.getWantsKeyboardFocus());
    ASSERT_FALSE(button.getBounds().isEmpty());

    mouseClick(button);
    ASSERT_EQ(shown.size(), 1u) << "a real click reaches the host";
    EXPECT_EQ(shown[0], rig.clip);
}

TEST(SongDetailsRows, ADeletedMelodyClipIsNotClaimedAndHasNoShowClip) {
    MelodyRig rig;
    ASSERT_TRUE(rig.doc.removeClip(rig.clip));
    auto* card = rig.show(rig.clip.value);
    ASSERT_NE(card, nullptr);
    auto& rows = card->detailsRowsForTesting();
    EXPECT_FALSE(rows.showClipButton().isVisible());
    EXPECT_TRUE(rows.plainText().contains("Your melody \"Hum melody\" is not in this project"));
    EXPECT_FALSE(rows.plainText().contains("still on the timeline"));
    EXPECT_FALSE(rows.plainText().contains("still in the project"));
}

TEST(SongDetailsRows, AClipDeletedAfterTheCardWasDrawnTurnsTheRowIntoNotInThisProject) {
    MelodyRig rig;
    int shown = 0;
    rig.chat->onShowMelodyClip = [&](ClipId) { ++shown; };
    auto* card = rig.show(rig.clip.value);
    ASSERT_NE(card, nullptr);
    ASSERT_TRUE(rig.doc.removeClip(rig.clip));
    mouseClick(card->detailsRowsForTesting().showClipButton());
    EXPECT_EQ(shown, 0) << "the host is not asked to show a clip that is gone";
    EXPECT_TRUE(card->detailsRowsForTesting().plainText().contains("is not in this project"));
    EXPECT_FALSE(card->detailsRowsForTesting().showClipButton().isVisible());
}

TEST(SongDetailsRows, ASongWithNoGivenMelodyHasNoMelodyRow) {
    MelodyRig rig;
    ASSERT_TRUE(rig.chat->showSongCardForTesting(song_chat_rig::kPlanData, "built", 3, 3, {}, {}));
    auto* card = rig.buildCard();
    ASSERT_NE(card, nullptr);
    card->toggleDetailsForTesting();
    EXPECT_FALSE(card->detailsRowsForTesting().plainText().contains("Your melody"));
    EXPECT_FALSE(card->detailsRowsForTesting().showClipButton().isVisible());
}

TEST(SongDetailsRows, TheRowsCopyAsPlainTextWithCommandC) {
    MelodyRig rig;
    auto* card = rig.show(rig.clip.value);
    ASSERT_NE(card, nullptr);
    auto& rows = card->detailsRowsForTesting();
    juce::String copied = "before";
    rows.setCopySinkForTesting([&copied](const juce::String& text) { copied = text; });
    EXPECT_TRUE(rows.keyPressed(juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0)));
    EXPECT_EQ(copied, rows.plainText());
    EXPECT_EQ(rows.getDescription(), rows.plainText()) << "a screen reader reads the same text";
    EXPECT_TRUE(rows.getWantsKeyboardFocus());
}
