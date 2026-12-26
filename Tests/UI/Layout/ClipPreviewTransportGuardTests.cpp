// Guard for the Play clip control against the song's transport: every way to toggle Play clip (Shift+Space, a rebound
// key, the button), in both clip editors, driven through the real panel against a host that behaves like the track's
// module (it refuses a loop while the song plays and ends a running loop the block it sees the song playing). After
// every step the button must agree with what the audio side really does.

#include "../PianoRoll/PianoRollTestHelpers.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Transport/TransportService.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include <cmath>
#include <functional>
#include <limits>

namespace {

// The Track In module's side of Play clip, run block by block on the test thread.
struct ModuleLikeHost : AuditionRecordingHost {
    synth::TransportService* transport = nullptr;
    synth::TrackId drumTrack;
    bool running = false;
    double beat = 0.0;

    bool drumKitRows(synth::TrackId t, synth::ui::KitRows*) const override { return t == drumTrack; }
    bool startClipPreview(synth::TrackId, double start, double) override {
        if (transport->getPositionSnapshot().playing)
            return false; // what MainComponent::startClipPreview answers while the song plays
        running = true;
        beat = start;
        return true;
    }
    void stopClipPreview(synth::TrackId) override { running = false; }
    double clipPreviewBeat(synth::TrackId) override {
        return running ? beat : std::numeric_limits<double>::quiet_NaN();
    }
    void audioBlock() {
        if (transport->getPositionSnapshot().playing)
            running = false; // the module ends the loop the block it sees the song playing
    }
};

struct Entry {
    const char* name;
    bool drum;
    std::function<void(synth::ui::TimelinePanelComponent&)> press;
};

const juce::KeyPress kShiftSpace(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier, 0);

struct Rig {
    TimelineDoc doc;
    AppUndoManager undo;
    ModuleLikeHost host;
    ShortcutManager shortcuts;
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;
    synth::TrackId track;
    ClipId clip;
    bool drum;

    explicit Rig(bool drumEditor)
        : drum(drumEditor) {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        panel.setSize(1200, 360);
        panel.getViewState().pixelsPerBeat = 40.0;
        transport.prepare(48000.0, 512);
        host.transport = &transport;
        panel.setTransport(&transport);
        panel.setTimelineDoc(&doc);
        panel.setUndoManager(&undo);
        panel.setTrackHeaderHost(&host);
        track = doc.addTrack(TrackKind::Midi, "Drums");
        host.drumTrack = track;
        clip = doc.addClip(track, 4.0, 4.0, "Beat 1");
        panel.resized();
        if (drum)
            panel.openDrumMachine(clip);
        else
            panel.openPianoRoll(clip);
        poll();
    }
    ~Rig() { panel.setTrackHeaderHost(nullptr); }

    // One audio block, then the panel's transport poll: how the app sees time pass.
    void poll() {
        transport.tick(512);
        host.audioBlock();
        panel.updateFromTransport(transport.getPositionSnapshot(), 0.0);
    }
    void mousePlay() { // the transport bar's Play button by mouse (Space ends a clip loop first instead)
        panel.getTransportBar().getPlayStopButton().onClick();
        poll();
        poll();
    }
    synth::ui::ClipLoopPreview& loop() {
        return drum ? panel.getDrumMachine().getClipLoop() : panel.getPianoRoll().getClipLoop();
    }
    bool songPlaying() { return transport.getPositionSnapshot().playing; }
    bool buttonLit() {
        auto& button = loop().button();
        EXPECT_EQ(button.getToggleState(), loop().isPlaying());
        EXPECT_EQ(button.getButtonText(), loop().isPlaying() ? "Stop clip" : "Play clip");
        return loop().isPlaying();
    }
};

std::vector<Entry> entries() {
    const auto rollKey = [](const juce::KeyPress& key) {
        return [key](synth::ui::TimelinePanelComponent& p) { p.getPianoRoll().keyPressed(key); };
    };
    const auto drumKey = [](const juce::KeyPress& key) {
        return [key](synth::ui::TimelinePanelComponent& p) { p.getDrumMachine().keyPressed(key); };
    };
    const auto button = [](bool drum) {
        return [drum](synth::ui::TimelinePanelComponent& p) {
            auto& b = drum ? p.getDrumMachine().getClipLoop().button() : p.getPianoRoll().getClipLoop().button();
            b.onClick();
        };
    };
    return {{"piano roll Shift+Space", false, rollKey(kShiftSpace)},
            {"piano roll Play clip button", false, button(false)},
            {"drum machine Shift+Space", true, drumKey(kShiftSpace)},
            {"drum machine Play clip button", true, button(true)}};
}

} // namespace

// Regression test for FRO2702: Shift+Space with the song playing did nothing, and the button could disagree with the
// loop the module was really running.
TEST(ClipPreviewTransportGuard, EveryPlayClipToggleAgreesWithTheAudioSideAcrossTransportChanges) {
    for (const auto& entry : entries()) {
        SCOPED_TRACE(entry.name);
        Rig r(entry.drum);
        const auto press = [&] {
            entry.press(r.panel);
            r.poll();
            r.poll();
        };
        const auto agrees = [&](const char* step) {
            SCOPED_TRACE(step);
            EXPECT_EQ(r.buttonLit(), r.host.running) << "the button must say what the module does";
        };

        press();
        agrees("press loops the clip");
        EXPECT_TRUE(r.host.running);

        r.mousePlay();
        agrees("the song starts: the loop ends");
        EXPECT_TRUE(r.songPlaying());
        EXPECT_FALSE(r.host.running);

        press();
        agrees("press while the song plays switches to the clip");
        EXPECT_FALSE(r.songPlaying()) << "the song stopped for the clip";
        EXPECT_TRUE(r.host.running) << "and the clip loops: never silence";

        press();
        agrees("press stops the loop");
        EXPECT_FALSE(r.host.running);

        press();
        r.mousePlay();
        r.mousePlay();
        EXPECT_FALSE(r.songPlaying());
        press();
        agrees("after the song played and stopped, press loops the clip again");
        EXPECT_TRUE(r.host.running);

        r.host.running = false; // the module ended the loop on its own (a device restart), no frame has polled it yet
        press();
        agrees("press on a loop that already ended starts it, never stops silence");
        EXPECT_TRUE(r.host.running);
        press();
        agrees("and the next press stops it");
        EXPECT_FALSE(r.host.running);
    }
}

TEST(ClipPreviewTransportGuard, AReboundPlayClipKeyFollowsTheSameRules) {
    for (const bool drum : {false, true}) {
        SCOPED_TRACE(drum ? "drum machine" : "piano roll");
        Rig r(drum);
        r.panel.getPianoRoll().setShortcutManager(&r.shortcuts);
        r.panel.getDrumMachine().setShortcutManager(&r.shortcuts);
        r.shortcuts.setBinding("drumMachinePlayClip", juce::KeyPress('y'));
        const auto press = [&] {
            if (drum)
                r.panel.getDrumMachine().keyPressed(juce::KeyPress('y'));
            else
                r.panel.getPianoRoll().keyPressed(juce::KeyPress('y'));
            r.poll();
            r.poll();
        };
        r.mousePlay();
        press();
        EXPECT_FALSE(r.songPlaying());
        EXPECT_TRUE(r.host.running);
        EXPECT_TRUE(r.buttonLit());
    }
}

TEST(ClipPreviewTransportGuard, ASecondPressBeforeTheSongHasStoppedTakesTheSwitchBack) {
    Rig r(false);
    r.mousePlay();
    r.panel.getPianoRoll().keyPressed(kShiftSpace); // the song's stop is asked, not yet applied
    EXPECT_TRUE(r.loop().isWaitingForSongStop());
    EXPECT_FALSE(r.loop().isPlaying()) << "never lit before the loop really runs";
    r.panel.getPianoRoll().keyPressed(kShiftSpace);
    EXPECT_FALSE(r.loop().isWaitingForSongStop());
    r.poll();
    r.poll();
    EXPECT_FALSE(r.host.running);
    EXPECT_FALSE(r.buttonLit());
}

TEST(ClipPreviewTransportGuard, ClosingTheEditorWhileWaitingForTheSongToStopCancelsTheLoop) {
    Rig r(false);
    r.mousePlay();
    r.panel.getPianoRoll().keyPressed(kShiftSpace);
    ASSERT_TRUE(r.loop().isWaitingForSongStop());
    r.panel.getPianoRoll().closeRoll();
    EXPECT_FALSE(r.loop().isWaitingForSongStop());
    r.poll();
    r.poll();
    EXPECT_FALSE(r.host.running);
}
