// Recording a track from a canvas module through the app: picked in the routing pane, recorded with the Record button,
// deleted, undone and recorded again, and kept by a saved project
// (docs/timeline/transport.md#recording-from-a-canvas-module).
#include "../../Engine/FourNoteSequencer.h"
#include "../../TestWait.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponentTestFixture.h"
#include "Modules/MidiKeyboardModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include "UI/Timeline/TrackActivityDot.h"
#include <algorithm>

namespace {

class CanvasMidiInputTest : public MainComponentTest {
protected:
    using NodeID = juce::AudioProcessorGraph::NodeID;
    using Notes = std::vector<std::pair<double, int>>; // start beat, pitch

    void SetUp() override {
        MainComponentTest::SetUp();
        mc = std::make_unique<MainComponent>(std::make_unique<MockProvider>());
        mc->setSize(1600, 900);
        engine().suspendDeviceCallback();
        engine().audioDeviceAboutToStart(&fake);
        mc->getTimelinePanel().toggleSidePane(true);
    }
    void TearDown() override {
        mc.reset();
        MainComponentTest::TearDown();
    }
    juce::AudioProcessorGraph& graph() { return engine().getGraph(); }
    synth::TimelineDoc& doc() { return mc->getTimelineDoc(); }
    // Named, because the patch a new window opens with may hold a module of the same kind and number this one.
    NodeID add(std::unique_ptr<juce::AudioProcessor> module, const juce::String& title) {
        const auto node = graph().addNode(std::move(module));
        node->properties.set("displayName", title);
        node->properties.set("x", 100);
        node->properties.set("y", 100);
        node->properties.set("uuid", juce::Uuid().toDashedString());
        mc->getGraphEditor().updateComponents();
        return node->nodeID;
    }
    NodeID addSequencer() { return add(synth::test::makeFourNoteSequencer(), "Beat"); }
    ModuleComponent* card(NodeID id) {
        for (auto* comp : mc->getGraphEditor().getModuleComponents())
            if (comp != nullptr && comp->getNodeId() == id)
                return comp;
        return nullptr;
    }
    AudioEngine& engine() { return mc->getAudioEngine(); }
    auto& pane() { return mc->getTimelinePanel().getRoutingPane(); }

    void blocks(int count) {
        constexpr int size = synth::test::kFakeDeviceBlockSize;
        std::vector<float> in(size), left(size), right(size);
        for (int i = 0; i < count; ++i) {
            const float* inputs[] = {in.data(), in.data()};
            float* outputs[] = {left.data(), right.data()};
            engine().audioDeviceIOCallbackWithContext(inputs, 2, outputs, 2, size, {});
        }
    }
    void playTo(double beat) {
        for (int guard = 0; guard < 20000 && engine().getTransport().getDisplaySnapshot().ppq < beat; ++guard)
            blocks(1);
    }
    void pressRecord() { mc->getTimelinePanel().getTransportBar().getRecordButton().onClick(); }

    /** An armed MIDI track whose input is the row named `input`, picked as a user does. */
    synth::TrackId armedTrackOn(const juce::String& input) {
        mc->getTimelinePanel().applyAddTrackMenuChoice(synth::ui::TimelinePanelComponent::kAddMidiTrackMenuId);
        const auto track = doc().getTracks().back().id;
        mc->getTimelinePanel().selectTracks({track}, track);
        bool picked = false;
        pane().setOpenMidiInputPickerHookForTest([&](synth::ui::ModMatrixPicker& picker) {
            const auto texts = picker.getVisibleItemTextsForTest();
            const auto row = std::find(texts.begin(), texts.end(), input);
            ASSERT_NE(row, texts.end()) << input << " is not in "
                                        << juce::StringArray(texts.data(), (int)texts.size()).joinIntoString(", ");
            picker.chooseVisibleItemForTest((int)(row - texts.begin()));
            picked = true;
        });
        pane().getMidiInputDeviceButtonForTest().onClick();
        pane().setOpenMidiInputPickerHookForTest(nullptr);
        EXPECT_TRUE(picked);
        doc().setTrackArmed(track, true);
        return track;
    }
    Notes recorded(synth::TrackId track) {
        Notes notes;
        for (const auto& clip : doc().getTrack(track)->clips)
            for (const auto& each : clip.notes)
                notes.emplace_back(clip.startBeat + each.startBeat, each.pitch);
        std::sort(notes.begin(), notes.end());
        return notes;
    }
    juce::String uuidOf(NodeID id) { return graph().getNodeForId(id)->properties["uuid"].toString(); }

    synth::test::FakeAudioIODevice fake{2, 2, 0, 0};
    std::unique_ptr<MainComponent> mc;
};

} // namespace

TEST_F(CanvasMidiInputTest, TwoTracksPickedOnOneSequencerRecordItsNotesOnTheGrid) {
    const auto sequencer = addSequencer();
    const auto first = armedTrackOn("Beat");
    const auto second = armedTrackOn("Beat");
    EXPECT_EQ(doc().getTrack(first)->midiInputId, "canvas:" + uuidOf(sequencer));
    pressRecord();
    playTo(3.8);
    pressRecord();
    const Notes bar{{0.0, 60}, {1.0, 61}, {2.0, 62}, {3.0, 63}};
    EXPECT_EQ(recorded(first), bar);
    EXPECT_EQ(recorded(second), bar);
}

TEST_F(CanvasMidiInputTest, TheOnScreenKeyboardRecordsWhatIsPlayedOnIt) {
    const auto keyboard = add(std::make_unique<MidiKeyboardModule>(), "Keys");
    const auto track = armedTrackOn("Keys");
    pressRecord();
    blocks(4);
    auto& keys = dynamic_cast<MidiKeyboardModule*>(graph().getNodeForId(keyboard)->getProcessor())->getKeyboardState();
    keys.noteOn(1, 64, 0.8f);
    blocks(6);
    keys.noteOff(1, 64, 0.0f);
    blocks(6);
    pressRecord();
    const auto notes = recorded(track);
    ASSERT_EQ(notes.size(), 1u);
    EXPECT_EQ(notes[0].second, 64);
}

TEST_F(CanvasMidiInputTest, ADeletedSequencerIsSaidAndRecordsAgainAfterUndo) {
    const auto sequencer = addSequencer();
    const auto track = armedTrackOn("Beat");
    mc->getUndoManager().clearUndoHistory();
    mc->getGraphEditor().deleteModule(card(sequencer));
    ASSERT_EQ(graph().getNodeForId(sequencer), nullptr);
    ASSERT_TRUE(synth::test::flushMessageQueue()); // the pane follows the undo history's message
    EXPECT_EQ(pane().getMidiInputDeviceTextForTest(), "Beat (deleted)");
    EXPECT_EQ(pane().getMidiInputNoteForTest(), "Beat is no longer on the canvas, so this track records nothing.");
    synth::ui::TrackInputActivity activity;
    mc->trackHeaderHostForTest().readTrackInputActivity(track, activity);
    EXPECT_EQ(activity.missing, pane().getMidiInputNoteForTest()) << "the armed row's dot says the same";
    EXPECT_TRUE(activity.inputKey.isNotEmpty()) << "without a key the row never shows it";

    pressRecord();
    playTo(1.5);
    pressRecord();
    EXPECT_TRUE(recorded(track).empty());
    engine().getTransport().stop();
    blocks(2);

    ASSERT_TRUE(mc->getUndoManager().undo());
    ASSERT_TRUE(synth::test::flushMessageQueue());
    EXPECT_EQ(pane().getMidiInputDeviceTextForTest(), "Beat");
    EXPECT_TRUE(pane().getMidiInputNoteForTest().isEmpty());
    activity = {};
    mc->trackHeaderHostForTest().readTrackInputActivity(track, activity);
    EXPECT_TRUE(activity.missing.isEmpty());
    engine().getTransport().locateBeat(0.0);
    blocks(2);
    pressRecord();
    playTo(1.8);
    pressRecord();
    EXPECT_EQ(recorded(track), (Notes{{0.0, 60}, {1.0, 61}}));
}

TEST_F(CanvasMidiInputTest, ASavedProjectOpensWithTheTrackStillOnItsSequencer) {
    const auto sequencer = addSequencer();
    const auto id = "canvas:" + uuidOf(sequencer);
    armedTrackOn("Beat");
    const auto bundle = tempRoot.getChildFile("CanvasInput.agsproj");
    ASSERT_TRUE(mc->saveProjectForTest(bundle));
    mc->newPatchForTest();
    ASSERT_TRUE(mc->openProjectForTest(bundle));
    const auto& track = doc().getTracks().back();
    EXPECT_EQ(track.midiInputId, id);
    mc->getTimelinePanel().selectTracks({track.id}, track.id);
    EXPECT_EQ(pane().getMidiInputDeviceTextForTest(), "Beat");
    EXPECT_FALSE(pane().isMidiInputDeviceWarningForTest());
}
