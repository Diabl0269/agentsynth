// TimelineTrackHeaderMonitorTests.cpp: the track header's input side -- the input dot
// (docs/timeline/tracks.md#the-input-dot) and the audio row's Monitor button (docs/timeline/tracks.md#monitoring)
// -- which tracks show it, what it shows for each mode, the click and the row's I key as one undoable edit, and the
// name, value and tooltip a screen reader or a hover gets.
#include "../Accessibility/AccessibilityAudit.h"
#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackActivityDot.h"
#include <gtest/gtest.h>

namespace {

using synth::MonitorMode;
using synth::TrackKind;
using synth::ui::TimelineTrackHeaderComponent;
using synth::ui::TrackActivityDot;
using synth::ui::TrackHeaderHost;
using synth::ui::TrackInputActivity;

class MonitorStubHost : public TrackHeaderHost {
public:
    MonitorStubHost(synth::TimelineDoc& doc, AppUndoManager& undo)
        : doc_(doc)
        , undo_(undo) {}
    std::vector<BindingOption> getAvailableTrackInNodes(synth::TrackId) override { return {}; }
    juce::String getNodeDisplayName(const juce::String&) override { return {}; }
    void bindTrackTo(synth::TrackId, const juce::String&) override {}
    void createAndBindTrackInNode(synth::TrackId) override {}
    void selectNodeInGraph(const juce::String&) override {}
    void deleteTrack(synth::TrackId) override {}
    void performTrackEdit(const std::function<void()>& mutation) override {
        undo_.recordTimelineChange(doc_, mutation);
    }
    void addMidiTrack() override {}
    void addAudioTrack() override {}
    void addInstrumentTrack(const juce::String&, bool) override {}
    std::vector<PluginLaneOption> getAvailablePluginLaneOptions() const override { return {}; }
    synth::LaneId addPluginAutomationLane(const PluginLaneOption&) override { return {}; }
    void readTrackInputActivity(synth::TrackId, TrackInputActivity& activity) override { activity = arriving; }

    TrackInputActivity arriving{0, 0, 0, "midi"};

private:
    synth::TimelineDoc& doc_;
    AppUndoManager& undo_;
};

struct MonitorHeader {
    explicit MonitorHeader(TrackKind kind = TrackKind::Audio) {
        id = doc.addTrack(kind, "Vox");
        header = std::make_unique<TimelineTrackHeaderComponent>(doc, id, &host);
        header->setSize(220, TimelineTrackHeaderComponent::kRowHeight);
        header->refreshFromDoc();
    }
    const synth::Track* track() const { return doc.getTrack(id); }
    void set(MonitorMode mode, bool armed) {
        doc.setTrackMonitorMode(id, mode);
        doc.setTrackArmed(id, armed);
        header->refreshFromDoc();
    }

    synth::TimelineDoc doc;
    AppUndoManager undo;
    MonitorStubHost host{doc, undo};
    synth::TrackId id;
    std::unique_ptr<TimelineTrackHeaderComponent> header;
};

juce::KeyPress plain(juce::juce_wchar c) { return juce::KeyPress(c, juce::ModifierKeys::noModifiers, c); }

} // namespace

TEST(TimelineTrackHeaderMonitorTest, OnlyAudioTracksShowTheButtonAndMsrLineUpOnEveryRow) {
    MonitorHeader audio;
    MonitorHeader midi(TrackKind::Midi);
    midi.doc.addTrack(TrackKind::Audio, "Other"); // one project: every row keeps the Monitor slot
    midi.header->refreshFromDoc();
    EXPECT_TRUE(audio.header->getMonitorButton().isVisible());
    EXPECT_FALSE(midi.header->getMonitorButton().isVisible());
    EXPECT_EQ(audio.header->getArmButton().getX(), midi.header->getArmButton().getX())
        << "the Monitor slot is kept on every row so M, S and R line up";
    EXPECT_GT(audio.header->getMonitorButton().getX(), audio.header->getArmButton().getRight())
        << "the speaker sits right of R";
    EXPECT_FALSE(midi.header->keyPressed(plain('i'))) << "a MIDI track leaves I to bubble";
}

TEST(TimelineTrackHeaderMonitorTest, TheButtonShowsEachModeAndTheScreenReaderValueFollows) {
    MonitorHeader f;
    auto& button = f.header->getMonitorButton();
    EXPECT_EQ(button.getLitLevel(), 0) << "Auto, not armed: nothing to hear";
    EXPECT_EQ(button.getModeText(), "Auto");

    f.set(MonitorMode::Auto, true);
    EXPECT_EQ(button.getLitLevel(), 1);
    EXPECT_EQ(button.getModeText(), "Auto, hearing the input");

    f.set(MonitorMode::On, false);
    EXPECT_EQ(button.getLitLevel(), 2);
    EXPECT_EQ(button.getModeText(), "On");
    EXPECT_TRUE(button.getTooltip().contains("Monitor: On"));

    f.set(MonitorMode::Off, true);
    EXPECT_EQ(button.getLitLevel(), 0);
    EXPECT_EQ(button.getModeText(), "Off");

    EXPECT_EQ(button.getTitle(), "Monitor");
    EXPECT_FALSE(button.getWantsKeyboardFocus()) << "like M/S/R, the row's key does it";
    auto handler = button.createAccessibilityHandler();
    ASSERT_NE(handler, nullptr);
    EXPECT_EQ(handler->getRole(), juce::AccessibilityRole::button);
    ASSERT_NE(handler->getValueInterface(), nullptr);
    EXPECT_EQ(handler->getValueInterface()->getCurrentValueAsString(), "Off");

    // The name label is left out: JUCE's label handler speaks the label's text as its name, which the audit
    // cannot see headlessly.
    for (const auto& gap : synth::test::auditAccessibility(*f.header))
        if (!gap.path.contains("trackNameLabel"))
            ADD_FAILURE() << (gap.kind == synth::test::Gap::Kind::MissingName ? "missing name " : "missing tooltip ")
                          << gap.path;
}

TEST(TimelineTrackHeaderMonitorTest, ClickAndTheIKeySwitchOnAndAutoAsOneUndoStepEach) {
    MonitorHeader f;
    f.header->getMonitorButton().onClick();
    EXPECT_EQ(f.track()->monitorMode, MonitorMode::On);
    EXPECT_TRUE(f.header->keyPressed(plain('i')));
    EXPECT_EQ(f.track()->monitorMode, MonitorMode::Auto);

    f.set(MonitorMode::Off, false);
    EXPECT_TRUE(f.header->keyPressed(plain('i')));
    EXPECT_EQ(f.track()->monitorMode, MonitorMode::On) << "from Off, a click turns monitoring on";

    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.track()->monitorMode, MonitorMode::Off) << "the set() above is not on the undo stack";
    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.track()->monitorMode, MonitorMode::On);
    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.track()->monitorMode, MonitorMode::Auto);
    EXPECT_FALSE(f.undo.canUndo());
}

namespace {

TrackInputActivity arrived(std::uint32_t passed, std::uint32_t filtered, const char* key = "midi") {
    return {passed, filtered, filtered > 0 ? 3 : 0, key};
}

} // namespace

// The folder a row is in and the dot's text share one description: neither may wipe the other.
TEST(TrackActivityDotTest, AFilteredNoteOnATrackInAFolderIsSaidAfterTheFolder) {
    MonitorHeader h(TrackKind::Midi);
    h.doc.setTrackMidiInput(h.id, {}, {}, 1);
    h.doc.groupTracks({h.id}, "Drums", 0xff3366aa);
    h.set(MonitorMode::Auto, true);
    h.header->describeRow();
    EXPECT_EQ(h.header->getDescription(), "In folder Drums. The dot lights when notes reach this track");
    h.host.arriving = arrived(0, 1);
    h.header->tickInputActivity();
    const auto said = h.header->getDescription();
    EXPECT_TRUE(said.startsWith("In folder Drums. Notes arriving on channel 3")) << said;
    h.header->describeRow();
    EXPECT_EQ(h.header->getDescription(), said);
}

TEST(TrackActivityDotTest, APassingNoteLightsItBriefly) {
    TrackActivityDot dot;
    EXPECT_FALSE(dot.tick(arrived(7, 0), true, 0)) << "what arrived before arming is not news";
    EXPECT_TRUE(dot.tick(arrived(8, 0), true, 0));
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Passing);
    for (int i = 0; i < TrackActivityDot::kHoldTicks - 1; ++i)
        dot.tick(arrived(8, 0), true, 0);
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Passing);
    dot.tick(arrived(8, 0), true, 0);
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Idle);
    EXPECT_TRUE(dot.getTooltip().isEmpty());
}

TEST(TrackActivityDotTest, AFilteredNoteStaysSaidUntilOnePassesOrTheInputChanges) {
    TrackActivityDot dot;
    dot.tick(arrived(0, 0), true, 1);
    EXPECT_TRUE(dot.tick(arrived(0, 1), true, 1));
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Filtered);
    EXPECT_EQ(dot.getTooltip(), "Notes arriving on channel 3, track listens to channel 1");
    for (int i = 0; i < 100; ++i)
        dot.tick(arrived(0, 1), true, 1);
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Filtered) << "it waits to be read";

    dot.tick(arrived(1, 2), true, 1);
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Passing) << "a passing note wins";
    EXPECT_TRUE(dot.getTooltip().isEmpty());

    for (int i = 0; i < TrackActivityDot::kHoldTicks; ++i)
        dot.tick(arrived(1, 2), true, 1);
    dot.tick(arrived(1, 3), true, 1);
    ASSERT_EQ(dot.getState(), TrackActivityDot::State::Filtered);
    dot.tick(arrived(1, 3, "another input"), true, 1);
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Idle);
    dot.tick(arrived(1, 4, "another input"), true, 1);
    dot.tick(arrived(1, 4, "another input"), false, 1);
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Idle) << "disarming clears it";
}

// An input that is gone is said for as long as it is, and the dot starts over when it comes back.
TEST(TrackActivityDotTest, AMissingInputIsSaidWhileArmedAndClearsWhenItIsBack) {
    const juce::String gone = "Sequencer 2 is no longer on the canvas, so this track records nothing.";
    TrackActivityDot dot;
    EXPECT_FALSE(dot.tick({0, 0, 0, "deleted 2", gone}, false, 0)) << "a disarmed track says nothing";
    EXPECT_TRUE(dot.tick({0, 0, 0, "deleted 2", gone}, true, 0));
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Missing);
    EXPECT_EQ(dot.getTooltip(), gone);
    EXPECT_FALSE(dot.tick({0, 0, 0, "deleted 2", gone}, true, 0)) << "no repaint while nothing changes";
    EXPECT_TRUE(dot.tick({7, 0, 0, "midi canvas:2 0", {}}, true, 0));
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Idle) << "the notes before it came back are not news";
    EXPECT_TRUE(dot.getTooltip().isEmpty());
    EXPECT_TRUE(dot.tick({8, 0, 0, "midi canvas:2 0", {}}, true, 0));
    EXPECT_EQ(dot.getState(), TrackActivityDot::State::Passing);
}

TEST(TimelineTrackHeaderInputDotTest, AnArmedRowSaysWhyItsNotesAreNotRecorded) {
    MonitorHeader f(TrackKind::Midi);
    f.doc.setTrackMidiInput(f.id, {}, {}, 1);
    const auto rowTip = f.header->getTooltip();
    f.header->tickInputActivity();
    f.doc.setTrackArmed(f.id, true);
    f.header->refreshFromDoc();

    f.host.arriving = arrived(0, 1);
    f.header->tickInputActivity();

    const juce::String said = "Notes arriving on channel 3, track listens to channel 1";
    EXPECT_EQ(f.header->getTooltip(), said);
    EXPECT_EQ(f.header->getDescription(), said) << "the screen reader hears it too";
    auto* dot = f.header->findChildWithID("trackActivityDot");
    ASSERT_NE(dot, nullptr);
    EXPECT_TRUE(dot->isVisible());
    EXPECT_TRUE(f.header->getLocalBounds().contains(dot->getBounds()));

    f.doc.setTrackArmed(f.id, false);
    f.header->refreshFromDoc();
    EXPECT_EQ(f.header->getTooltip(), rowTip);
    EXPECT_TRUE(f.header->getDescription().isEmpty());
}

// The dot shows only while input arrives, too briefly to point at: the row explains it for as long as it is armed.
TEST(TimelineTrackHeaderInputDotTest, AnArmedRowExplainsTheDotWhetherOrNotItIsLit) {
    for (const auto kind : {TrackKind::Midi, TrackKind::Audio}) {
        MonitorHeader f(kind);
        const auto unarmed = f.header->getTooltip();
        const juce::String said = kind == TrackKind::Midi ? "The dot lights when notes reach this track"
                                                          : "The dot lights when sound reaches this track";
        f.host.arriving = arrived(0, 0);
        f.set(MonitorMode::Auto, true);
        f.header->tickInputActivity();
        auto* dot = f.header->findChildWithID("trackActivityDot");
        ASSERT_NE(dot, nullptr);
        EXPECT_FALSE(dot->isVisible()) << "nothing arriving";
        EXPECT_EQ(f.header->getTooltip(), said);
        EXPECT_EQ(f.header->getDescription(), said) << "the screen reader hears it too";

        f.host.arriving = arrived(1, 0);
        f.header->tickInputActivity();
        EXPECT_TRUE(dot->isVisible());
        EXPECT_EQ(f.header->getTooltip(), said) << "the same words while it is lit";
        EXPECT_EQ(f.header->getDescription(), said);
        auto* swatch = dynamic_cast<juce::SettableTooltipClient*>(f.header->findChildWithID("trackColourSwatch"));
        if (swatch != nullptr) {
            EXPECT_NE(swatch->getTooltip(), said) << "a control on the row keeps its own tip";
        }

        f.set(MonitorMode::Auto, false);
        EXPECT_EQ(f.header->getTooltip(), unarmed);
        EXPECT_TRUE(f.header->getDescription().isEmpty());
    }
}

TEST(TimelineTrackHeaderInputDotTest, AFilteredTextGivesWayToTheDotTipOnceANotePasses) {
    MonitorHeader f(TrackKind::Midi);
    f.doc.setTrackMidiInput(f.id, {}, {}, 1);
    f.host.arriving = arrived(0, 0);
    f.set(MonitorMode::Auto, true);
    f.header->tickInputActivity();
    f.host.arriving = arrived(0, 1);
    f.header->tickInputActivity();
    EXPECT_EQ(f.header->getTooltip(), "Notes arriving on channel 3, track listens to channel 1");
    f.host.arriving = arrived(1, 1);
    f.header->tickInputActivity();
    EXPECT_EQ(f.header->getTooltip(), "The dot lights when notes reach this track");
}

// A Track or Whole mix audio input has no dot, so its row has nothing to explain.
TEST(TimelineTrackHeaderInputDotTest, ARowWithNoInputToWatchKeepsItsOwnTip) {
    MonitorHeader f;
    const auto unarmed = f.header->getTooltip();
    f.host.arriving = arrived(0, 0, "");
    f.set(MonitorMode::Auto, true);
    f.header->tickInputActivity();
    EXPECT_EQ(f.header->getTooltip(), unarmed);
    EXPECT_TRUE(f.header->getDescription().isEmpty());
}
