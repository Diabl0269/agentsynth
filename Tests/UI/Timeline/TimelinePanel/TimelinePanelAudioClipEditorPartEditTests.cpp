// TimelinePanelAudioClipEditorPartEditTests.cpp -- Reverse and Normalize on a part selected in the audio clip editor,
// through MainComponent (what renders the audio and records the step), what each sounds like, and a selection's edges
// landing on zero crossings with snap off.

#include "../../../TestSettingsHelpers.h"
#include "AI/AIProvider.h"
#include "AudioClipEditorAudioBed.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/MainComponentAudioImport.h"
#include "MainComponent/MainComponentCommandPalette.h"
#include "ShortcutManager/AppCommands.h"
#include "Timeline/AudioClipProcess.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/CommandPalette/CommandPaletteComponent.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorSelection.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h"
#include "UI/Timeline/TimelineClipLaneArea/NormalizeLevelPanel.h"
#include <cmath>
#include <gtest/gtest.h>

using synth::ui::AudioClipEditorComponent;
using synth::ui::EditTool;
using Edit = synth::ui::AudioClipEditorComponent::SelectionEdit;

// Declared here rather than through UI/Layout/PopupHost.h, which pulls in far more than this file needs.
namespace synth::ui::test_hooks {
using PopoverLauncher = std::function<juce::CallOutBox*(std::unique_ptr<juce::Component>, juce::Rectangle<int>)>;
PopoverLauncher& popoverLauncherForTest();
} // namespace synth::ui::test_hooks

namespace audio_editor_tests {
namespace {

const juce::KeyPress kReverseKey('r', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kNormalizeKey('n', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);

class QuietProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "Quiet"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"M"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        AIResponse response;
        response.success = true;
        callback(response);
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int timeoutMs) override { requestTimeoutMs = timeoutMs; }
    int getRequestTimeoutMs() const override { return requestTimeoutMs; }

private:
    juce::String model = "M";
    int requestTimeoutMs = 1000;
};

struct Animate {
    Animate() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
    ~Animate() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
};

// A saved project with one four-beat audio clip of the playback rig's ramp (the file runs on to six beats), open in
// the audio clip editor.
class AudioClipEditorPartEdit : public ::testing::Test {
protected:
    void resetKeys() {
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::test::userSettingsTestOptions());
        if (auto* s = props.getUserSettings()) {
            s->setValue("librarySidebarVisible", "1");
            s->setValue("aiPanelVisible", "0");
            s->setValue("minimapVisible", "1");
            s->setValue("bottomDockVisible", "0");
            s->removeValue(synth::kNormalizeLevelSettingKey);
            s->saveIfNeeded();
        }
    }
    void SetUp() override {
        // Restored after `mc` is gone: the app holds the whole settings file and would write a level back on its way
        // out.
        persisted.emplace(juce::StringArray{"recentProjects", synth::kCommandPaletteRecentSettingKey,
                                            synth::kNormalizeLevelSettingKey});
        resetKeys();
        root = synth::userSettingsRootDirectory().getChildFile("agentsynth-part-edit");
        root.deleteRecursively();
        root.createDirectory();
        mc = std::make_unique<MainComponent>(std::make_unique<QuietProvider>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
        track = doc().addTrack(TrackKind::Audio, "Audio 1");
        bundle = root.getChildFile("part.agsproj");
        ASSERT_TRUE(mc->saveProjectForTest(bundle));
    }
    void TearDown() override {
        mc.reset();
        resetKeys();
        root.deleteRecursively();
        persisted.reset();
    }

    TimelineDoc& doc() { return mc->getTimelineDoc(); }
    AppUndoManager& undo() { return mc->getUndoManager(); }
    AudioClipEditorComponent& ed() { return mc->getTimelinePanel().getAudioClipEditor(); }

    void openClip(const std::function<float(juce::int64, int)>& generator = sourceSample) {
        const auto source = root.getChildFile("hit.wav");
        ASSERT_TRUE(writeWav(source, 6 * kBeatSamples, 2, kSampleRate, generator));
        mc->importAudioFileToClipForTest(track, 0.0, source);
        clip = doc().getTrack(track)->clips.back().id;
        ASSERT_TRUE(doc().resizeClip(clip, 4.0));
        auto& panel = mc->getTimelinePanel();
        panel.setSize(1200, 360);
        panel.openAudioClipEditor(clip);
        undo().clearUndoHistory();
    }
    void select(double from, double to) { ed().selection().extendFrom(from, to); }
    juce::String layout() {
        juce::StringArray out;
        for (const auto id : ed().pieces()) {
            const auto* c = doc().getClip(id);
            out.add(juce::String(c->startBeat) + "-" + juce::String(c->startBeat + c->lengthBeats));
        }
        return out.joinIntoString(" ");
    }
    void expectPartStillSelected(double from, double to) {
        const auto part = ed().selectedPart();
        ASSERT_TRUE(part.has_value());
        EXPECT_DOUBLE_EQ(part->start, from);
        EXPECT_DOUBLE_EQ(part->end, to);
        EXPECT_TRUE(ed().selection().strip().isShown());
    }

    // What the edited track plays, through a second engine reading copies of the project's audio.
    juce::AudioBuffer<float> render() {
        Fixture f;
        EXPECT_TRUE(f.build(0.0, 4.0));
        const auto& song = mc->getAudioEngine().getTransport().getTempoMap();
        if (song.hasTempoChanges()) { // the same song tempo as the app under test
            EXPECT_TRUE(f.driver->getTransport().setTimeSignature(1, 4));
            EXPECT_TRUE(f.driver->getTransport().setTempoChanges(tempo));
        }
        f.doc.removeClip(f.clipId);
        for (const auto& c : doc().getTrack(track)->clips) {
            const auto copy = f.bundle.dir.getChildFile(c.assetRef);
            copy.getParentDirectory().createDirectory();
            EXPECT_TRUE(mc->getAudioEngine().getAudioClipStreamer().resolveAssetRef(c.assetRef).copyFileTo(copy));
            const auto id = f.doc.addClip(f.trackId, c.startBeat, c.lengthBeats, c.name);
            EXPECT_TRUE(f.doc.setClipAsset(id, c.assetRef, c.sourceStartSeconds));
            f.doc.setClipGainDb(id, c.gainDb);
            f.doc.setClipFades(id, c.fadeInBeats, c.fadeOutBeats);
        }
        f.publishAndPump();
        EXPECT_TRUE(f.driver->getTransport().play());
        return f.render(tempo.count > 0 ? 290 : 188);
    }

    synth::TempoChangeList tempo; // empty: the song keeps 120 bpm
    std::optional<synth::test::PersistedKeysGuard> persisted;
    juce::File root, bundle;
    std::unique_ptr<MainComponent> mc;
    synth::TrackId track;
    synth::ClipId clip;
};

// The automatic ramp of about 4 ms where an edge cuts into its file.
float ramp(int fromEdge) { return std::min(1.0f, (float)fromEdge / 192.0f); }

// The part under test is beats 1 to 3 of the four.
constexpr int kFrom = kBeatSamples, kTo = 3 * kBeatSamples, kEnd = 4 * kBeatSamples;

// Outside the part: the source, ramping only at the two new cuts and at the clip's own end.
float outsidePart(int i) {
    if (i < kFrom)
        return sourceSample(i, 0) * ramp(kFrom - i);
    return i < kEnd ? sourceSample(i, 0) * ramp(i - kTo) * ramp(kEnd - i) : 0.0f;
}

} // namespace

TEST_F(AudioClipEditorPartEdit, ReversePlaysThePartBackwardsAndTheRestAsItWas) {
    openClip();
    select(1.0, 3.0);
    ed().applySelectionEdit(Edit::Reverse);
    EXPECT_EQ(layout(), "0-1 1-3 3-4");
    const auto out = render();
    // Both edges of the part were cut mid-wave, so both fade over 4 ms and nothing jumps.
    EXPECT_EQ(countMismatches(
                  out, 0,
                  [](int i) {
                      if (i >= kFrom && i < kTo)
                          return sourceSample(kTo - 1 - (i - kFrom), 0) * ramp(i - kFrom) * ramp(kTo - i);
                      return outsidePart(i);
                  },
                  1.0e-5f),
              0);
}

TEST_F(AudioClipEditorPartEdit, TheLanesReverseOfATrimmedClipFadesBothCutEdgesInOneStep) {
    openClip();
    const auto ref = doc().getClip(clip)->assetRef;
    ASSERT_TRUE(doc().setClipAsset(clip, ref, 0.5)); // one beat in, and four of the six beats shown
    undo().clearUndoHistory();
    MainComponentAudioImport::reverseAudioClips(*mc, {clip});
    const auto out = render();
    EXPECT_EQ(countMismatches(
                  out, 0,
                  [](int i) {
                      return i < kEnd ? sourceSample(kBeatSamples + kEnd - 1 - i, 0) * ramp(i) * ramp(kEnd - i) : 0.0f;
                  },
                  1.0e-5f),
              0);
    ASSERT_TRUE(undo().undo());
    EXPECT_EQ(doc().getClip(clip)->assetRef, ref);
    EXPECT_DOUBLE_EQ(doc().getClip(clip)->sourceStartSeconds, 0.5);
    EXPECT_DOUBLE_EQ(doc().getClip(clip)->fadeInBeats, 0.0);
    EXPECT_DOUBLE_EQ(doc().getClip(clip)->fadeOutBeats, 0.0);
    EXPECT_FALSE(undo().canUndo());
}

TEST_F(AudioClipEditorPartEdit, ReverseKeepsAFadeAndASecondReverseAddsNothing) {
    openClip();
    ASSERT_TRUE(doc().setClipAsset(clip, doc().getClip(clip)->assetRef, 0.5));
    ASSERT_TRUE(doc().setClipFades(clip, 0.5, 0.0));
    for (int pass = 0; pass < 2; ++pass) {
        MainComponentAudioImport::reverseAudioClips(*mc, {clip});
        EXPECT_DOUBLE_EQ(doc().getClip(clip)->fadeInBeats, 0.5) << pass;
        EXPECT_NEAR(doc().getClip(clip)->fadeOutBeats, 0.008, 1.0e-9) << pass; // 4 ms at 120 BPM
    }
}

TEST_F(AudioClipEditorPartEdit, ReverseOfAWholeFileAddsNoFade) {
    openClip();
    ASSERT_TRUE(doc().resizeClip(clip, 6.0));
    MainComponentAudioImport::reverseAudioClips(*mc, {clip});
    EXPECT_DOUBLE_EQ(doc().getClip(clip)->fadeInBeats, 0.0);
    EXPECT_DOUBLE_EQ(doc().getClip(clip)->fadeOutBeats, 0.0);
}

TEST_F(AudioClipEditorPartEdit, NormalizeSetsThePartsLevelAndTheRestPlaysAsItWas) {
    openClip([](juce::int64 i, int channel) { return 0.5f * sourceSample(i, channel); });
    select(1.0, 3.0);
    ed().applySelectionEdit(Edit::Normalize);
    const auto pieces = ed().pieces();
    ASSERT_EQ(pieces.size(), 3u);
    const double gainDb = doc().getClip(pieces[1])->gainDb;
    EXPECT_NEAR(gainDb, 5.0, 0.05) << "a peak of 0.5 raised to -1 dB";
    EXPECT_DOUBLE_EQ(doc().getClip(pieces[0])->gainDb, 0.0);
    EXPECT_DOUBLE_EQ(doc().getClip(pieces[2])->gainDb, 0.0);
    const float gain = juce::Decibels::decibelsToGain((float)gainDb);
    const auto out = render();
    EXPECT_EQ(countMismatches(
                  out, 0,
                  [gain](int i) {
                      if (i >= kFrom && i < kTo)
                          return 0.5f * gain * sourceSample(i, 0) * ramp(i - kFrom) * ramp(kTo - i);
                      return 0.5f * outsidePart(i);
                  },
                  1.0e-5f),
              0);
}

TEST_F(AudioClipEditorPartEdit, NormalizeToInTheSelectionMenuSetsTheTypedLevelOnThePartOnly) {
    juce::Component host;
    host.setSize(800, 800);
    std::unique_ptr<juce::Component> held;
    std::unique_ptr<juce::CallOutBox> box;
    synth::ui::test_hooks::popoverLauncherForTest() = [&](std::unique_ptr<juce::Component> content,
                                                          juce::Rectangle<int> area) {
        held = std::move(content);
        box = std::make_unique<juce::CallOutBox>(*held, area, &host);
        return box.get();
    };
    openClip([](juce::int64 i, int channel) { return 0.5f * sourceSample(i, channel); });
    select(1.0, 3.0);
    bool listed = false;
    auto menu = ed().buildSelectionMenu();
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == "Normalize to...") {
            listed = true;
            it.getItem().action();
        }
    ASSERT_TRUE(listed);
    auto* panel = dynamic_cast<synth::ui::NormalizeLevelPanel*>(held.get());
    ASSERT_NE(panel, nullptr);
    panel->fieldForTest().setText("-6", false);
    panel->fieldForTest().onReturnKey();

    const auto pieces = ed().pieces();
    ASSERT_EQ(pieces.size(), 3u);
    EXPECT_NEAR(doc().getClip(pieces[1])->gainDb, 0.0, 0.05) << "a peak of 0.5 is already at -6 dB";
    EXPECT_TRUE(undo().canUndo());
    synth::ui::test_hooks::popoverLauncherForTest() = nullptr;
    box.reset();
}

TEST_F(AudioClipEditorPartEdit, EachEditIsOneUndoStepAndThePartStaysSelected) {
    openClip();
    for (const auto edit : {Edit::Reverse, Edit::Normalize}) {
        select(1.0, 3.0);
        ed().applySelectionEdit(edit);
        EXPECT_EQ(layout(), "0-1 1-3 3-4");
        expectPartStillSelected(1.0, 3.0);
        EXPECT_DOUBLE_EQ(doc().getClip(ed().getClipId())->startBeat, 1.0) << "the part is the current piece";
        ASSERT_TRUE(undo().undo());
        EXPECT_EQ(layout(), "0-4");
        EXPECT_FALSE(undo().canUndo()) << "the cut and the change are one step";
        expectPartStillSelected(1.0, 3.0);
    }
}

TEST_F(AudioClipEditorPartEdit, OneAfterTheOtherOnTheSameSelection) {
    openClip();
    select(1.0, 3.0);
    ed().applySelectionEdit(Edit::Reverse);
    const auto reversed = doc().getClip(ed().getClipId())->assetRef;
    ed().applySelectionEdit(Edit::Normalize);
    EXPECT_EQ(layout(), "0-1 1-3 3-4");
    EXPECT_EQ(doc().getClip(ed().getClipId())->assetRef, reversed);
    EXPECT_NE(doc().getClip(ed().getClipId())->gainDb, 0.0);
}

TEST_F(AudioClipEditorPartEdit, TheLanesKeysActOnThePartFromTheWaveformAndFromTheStrip) {
    openClip();
    select(1.0, 3.0);
    EXPECT_TRUE(ed().keyPressed(kReverseKey));
    EXPECT_NE(doc().getClip(ed().getClipId())->assetRef, doc().getClip(ed().pieces()[0])->assetRef);
    ASSERT_TRUE(undo().undo());
    juce::Component* focused = ed().selection().strip().buttonFor("audioEditorSelectionReverse");
    ASSERT_NE(focused, nullptr);
    ed().getTabWalk().setFocusHooksForTest(
        {[&] { return focused; }, [&](juce::Component& target) { focused = &target; }});
    EXPECT_TRUE(ed().keyPressed(kNormalizeKey));
    EXPECT_EQ(layout(), "0-1 1-3 3-4");
    EXPECT_NE(doc().getClip(ed().pieces()[1])->gainDb, 0.0);
}

TEST_F(AudioClipEditorPartEdit, AStripButtonDoesTheEditAndNamesItsKey) {
    openClip();
    select(1.0, 3.0);
    auto* reverse = ed().selection().strip().buttonFor("audioEditorSelectionReverse");
    auto* normalize = ed().selection().strip().buttonFor("audioEditorSelectionNormalize");
    ASSERT_NE(reverse, nullptr);
    ASSERT_NE(normalize, nullptr);
    EXPECT_TRUE(reverse->getTooltip().contains("R)")) << reverse->getTooltip();
    EXPECT_TRUE(normalize->getTooltip().contains("N)")) << normalize->getTooltip();
    reverse->onClick();
    EXPECT_EQ(layout(), "0-1 1-3 3-4");
}

TEST_F(AudioClipEditorPartEdit, AClipLyingOverThePartIsLeftAlone) {
    openClip();
    const auto ref = doc().getClip(clip)->assetRef;
    const auto over = doc().addClip(track, 2.0, 4.0, "Over");
    ASSERT_TRUE(doc().setClipAsset(over, ref, 0.0));
    select(1.0, 3.0);
    ed().applySelectionEdit(Edit::Reverse);
    ed().applySelectionEdit(Edit::Normalize);
    EXPECT_EQ(doc().getClip(over)->assetRef, ref);
    EXPECT_DOUBLE_EQ(doc().getClip(over)->startBeat, 2.0);
    EXPECT_DOUBLE_EQ(doc().getClip(over)->lengthBeats, 4.0);
    EXPECT_DOUBLE_EQ(doc().getClip(over)->gainDb, 0.0);
}

TEST_F(AudioClipEditorPartEdit, ARefusalSaysWhyAndCutsNothing) {
    openClip([](juce::int64, int) { return 0.0f; });
    select(1.0, 3.0);
    ed().applySelectionEdit(Edit::Normalize);
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(), "The clip is silent, so there is no level to raise");
    EXPECT_EQ(layout(), "0-4");
    ASSERT_TRUE(doc().setClipAsset(clip, "Audio/gone.wav", 0.0));
    ed().applySelectionEdit(Edit::Reverse);
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(), "The clip's audio file is missing");
    EXPECT_EQ(layout(), "0-4");
    EXPECT_FALSE(undo().canUndo());
}

TEST_F(AudioClipEditorPartEdit, AToastSitsAboveTheStripNotOnIt) {
    openClip();
    select(1.0, 3.0);
    auto& panel = mc->getTimelinePanel();
    synth::ui::ToastComponent toast;
    panel.addChildComponent(toast);
    toast.placeIn(panel.toastArea());
    toast.show("Snap off");
    toast.finishMotionForTest();
    auto& strip = ed().selection().strip();
    strip.completeForTest();
    ASSERT_TRUE(strip.isShown());
    EXPECT_LT(toast.getBottom(), panel.getLocalArea(&strip, strip.getLocalBounds()).getY());
    panel.closeAudioClipEditor();
    EXPECT_EQ(panel.toastArea(), panel.getLocalBounds());
}

TEST_F(AudioClipEditorPartEdit, BothAreGreyedOverAGap) {
    openClip();
    select(1.0, 3.0);
    ed().applySelectionEdit(Edit::Delete);
    select(1.0, 3.0);
    for (const auto edit : {Edit::Reverse, Edit::Normalize})
        EXPECT_FALSE(ed().canApplySelectionEdit(edit));
    EXPECT_FALSE(ed().selection().strip().buttonFor("audioEditorSelectionReverse")->isEnabled());
    EXPECT_FALSE(ed().selection().strip().buttonFor("audioEditorSelectionNormalize")->isEnabled());
}

TEST_F(AudioClipEditorPartEdit, TheWaveformEasesAndTheStripDoesNotGrowAgain) {
    Animate animate;
    for (const bool reduce : {false, true}) {
        synth::ui::setReducedMotionForTest(reduce);
        if (!clip.isValid())
            openClip();
        for (const auto edit : {Edit::Reverse, Edit::Normalize}) {
            select(0.0, 4.0); // a whole piece: nothing is cut, only its audio or gain changes
            ed().selection().completeMotionForTest();
            ed().completeCutFadeForTest();
            ed().applySelectionEdit(edit);
            EXPECT_TRUE(ed().isCutFadingForTest()) << (int)edit;
            EXPECT_FALSE(ed().selection().strip().isMovingForTest());
            ed().completeCutFadeForTest();
            ASSERT_TRUE(undo().undo());
        }
    }
}

TEST_F(AudioClipEditorPartEdit, GlueRefusesAReversedOrNormalizedNeighbour) {
    openClip();
    select(1.0, 3.0);
    ed().applySelectionEdit(Edit::Reverse);
    mc->getTimelinePanel().setActiveTool(EditTool::Glue);
    clickBeat(ed(), 0.5);
    EXPECT_EQ(layout(), "0-1 1-3 3-4");
    ASSERT_TRUE(undo().undo());
    mc->getTimelinePanel().setActiveTool(EditTool::Select);
    select(1.0, 3.0);
    ed().applySelectionEdit(Edit::Normalize);
    mc->getTimelinePanel().setActiveTool(EditTool::Glue);
    clickBeat(ed(), 0.5);
    EXPECT_EQ(layout(), "0-1 1-3 3-4");
}

// ---- Zero crossings with snap off ----
namespace {
constexpr int kHalfPeriod = 240; // samples between sign changes: 0.01 beat at 120 BPM

// The bare bed with a sine for the clip's audio, so where it crosses zero is known.
struct SineBed : AudioEditorBed {
    explicit SineBed(double sourceStartSeconds = 0.0, double sourceBpm = 0.0) {
        lane().setAssetSampleRateResolver([](const juce::String&) { return kSampleRate; });
        lane().setAssetSamplesResolver([](const juce::String&, std::int64_t start, int num,
                                          juce::AudioBuffer<float>& out) {
            out.setSize(1, num);
            for (int i = 0; i < num; ++i)
                out.setSample(
                    0, i, (float)std::sin(juce::MathConstants<double>::pi * ((double)(start + i) + 0.5) / kHalfPeriod));
            return true;
        });
        doc.setClipAsset(audio, "Audio/tone.wav", sourceStartSeconds);
        if (sourceBpm > 0.0)
            doc.setClipSourceBpm(audio, sourceBpm);
        panel.openAudioClipEditor(audio);
    }
    void dragSelect(double from, double to) {
        auto& e = editor();
        const float y = (float)(e.canvasTop() + (e.getHeight() - e.canvasTop()) / 2);
        const juce::Point<float> a((float)e.beatToX(from), y), b((float)e.beatToX(to), y);
        e.mouseDown(makeTimelineMouseEvent(e, a, leftButton(), false, a));
        e.mouseDrag(makeTimelineMouseEvent(e, b, leftButton(), true, a));
        e.mouseUp(makeTimelineMouseEvent(e, b, leftButton(), true, a));
    }
};

// How far `beat` is, in samples of the file, from the nearest sign change.
double offCrossing(double beat, double samplesPerBeat, double sourceStartSamples) {
    const double sample = sourceStartSamples + beat * samplesPerBeat;
    return std::abs(sample - std::round(sample / kHalfPeriod) * kHalfPeriod);
}
} // namespace

TEST(AudioClipEditorZeroSnap, SnapOffLandsBothEdgesOnCrossingsAndSnapOnDoesNot) {
    // Plain, read from 120 samples into the file, and following a tempo of its own (half the samples per beat).
    struct Case {
        double sourceStartSeconds, sourceBpm, samplesPerBeat;
    };
    for (const auto c : {Case{0.0, 0.0, 24000.0}, Case{0.0025, 0.0, 24000.0}, Case{0.0, 240.0, 12000.0}}) {
        SineBed bed(c.sourceStartSeconds, c.sourceBpm);
        const double offset = c.sourceStartSeconds * kSampleRate;
        bed.panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Off;
        bed.dragSelect(2.013, 5.017);
        auto part = bed.editor().selectedPart();
        ASSERT_TRUE(part.has_value());
        for (const double edge : {part->start, part->end})
            EXPECT_LT(offCrossing(edge, c.samplesPerBeat, offset), 1.0e-3) << edge << " from " << offset;
        EXPECT_NEAR(part->start, 2.013, 0.03);
        EXPECT_NEAR(part->end, 5.017, 0.03);

        bed.panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Quarter;
        bed.editor().selection().clear();
        bed.dragSelect(2.1, 4.9);
        part = bed.editor().selectedPart();
        ASSERT_TRUE(part.has_value());
        EXPECT_DOUBLE_EQ(part->start, 2.0);
        EXPECT_DOUBLE_EQ(part->end, 5.0);
    }
}

TEST(AudioClipEditorZeroSnap, KeyStepsLandOnCrossingsAndStepBackToNothing) {
    SineBed bed(0.0025);
    bed.panel.getViewState().snapEnabled = false;
    const juce::KeyPress right(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0);
    const juce::KeyPress left(juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier, 0);
    bed.editor().keyPressed(right);
    ASSERT_TRUE(bed.editor().selectedPart().has_value());
    EXPECT_DOUBLE_EQ(bed.editor().selectedPart()->start, 0.0) << "the piece's own start is kept";
    EXPECT_NEAR(bed.editor().selectedPart()->end, 0.995, 1.0e-6);
    bed.editor().keyPressed(right);
    EXPECT_GT(bed.editor().selectedPart()->end, 1.98);
    bed.editor().keyPressed(left);
    bed.editor().keyPressed(left);
    EXPECT_FALSE(bed.editor().selectedPart().has_value());
}

TEST(AudioClipEditorZeroSnap, AKeyStepLeavingPartOfABeatKeepsTheSelection) {
    SineBed bed(0.0025);
    bed.panel.getViewState().snapEnabled = false;
    bed.editor().selection().extendFrom(1.0, 2.4);
    bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier, 0));
    ASSERT_TRUE(bed.editor().selectedPart().has_value());
    EXPECT_DOUBLE_EQ(bed.editor().selectedPart()->start, 1.0);
    EXPECT_NEAR(bed.editor().selectedPart()->end, 1.395, 1.0e-6);
}

// A gain drag's release is what is already on screen, so it must not fade.
TEST(AudioClipEditorZeroSnap, ReleasingAGainDragDoesNotCrossFade) {
    Animate animate;
    AudioEditorBed bed;
    bed.panel.openAudioClipEditor(bed.audio);
    auto& e = bed.editor();
    const auto paint = [&] {
        juce::Image image(juce::Image::ARGB, e.getWidth(), e.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        e.paint(g);
    };
    paint();
    const auto at = bed.handleCentre(synth::ui::ClipFadeGainHandles::Handle::Gain);
    const auto to = at.translated(0.0f, 24.0f);
    e.mouseDown(makeTimelineMouseEvent(e, at, leftButton(), false, at));
    e.mouseDrag(makeTimelineMouseEvent(e, to, leftButton(), true, at));
    paint();
    e.mouseUp(makeTimelineMouseEvent(e, to, leftButton(), true, at));
    ASSERT_NE(bed.stored().gainDb, 0.0);
    EXPECT_FALSE(e.isCutFadingForTest());
}

// Regression test for FRO3228: the part's audio was read from the place the playhead's tempo put it.
TEST_F(AudioClipEditorPartEdit, ReverseUnderATempoChangePlaysExactlyThatPartBackwards) {
    openClip();
    auto& transport = mc->getAudioEngine().getTransport();
    ASSERT_TRUE(transport.setTimeSignature(1, 4)); // one beat a bar, so a change can fall inside the clip
    tempo.items[0].bar = 2;
    tempo.items[0].bpm = 60.0;
    tempo.count = 1;
    ASSERT_TRUE(transport.setTempoChanges(tempo));
    select(3.0, 3.5); // after the change: 2 s to 2.5 s into the file
    ed().applySelectionEdit(Edit::Reverse);
    EXPECT_EQ(layout(), "0-3 3-3.5 3.5-4");
    const auto out = render();
    constexpr int from = 4 * kBeatSamples, to = 5 * kBeatSamples, end = 6 * kBeatSamples;
    EXPECT_EQ(countMismatches(
                  out, 0,
                  [](int i) {
                      if (i >= from && i < to)
                          return sourceSample(to - 1 - (i - from), 0) * ramp(i - from) * ramp(to - i);
                      if (i < from)
                          return sourceSample(i, 0) * ramp(from - i);
                      return i < end ? sourceSample(i, 0) * ramp(i - to) : 0.0f; // the clip ends where its file does
                  },
                  1.0e-4f),
              0);
}

// Regression test for FRO3228: the command palette's Reverse ignored the editor's selected part.
TEST_F(AudioClipEditorPartEdit, ThePalettesReverseActsOnTheSelectedPartAndItsZoomFitMovesTheEditor) {
    openClip();
    select(1.0, 3.0);
    auto& palette = MainComponentCommandPalette::of(*mc);
    const auto pick = [&](const juce::String& name) {
        ASSERT_TRUE(mc->getCommandManager().invokeDirectly(AppCommands::openCommandPalette, false));
        auto& picker = palette.getPaletteForTest()->getPicker();
        picker.setSearchTextForTest(name);
        ASSERT_FALSE(picker.getVisibleItemTextsForTest().empty()) << name;
        const auto items = picker.getVisibleItemTextsForTest();
        int row = 0;
        while (row + 1 < (int)items.size() && !juce::String(items[(size_t)row]).equalsIgnoreCase(name))
            ++row;
        picker.chooseVisibleItemForTest(row);
    };
    pick("Reverse");
    EXPECT_EQ(layout(), "0-1 1-3 3-4");
    ASSERT_TRUE(ed().viewport().isFitted());
    pick(ShortcutManager::getActionDescription("timelineZoomToSelection"));
    EXPECT_FALSE(ed().viewport().isFitted());
}

} // namespace audio_editor_tests
