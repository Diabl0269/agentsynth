// DragPreviewIsHeardTests.cpp -- the guard for the bug kind "a drag previews the picture but the sound changes only on
// release". A clip handle held in the lane or in the audio clip editor is heard while it is held: the drag's values
// reach the audio thread through the document's mix preview and the one timeline publish, rendered here through the
// real engine. The release commits one undo step and sounds exactly like the held drag; Esc puts the old sound back.
// The last test holds the app's own wiring of that publish (MainComponent), so a rig that wires it by hand cannot
// pass while the app is unwired.
#include "../../UI/Timeline/TimelinePanel/TimelinePanelTestEvents.h"
#include "../AudioClipPlaybackRig.h"
#include "AI/AIProvider.h"
#include "AppUndoManager.h"
#include "MainComponent/MainComponent.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UserSettings.h"

using synth::ui::ClipFadeGainHandles;
using Handle = ClipFadeGainHandles::Handle;

using namespace audio_clip_rig;

namespace {

// The playback rig with the timeline panel on its document, and the document's preview hook republishing the way the
// app's does (MainComponentSetupTimeline.cpp), the streamer pumped so the render is deterministic.
struct HeardBed {
    Fixture f;
    AppUndoManager undo;
    synth::ui::TimelinePanelComponent panel;

    explicit HeardBed(double fadeInBeats = 0.0) {
        EXPECT_TRUE(f.build(/*clipStartBeat=*/0.0, /*clipLengthBeats=*/8.0, /*sourceFrames=*/0));
        EXPECT_TRUE(writeWav(f.assetFile(), 10 * kBeatSamples, 2, kSampleRate, [](juce::int64, int) { return 0.5f; }));
        f.doc.setClipFades(f.clipId, fadeInBeats, 0.0);
        f.doc.onMixPreviewChanged = [this] { f.publishAndPump(); };
        panel.setTimelineDoc(&f.doc);
        panel.setUndoManager(&undo);
        panel.setSize(1200, 360);
        panel.getViewState().pixelsPerBeat = 40.0;
        panel.getViewState().firstVisibleBeat = 0.0;
        panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Quarter;
        panel.resized();
        panel.getClipSelection().setSelection({f.clipId});
        f.publishAndPump();
        EXPECT_TRUE(f.driver->getTransport().play());
    }

    synth::ui::TimelineClipLaneArea& lane() { return panel.getClipLaneArea(); }
    synth::ui::AudioClipEditorComponent& editor() { return panel.getAudioClipEditor(); }

    // One beat and a bit from beat 0, so the fade in (when there is one) is in the render; the first block is left
    // out of comparisons, where a changed envelope glides in.
    juce::AudioBuffer<float> renderFromStart() {
        f.driver->getTransport().locateBeat(0.0);
        return f.render(2 * kBeatSamples / kBlockSize);
    }

    static juce::Rectangle<int> rectOf(const ClipFadeGainHandles::Rects& r, Handle h) {
        switch (h) {
        case Handle::FadeIn:
            return r.fadeIn;
        case Handle::FadeOut:
            return r.fadeOut;
        case Handle::CurveIn:
            return r.curveIn;
        case Handle::CurveOut:
            return r.curveOut;
        default:
            return {r.gain.getCentreX() - 4, r.gainLineY - 4, 8, 8};
        }
    }
};

// Presses `h` on `surface` (whose handles are `handles`), moves the pointer by `delta` and keeps the button down; the
// throttled preview is flushed as its timer would.
void holdDrag(juce::Component& surface, ClipFadeGainHandles& handles, synth::ClipId clip, Handle h,
              juce::Point<float> delta) {
    const auto from = HeardBed::rectOf(handles.rectsForClipForTest(clip), h).getCentre().toFloat();
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
    surface.mouseDown(makeTimelineMouseEvent(surface, from, left, false, from));
    surface.mouseDrag(makeTimelineMouseEvent(surface, from + delta, left, true, from));
    handles.flushPreview();
}

void releaseDrag(juce::Component& surface, juce::Point<float> at) {
    surface.mouseUp(makeTimelineMouseEvent(surface, at, juce::ModifierKeys(), true, at));
}

float at(const juce::AudioBuffer<float>& b, double beat) { return b.getReadPointer(0)[sampleAt(beat)]; }

// The samples after the first block, where no glide runs, are the same in both renders.
bool sameAfterFirstBlock(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    for (int i = kBlockSize; i < std::min(a.getNumSamples(), b.getNumSamples()); ++i)
        if (a.getReadPointer(0)[i] != b.getReadPointer(0)[i])
            return false;
    return true;
}

} // namespace

TEST(DragPreviewIsHeard, AVolumeLineHeldInTheLaneIsHeardBeforeTheReleaseAndTheReleaseSoundsTheSame) {
    HeardBed bed;
    const auto before = bed.renderFromStart();
    EXPECT_NEAR(at(before, 1.0), 0.5f, 1e-6f);
    const int serial = bed.undo.getEditSerial();

    holdDrag(bed.lane(), bed.lane().getHandlesForTest(), bed.f.clipId, Handle::Gain, {0.0f, -24.0f}); // +6 dB
    ASSERT_TRUE(bed.lane().getHandlesForTest().isDragging());
    const auto held = bed.renderFromStart();
    EXPECT_NEAR(at(held, 1.0), 0.5f * std::pow(10.0f, 6.0f / 20.0f), 1e-4f) << "the held drag is heard";
    EXPECT_EQ(bed.f.doc.getClip(bed.f.clipId)->gainDb, 0.0) << "the document waits for the release";
    EXPECT_EQ(bed.undo.getEditSerial(), serial) << "no undo step per pointer event";

    releaseDrag(bed.lane(), {0, 0});
    EXPECT_FALSE(bed.f.doc.getClipMixPreview().has_value());
    EXPECT_NEAR(bed.f.doc.getClip(bed.f.clipId)->gainDb, 6.0, 1e-9);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1) << "one undo step for the whole drag";
    EXPECT_TRUE(sameAfterFirstBlock(bed.renderFromStart(), held)) << "after the release it sounds as it did held";
}

TEST(DragPreviewIsHeard, AFadeCurveDotHeldInTheLaneIsHeardAndEscPutsTheOldSoundBack) {
    HeardBed bed(/*fadeInBeats=*/2.0);
    const auto before = bed.renderFromStart();
    EXPECT_NEAR(at(before, 1.0), 0.25f, 1e-4f) << "straight: half way up the fade";

    holdDrag(bed.lane(), bed.lane().getHandlesForTest(), bed.f.clipId, Handle::CurveIn, {0.0f, -100.0f}); // +100%
    EXPECT_EQ(bed.lane().getHandlesForTest().readout(), "Curve +100%");
    const auto held = bed.renderFromStart();
    EXPECT_NEAR(at(held, 1.0), 0.5f * (float)synth::fadeCurveGain(0.5, 1.0), 1e-4f) << "the bend is heard while held";

    EXPECT_TRUE(bed.lane().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(bed.lane().getHandlesForTest().isDragging());
    EXPECT_FALSE(bed.f.doc.getClipMixPreview().has_value());
    EXPECT_EQ(bed.f.doc.getClip(bed.f.clipId)->fadeInCurve, 0.0);
    EXPECT_TRUE(sameAfterFirstBlock(bed.renderFromStart(), before)) << "Esc puts the old sound back";
}

TEST(DragPreviewIsHeard, AFadeHandleHeldInTheAudioClipEditorIsHeardAndTheReleaseIsOneUndoStep) {
    HeardBed bed;
    bed.panel.openClipEditor(bed.f.clipId);
    ASSERT_TRUE(bed.editor().isOpen());
    auto& handles = bed.editor().getHandles();
    const int serial = bed.undo.getEditSerial();
    const double ppb = bed.editor().getViewState().pixelsPerBeat;

    holdDrag(bed.editor(), handles, bed.f.clipId, Handle::FadeIn, {(float)(2.0 * ppb), 0.0f});
    ASSERT_TRUE(handles.isDragging());
    ASSERT_NEAR(handles.getPreviewForTest().fadeInBeats, 2.0, 0.26);
    const double fade = handles.getPreviewForTest().fadeInBeats;
    const auto held = bed.renderFromStart();
    EXPECT_NEAR(at(held, 1.0), 0.5f * (float)(1.0 / fade), 1e-3f) << "the held fade is heard in the editor too";
    EXPECT_EQ(bed.f.doc.getClip(bed.f.clipId)->fadeInBeats, 0.0);

    releaseDrag(bed.editor(), {0, 0});
    EXPECT_EQ(bed.f.doc.getClip(bed.f.clipId)->fadeInBeats, fade);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
    EXPECT_TRUE(sameAfterFirstBlock(bed.renderFromStart(), held));
}

TEST(DragPreviewIsHeard, AVolumeLineHeldInTheAudioClipEditorIsHeardAndEscPutsTheOldSoundBack) {
    HeardBed bed;
    bed.panel.openClipEditor(bed.f.clipId);
    auto& handles = bed.editor().getHandles();
    const auto before = bed.renderFromStart();

    holdDrag(bed.editor(), handles, bed.f.clipId, Handle::Gain, {0.0f, 40.0f}); // -10 dB
    EXPECT_NEAR(at(bed.renderFromStart(), 1.0), 0.5f * std::pow(10.0f, -10.0f / 20.0f), 1e-4f);

    EXPECT_TRUE(bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(handles.isDragging());
    EXPECT_TRUE(bed.editor().isOpen()) << "the first Esc cancels the drag, it does not close";
    EXPECT_TRUE(sameAfterFirstBlock(bed.renderFromStart(), before));
}

TEST(DragPreviewIsHeard, AFadePushingTheOtherIsHeardAsBothWhileHeld) {
    HeardBed bed;
    bed.f.doc.setClipFades(bed.f.clipId, 1.0, 7.0);
    bed.f.publishAndPump();
    auto& handles = bed.lane().getHandlesForTest();

    holdDrag(bed.lane(), handles, bed.f.clipId, Handle::FadeIn, {240.0f, 0.0f}); // to beat 7: out gives way
    ASSERT_LT(handles.getPreviewForTest().fadeOutBeats, 7.0);
    const auto held = bed.renderFromStart();
    EXPECT_EQ(bed.f.doc.getClip(bed.f.clipId)->fadeOutBeats, 7.0) << "the document waits for the release";
    releaseDrag(bed.lane(), {0, 0});
    EXPECT_TRUE(sameAfterFirstBlock(bed.renderFromStart(), held));
}

// A level change while the clip plays glides across one block instead of stepping, so a live drag never clicks.
TEST(DragPreviewIsHeard, ALiveGainChangeGlidesAcrossABlockInsteadOfStepping) {
    HeardBed bed;
    bed.f.render(4);
    bed.f.doc.setClipMixPreview(synth::ClipMixPreview{bed.f.clipId, 0.0, 0.0, 0.0, 0.0, 12.0});
    const auto block = bed.f.render(1);
    const float* out = block.getReadPointer(0);
    const float target = 0.5f * std::pow(10.0f, 12.0f / 20.0f);
    EXPECT_LT(out[0], 0.5f + (target - 0.5f) * 0.05f) << "the block starts at the old level";
    EXPECT_NEAR(out[kBlockSize - 1], target, 1e-4f) << "and ends at the new one";
    float largestStep = 0.0f;
    for (int i = 1; i < kBlockSize; ++i)
        largestStep = std::max(largestStep, std::abs(out[i] - out[i - 1]));
    EXPECT_LT(largestStep, (target - 0.5f) * 4.0f / (float)kBlockSize) << "no step: an even ramp";
    const auto next = bed.f.render(1);
    EXPECT_EQ(next.getReadPointer(0)[0], next.getReadPointer(0)[kBlockSize - 1]) << "settled the block after";
}

namespace {

class SilentProviderHeard : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "SilentHeard"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"MockModel"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int ms) override { timeoutMs = ms; }
    int getRequestTimeoutMs() const override { return timeoutMs; }

private:
    juce::String model = "MockModel";
    int timeoutMs = 240000;
};

} // namespace

// The app hands a drag's preview to the audio thread itself: a preview set on its document is in the next snapshot
// the engine publishes, and its end restores the stored values, with no doc change and no undo step in between.
TEST(DragPreviewIsHeard, ThroughTheAppsOwnTimelinePublish) {
    MainComponent mc(std::make_unique<SilentProviderHeard>());
    mc.getAudioEngine().suspendDeviceCallback();
    auto& doc = mc.getTimelineDoc();
    const auto track = doc.addTrack(TrackKind::Audio, "Audio");
    const auto clip = doc.addClip(track, 0.0, 4.0, "Tone");
    ASSERT_TRUE(doc.setClipAsset(clip, "Audio/tone.wav", 0.0));
    const auto revision = doc.getRevision();
    const auto played = [&] {
        const auto& snapshot = mc.getAudioEngine().getTimelineSnapshots().beginAudioBlock();
        return snapshot.audioClips.empty() ? TimelineSnapshot::AudioClipInfo{} : snapshot.audioClips.front();
    };
    EXPECT_EQ(played().fadeInBeats, 0.0);

    doc.setClipMixPreview(synth::ClipMixPreview{clip, 1.5, 0.5, 0.4, -0.3, -6.0});
    const auto heard = played();
    EXPECT_EQ(heard.fadeInBeats, 1.5);
    EXPECT_EQ(heard.fadeOutBeats, 0.5);
    EXPECT_EQ(heard.fadeInCurve, 0.4);
    EXPECT_EQ(heard.fadeOutCurve, -0.3);
    EXPECT_NEAR(heard.gainLinear, std::pow(10.0f, -6.0f / 20.0f), 1e-6f);
    EXPECT_EQ(doc.getRevision(), revision) << "a preview is not a document change";

    doc.setClipMixPreview(std::nullopt);
    EXPECT_EQ(played().fadeInBeats, 0.0);
    EXPECT_EQ(played().gainLinear, 1.0f);
}
