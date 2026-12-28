// Concern: Fix clip in the clip lanes: the clip menu's rows, several clips fixed in one step with what was skipped,
// Back to original take, and the tip shown at a clip.
#include "../../../Timeline/MessyHum.h"
#include "TimelineClipLaneTestFixture.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFixes.h"

namespace {

class MenuLane : public TimelineClipLaneArea {
public:
    using TimelineClipLaneArea::TimelineClipLaneArea;
    std::vector<juce::PopupMenu::Item> itemsFor(ClipId id) {
        std::vector<juce::PopupMenu::Item> out;
        auto menu = buildClipContextMenu(id, {0, 0});
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            out.push_back(it.getItem());
        return out;
    }
};

struct Rig {
    TimelineDoc doc;
    TimelineViewState state;
    ClipSelectionModel selection;
    AppUndoManager undo;
    synth::TransportService transport;
    MenuLane lane{state, selection};
    synth::TrackId hums = doc.addTrack(TrackKind::Midi, "Hums");
    synth::TrackId drums = doc.addTrack(TrackKind::Midi, "Kit");
    ClipId first = synth::test::addHummedClip(doc, hums, synth::test::messyHum(), 0.0);
    ClipId second = synth::test::addHummedClip(doc, hums, synth::test::messyHum(), 8.0);
    ClipId kit = doc.addClip(drums, 0.0, 4.0, "Beat");
    juce::StringArray messages;

    Rig() {
        transport.setSongKey(synth::test::kAMinor);
        doc.addNote(kit, makeNote(0.1, 36));
        lane.setTimelineDoc(&doc);
        lane.setUndoManager(&undo);
        lane.setTransport(&transport);
        lane.setSize(1200, 400);
        auto& fixes = lane.clipFixes();
        fixes.isDrumClip = [this](ClipId id) { return doc.getTrackForClip(id)->id == drums; };
        fixes.onMessage = [this](const juce::String& text) { messages.add(text); };
    }
    std::optional<juce::PopupMenu::Item> item(ClipId id, const juce::String& text) {
        for (const auto& item : lane.itemsFor(id))
            if (item.text == text)
                return item;
        return std::nullopt;
    }
    std::vector<int> pitches(ClipId id) const {
        std::vector<int> out;
        for (const auto& note : doc.getClip(id)->notes)
            out.push_back(note.pitch);
        return out;
    }
};

} // namespace

TEST(ClipFixMenu, OneMidiClipOffersFixClipAndTheHostOpensIt) {
    Rig t;
    ClipId opened;
    t.lane.clipFixes().onFixClip = [&](ClipId id) { opened = id; };
    const auto item = t.item(t.first, "Fix clip");
    ASSERT_TRUE(item.has_value());
    EXPECT_TRUE(item->isEnabled);
    item->action();
    EXPECT_EQ(opened, t.first);
    EXPECT_FALSE(t.item(t.kit, "Fix clip")->isEnabled) << "drum hits have no pitch or timing to fix";
    EXPECT_FALSE(t.item(t.first, "Back to original take")->isEnabled) << "it is the original";
}

TEST(ClipFixMenu, AnAudioClipHasNeitherItem) {
    Rig t;
    const auto track = t.doc.addTrack(TrackKind::Audio, "Hum");
    const auto audio = t.doc.addClip(track, 0.0, 4.0, "Take");
    t.doc.setClipAsset(audio, "Audio/hum.wav", 0.0);
    EXPECT_FALSE(t.item(audio, "Fix clip").has_value());
    EXPECT_FALSE(t.item(audio, "Back to original take").has_value());
}

TEST(ClipFixMenu, SeveralClipsAreFixedInOneStepAndTheRestIsSaid) {
    Rig t;
    t.selection.setSelection({t.first, t.second, t.kit});
    const auto menu = t.item(t.first, "Fix 3 clips");
    ASSERT_TRUE(menu.has_value());
    ASSERT_NE(menu->subMenu, nullptr);
    juce::StringArray rows;
    std::function<void()> all;
    for (juce::PopupMenu::MenuItemIterator it(*menu->subMenu); it.next();)
        if (!it.getItem().isSeparator) {
            rows.add(it.getItem().text);
            all = it.getItem().action;
        }
    EXPECT_EQ(rows,
              (juce::StringArray{"Clean up short notes", "Fix octave jumps", "Quantise", "All fixes, and fit to key"}));
    const auto sung = t.pitches(t.first);
    all();
    EXPECT_EQ(t.messages, juce::StringArray{"Fixed 2 clips. Skipped 1 drum clip."});
    for (const auto id : {t.first, t.second}) {
        EXPECT_EQ(t.doc.getClip(id)->notes.size(), 9u);
        for (const auto& note : t.doc.getClip(id)->notes) {
            EXPECT_TRUE(synth::test::kAMinor.contains(note.pitch));
            EXPECT_NEAR(note.startBeat * 2.0, std::round(note.startBeat * 2.0), 1.0e-9);
        }
    }
    EXPECT_DOUBLE_EQ(t.doc.getClip(t.kit)->notes[0].startBeat, 0.1);
    t.undo.undo();
    EXPECT_EQ(t.pitches(t.first), sung);
    EXPECT_EQ(t.pitches(t.second), sung);
    EXPECT_FALSE(t.undo.canUndo()) << "one step for all of them";
}

TEST(ClipFixMenu, LinkedClipsChangeTogetherAndBothCount) {
    Rig t;
    const auto linked = t.doc.duplicateClipLinked(t.first);
    t.lane.clipFixes().fixClips({t.first, linked}, synth::clipfix::kCleanUp);
    EXPECT_EQ(t.messages, juce::StringArray{"Fixed 2 clips."});
    EXPECT_EQ(t.doc.getClip(t.first)->notes.size(), 9u);
    EXPECT_EQ(t.pitches(linked), t.pitches(t.first));
}

TEST(ClipFixMenu, EachClipUsesItsOwnKeyAndNoKeyKeepsThePitches) {
    Rig t;
    const synth::MusicalScale dMajor{2, 0xAB5};
    t.doc.setClipScale(t.second, dMajor, false);
    t.lane.clipFixes().fixClips({t.first, t.second}, synth::clipfix::kAll);
    for (const int pitch : t.pitches(t.second))
        EXPECT_TRUE(dMajor.contains(pitch)) << pitch;
    t.undo.undo();
    t.transport.setSongKey(std::nullopt);
    t.lane.clipFixes().fixClips({t.first}, synth::clipfix::kAll);
    const auto kept = t.pitches(t.first);
    EXPECT_NE(std::find(kept.begin(), kept.end(), 58), kept.end()) << "the B flat stays without a key";
}

TEST(ClipFixMenu, NothingToFixIsSaidAndMakesNoStep) {
    Rig t;
    t.lane.clipFixes().fixClips({t.first}, synth::clipfix::kCleanUp);
    t.undo.clearUndoHistory();
    t.messages.clear();
    t.lane.clipFixes().fixClips({t.first}, synth::clipfix::kCleanUp);
    EXPECT_EQ(t.messages, juce::StringArray{"Nothing to fix."});
    EXPECT_FALSE(t.undo.canUndo());
}

TEST(ClipFixMenu, BackToOriginalTakeIsOneStep) {
    Rig t;
    const auto sung = t.pitches(t.first);
    t.lane.clipFixes().fixClips({t.first}, synth::clipfix::kAll);
    const auto item = t.item(t.first, "Back to original take");
    ASSERT_TRUE(item->isEnabled);
    item->action();
    EXPECT_EQ(t.pitches(t.first), sung);
    t.undo.undo();
    EXPECT_NE(t.pitches(t.first), sung);
}

TEST(ClipFixMenu, ATipSitsAtItsClipAndGoesWhenTheClipIsOpened) {
    Rig t;
    auto& fixes = t.lane.clipFixes();
    ASSERT_TRUE(fixes.sayAt(t.first, "Melody is ready. Double-click to fix it."));
    EXPECT_EQ(fixes.tipText(), "Melody is ready. Double-click to fix it.");
    fixes.setWaiting(t.first, true);
    EXPECT_FALSE(fixes.takeWaiting(t.second).has_value());
    EXPECT_TRUE(fixes.tipText().isNotEmpty());
    EXPECT_EQ(fixes.takeWaiting(t.first), std::optional<bool>(true));
    EXPECT_TRUE(fixes.tipText().isEmpty());
    EXPECT_FALSE(fixes.takeWaiting(t.first).has_value()) << "lights once, then the clip opens as any other";
    t.state.firstVisibleBeat = 500.0;
    EXPECT_FALSE(fixes.sayAt(t.first, "Out of view")) << "the caller says it elsewhere";
}
