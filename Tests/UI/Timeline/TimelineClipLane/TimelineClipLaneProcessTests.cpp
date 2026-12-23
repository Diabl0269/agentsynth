// TimelineClipLaneProcessTests.cpp -- Reverse and Normalize on the clip lanes: the two items in an audio clip's menu
// (opened by a real right-click), their keys (rebindable), what each hands the host, and the waveform that fades from
// its old shape to the new one instead of popping. The audio work itself is ClipReverseNormalizeTests.cpp.
#include "TimelineClipLaneTestFixture.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"

using synth::TrackId;

namespace {

class MenuLane : public TimelineClipLaneArea {
public:
    using TimelineClipLaneArea::TimelineClipLaneArea;
    std::vector<juce::PopupMenu::Item> clipMenu;

protected:
    void showClipContextMenu(synth::ClipId id, juce::Point<int> pos) override {
        clipMenu.clear();
        auto menu = buildClipContextMenu(id, pos);
        juce::PopupMenu::MenuItemIterator it(menu);
        while (it.next())
            clipMenu.push_back(it.getItem());
    }
};

struct Fixture {
    TimelineDoc doc;
    TimelineViewState state;
    ClipSelectionModel selection;
    AppUndoManager undo;
    MenuLane lane{state, selection};
    TrackId audio, midi;
    synth::ClipId audioClip, midiClip;
    std::vector<std::vector<synth::ClipId>> reversed, normalized;

    Fixture() {
        state.pixelsPerBeat = 40.0;
        lane.setTimelineDoc(&doc);
        lane.setUndoManager(&undo);
        lane.setSize(1200, 400);
        audio = doc.addTrack(TrackKind::Audio, "Audio 1");
        midi = doc.addTrack(TrackKind::Midi, "Keys");
        audioClip = doc.addClip(audio, 0.0, 4.0, "Hit");
        doc.setClipAsset(audioClip, "Audio/hit.wav", 0.0);
        midiClip = doc.addClip(midi, 0.0, 4.0, "Notes");
        lane.clipProcess().onReverse = [this](std::vector<synth::ClipId> ids) { reversed.push_back(ids); };
        lane.clipProcess().onNormalize = [this](std::vector<synth::ClipId> ids) { normalized.push_back(ids); };
    }
    juce::Point<float> at(double beat, int row) const {
        return {(float)state.beatToX(beat), (float)(row * lane.getRowHeight() + lane.getRowHeight() / 2)};
    }
};

const juce::PopupMenu::Item* find(const std::vector<juce::PopupMenu::Item>& items, const juce::String& text) {
    for (const auto& item : items)
        if (item.text == text)
            return &item;
    return nullptr;
}

} // namespace

TEST(TimelineClipLaneProcessTest, AnAudioClipsMenuOffersReverseAndNormalizeWithTheirKeys) {
    Fixture f;
    f.lane.mouseDown(rightClick(f.lane, f.at(1.0, 0)));
    const auto* reverse = find(f.lane.clipMenu, "Reverse");
    const auto* normalize = find(f.lane.clipMenu, "Normalize");
    ASSERT_NE(reverse, nullptr);
    ASSERT_NE(normalize, nullptr);
    EXPECT_TRUE(reverse->isEnabled);
    EXPECT_TRUE(reverse->shortcutKeyDescription.isNotEmpty());
    EXPECT_TRUE(normalize->shortcutKeyDescription.isNotEmpty());

    reverse->action();
    normalize->action();
    ASSERT_EQ(f.reversed.size(), 1u);
    ASSERT_EQ(f.normalized.size(), 1u);
    EXPECT_EQ(f.reversed[0], std::vector<synth::ClipId>{f.audioClip});
    EXPECT_EQ(f.normalized[0], std::vector<synth::ClipId>{f.audioClip});
}

TEST(TimelineClipLaneProcessTest, AMidiClipsMenuHasNeitherItem) {
    Fixture f;
    f.lane.mouseDown(rightClick(f.lane, f.at(1.0, 1)));
    EXPECT_EQ(find(f.lane.clipMenu, "Reverse"), nullptr);
    EXPECT_EQ(find(f.lane.clipMenu, "Normalize"), nullptr);
}

TEST(TimelineClipLaneProcessTest, ASelectionOfSeveralClipsHandsOverTheAudioOnesOnly) {
    Fixture f;
    const auto second = f.doc.addClip(f.audio, 8.0, 2.0, "Hit 2");
    f.doc.setClipAsset(second, "Audio/hit2.wav", 0.0);
    f.selection.setSelection({f.audioClip, second, f.midiClip});
    f.lane.mouseDown(rightClick(f.lane, f.at(1.0, 0)));
    find(f.lane.clipMenu, "Normalize")->action();
    ASSERT_EQ(f.normalized.size(), 1u);
    EXPECT_EQ(f.normalized[0], (std::vector<synth::ClipId>{f.audioClip, second})) << "the MIDI clip is left out";
}

TEST(TimelineClipLaneProcessTest, TheKeysActOnTheSelectedAudioClipsAndCanBeRebound) {
    Fixture f;
    ShortcutManager manager;
    f.lane.setShortcutManager(&manager);
    const auto reverseKey = manager.getBinding("timelineClipReverse");
    const auto normalizeKey = manager.getBinding("timelineClipNormalize");
    ASSERT_TRUE(reverseKey.isValid());
    ASSERT_TRUE(normalizeKey.isValid());
    EXPECT_EQ(ShortcutManager::getCategory("timelineClipReverse"), ShortcutCategory::Timeline);
    EXPECT_TRUE(ShortcutManager::getActionDescription("timelineClipNormalize").isNotEmpty());

    EXPECT_FALSE(f.lane.keyPressed(reverseKey)) << "nothing selected: the key falls through";
    f.selection.setSelection({f.midiClip});
    EXPECT_FALSE(f.lane.keyPressed(reverseKey)) << "only a MIDI clip selected: falls through";
    f.selection.setSelection({f.audioClip});
    EXPECT_TRUE(f.lane.keyPressed(reverseKey));
    EXPECT_TRUE(f.lane.keyPressed(normalizeKey));
    EXPECT_EQ(f.reversed.size(), 1u);
    EXPECT_EQ(f.normalized.size(), 1u);

    const juce::KeyPress rebound('k', juce::ModifierKeys::altModifier, 0);
    manager.setBinding("timelineClipReverse", rebound);
    EXPECT_FALSE(f.lane.keyPressed(reverseKey));
    EXPECT_TRUE(f.lane.keyPressed(rebound));
    EXPECT_EQ(f.reversed.size(), 2u);
}

TEST(TimelineClipLaneProcessTest, WithoutAHostNothingIsOffered) {
    Fixture f;
    f.selection.setSelection({f.audioClip});
    f.lane.clipProcess().onReverse = nullptr;
    f.lane.clipProcess().onNormalize = nullptr;
    f.lane.mouseDown(rightClick(f.lane, f.at(1.0, 0)));
    EXPECT_EQ(find(f.lane.clipMenu, "Reverse"), nullptr) << "no host, no items";
    EXPECT_FALSE(f.lane.clipProcess().reverseSelected());
    EXPECT_FALSE(f.lane.clipProcess().normalizeSelected());
}

namespace {

// A morph over a bare component: nothing animates off screen unless asked, so the tests ask.
struct MorphFixture {
    MorphFixture() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
    ~MorphFixture() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(false); }
    juce::Component owner;
    synth::ui::WaveformMorph morph{owner};
    TimelineDoc doc;
    synth::ClipId clip;

    MorphFixture(const MorphFixture&) = delete;
    void setUp() {
        const auto track = doc.addTrack(TrackKind::Audio, "Audio 1");
        clip = doc.addClip(track, 0.0, 4.0, "Hit");
        doc.setClipAsset(clip, "Audio/hit.wav", 0.0);
        morph.notePainted(*doc.getClip(clip), 0.0);
    }
};

} // namespace

TEST(WaveformMorphTest, AGainChangeFadesTheOldWaveformOutAndThenSettles) {
    MorphFixture f;
    f.setUp();
    f.doc.setClipGainDb(f.clip, 6.0);
    f.morph.sync(f.doc);
    ASSERT_NE(f.morph.from(f.clip), nullptr);
    EXPECT_DOUBLE_EQ(f.morph.from(f.clip)->gainDb, 0.0) << "it fades out of the gain it was drawn at";
    EXPECT_FLOAT_EQ(f.morph.oldAmount(), 1.0f) << "the first frame is still the old picture: no pop";

    synth::ui::FadeAmount::stepAllForTest(0.5f);
    EXPECT_GT(f.morph.oldAmount(), 0.0f);
    EXPECT_LT(f.morph.oldAmount(), 1.0f);
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_EQ(f.morph.from(f.clip), nullptr);
    EXPECT_FLOAT_EQ(f.morph.oldAmount(), 0.0f);
}

TEST(WaveformMorphTest, AnotherAudioFileMorphsToo) {
    MorphFixture f;
    f.setUp();
    f.doc.setClipAsset(f.clip, "Audio/hit-reversed.wav", 0.0);
    f.morph.sync(f.doc);
    ASSERT_NE(f.morph.from(f.clip), nullptr);
    EXPECT_EQ(f.morph.from(f.clip)->assetRef, juce::String("Audio/hit.wav"));
}

TEST(WaveformMorphTest, ACommittedGainDragChangesNothingVisible) {
    MorphFixture f;
    f.setUp();
    // The drag drew the clip at +6 dB (its preview) before the commit wrote the same value to the document.
    f.morph.notePainted(*f.doc.getClip(f.clip), 6.0);
    f.doc.setClipGainDb(f.clip, 6.0);
    f.morph.sync(f.doc);
    EXPECT_EQ(f.morph.from(f.clip), nullptr);
    EXPECT_FALSE(f.morph.isMorphing());
}

TEST(WaveformMorphTest, WithAnimationsOffTheNewWaveformLandsAtOnce) {
    MorphFixture f;
    f.setUp();
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false); // an unshown owner cannot animate
    f.doc.setClipGainDb(f.clip, 6.0);
    f.morph.sync(f.doc);
    EXPECT_EQ(f.morph.from(f.clip), nullptr);
    EXPECT_FLOAT_EQ(f.morph.oldAmount(), 0.0f);
}

TEST(WaveformMorphTest, AClipNeverDrawnJustAppears) {
    MorphFixture f;
    f.setUp();
    const auto fresh = f.doc.addClip(f.doc.getTracks().front().id, 8.0, 2.0, "New");
    f.doc.setClipAsset(fresh, "Audio/new.wav", 0.0);
    f.morph.sync(f.doc);
    EXPECT_EQ(f.morph.from(fresh), nullptr);
}

TEST(TimelineClipLaneProcessTest, TheLanePaintsTheMorphAndRecordsWhatItDrew) {
    Fixture f;
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    f.lane.setAssetExistsResolver([](const juce::String&) { return true; });
    juce::Image image(juce::Image::ARGB, 1200, 400, true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        f.lane.paintEntireComponent(g, true);
    }
    EXPECT_FLOAT_EQ(f.lane.clipProcess().oldAmountForTest(f.audioClip), 0.0f);
    f.doc.setClipGainDb(f.audioClip, 8.0);
    f.lane.refreshFromDoc();
    EXPECT_FLOAT_EQ(f.lane.clipProcess().oldAmountForTest(f.audioClip), 1.0f);
    {
        juce::Graphics g(image);
        f.lane.paintEntireComponent(g, true); // paints both pictures in their layers without a fault
    }
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(f.lane.clipProcess().oldAmountForTest(f.audioClip), 0.0f);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}
