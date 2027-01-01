// LiveSurfaceTrackColourTests.cpp: every surface that stands for a clip or note that does not exist yet (a MIDI or
// audio take being recorded, on a track row or a take lane; the Draw tool's ghost; the Split line; the render-to-audio
// ghost; the piano roll's live and drawn notes) is painted in the colour the finished thing will have, read back pixel
// by pixel for two tracks with colours no theme uses as its accent, in every built-in theme.
#include "TimelineClipLaneTestFixture.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/TimelineClipLaneArea/LiveMidiTakeLayer.h"
#include "UI/Timeline/TimelineClipLaneArea/LiveTakeColours.h"

namespace {

using synth::ui::EditTool;
using synth::ui::LaneSlot;
using synth::ui::liveTakeColoursFor;

constexpr juce::uint32 kRed = 0xffd0342c;
constexpr juce::uint32 kGreen = 0xff2e9e44;
constexpr juce::uint32 kNavy = 0xff1a237e; // a dark custom colour: its ink has to be lifted on a dark theme
const std::vector<juce::uint32> kColours{kRed, kGreen, kNavy};

juce::Image paintSoftware(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, true);
    return image;
}

int distance(juce::Colour a, juce::Colour b) {
    return std::max({std::abs(a.getRed() - b.getRed()), std::abs(a.getGreen() - b.getGreen()),
                     std::abs(a.getBlue() - b.getBlue())});
}

void expectColour(juce::Colour actual, juce::Colour expected, const juce::String& what) {
    EXPECT_LE(distance(actual, expected), 4)
        << what << ": painted " << actual.toDisplayString(false) << ", expected " << expected.toDisplayString(false);
}

float hueGap(juce::Colour a, juce::Colour b) {
    const float gap = std::abs(a.getHue() - b.getHue());
    return std::min(gap, 1.0f - gap);
}

// Two audio-or-MIDI rows with their own colours, painted with one theme.
struct ThemedLane {
    synth::theme::AppLookAndFeel lf;
    ClipLaneFixture f;
    std::vector<synth::TrackId> tracks;
    juce::Colour laneBg;

    ThemedLane(const synth::theme::Theme& theme, TrackKind kind, juce::uint32 first, juce::uint32 second) {
        lf.applyTheme(theme);
        f.lane.setLookAndFeel(&lf);
        laneBg = theme.colors.bg1;
        for (const auto argb : {first, second}) {
            const auto id = f.doc.addTrack(kind, "T");
            f.doc.setTrackColour(id, argb);
            tracks.push_back(id);
        }
        f.lane.refreshFromDoc();
    }
    ~ThemedLane() { f.lane.setLookAndFeel(nullptr); }

    juce::Rectangle<int> clipRect(int row, double start, double length) {
        return TimelineClipLaneArea::computeClipRect(f.state, f.lane.getRowLayout(), row, start, length);
    }
};

TimelineClipLaneArea::LiveRecordingInfo audioTake(synth::TrackId track) {
    TimelineClipLaneArea::LiveRecordingInfo info;
    info.active = true;
    info.track = track;
    info.punchBeat = 1.0;
    info.currentBeat = 5.0;
    info.numChannels = 1;
    info.copyPeaks = [](std::vector<std::pair<float, float>>& peaks, std::vector<float>& rms) {
        peaks.assign(2000, {-0.5f, 0.5f});
        rms.clear();
    };
    return info;
}

} // namespace

TEST(LiveSurfaceTrackColourTest, AMidiTakeIsDrawnInItsTracksColour) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const auto colour : kColours) {
            const auto other = colour == kGreen ? kRed : kGreen;
            ThemedLane t(theme, TrackKind::Midi, colour, other);
            const auto empty = paintSoftware(t.f.lane);
            std::vector<synth::TakeClip> takes;
            for (const auto id : t.tracks) {
                synth::TakeClip take;
                take.track = id;
                take.start = 1.0;
                take.length = 4.0;
                take.notes.push_back({2.0, 2.0, 64, 100, 1, false});
                takes.push_back(take);
            }
            t.f.lane.getLiveMidiTakes().show(takes);
            const auto image = paintSoftware(t.f.lane);

            for (int row = 0; row < 2; ++row) {
                const auto track = juce::Colour(row == 0 ? colour : other);
                const auto body = t.clipRect(row, 1.0, 4.0);
                const juce::Point<int> probe(body.getX() + 10, body.getY() + 4);
                const auto what = theme.name + " MIDI " + track.toDisplayString(false);
                const auto under = empty.getPixelAt(probe.x, probe.y);
                const auto fill = image.getPixelAt(probe.x, probe.y);
                expectColour(fill, under.overlaidWith(track.withAlpha(0.12f)), what + " body");

                // The note line: the strongest pixel of a column through it.
                const int x = (int)t.f.state.beatToX(3.0);
                auto line = fill;
                for (int y = body.getY() + 3; y < body.getBottom() - 3; ++y)
                    if (distance(image.getPixelAt(x, y), fill) > distance(line, fill))
                        line = image.getPixelAt(x, y);
                EXPECT_LT(hueGap(line, track), 0.05f) << what << " note line " << line.toDisplayString(false);
                const auto ink = liveTakeColoursFor(track, theme.colors.bg1).ink;
                EXPECT_GE(synth::ui::colourContrast(ink, theme.colors.bg1.overlaidWith(fill)), 2.8f)
                    << what << " note ink on the body";
            }
        }
}

TEST(LiveSurfaceTrackColourTest, AnAudioTakeAndItsWaveformAreDrawnInItsTracksColour) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const auto colour : kColours) {
            const auto other = colour == kGreen ? kRed : kGreen;
            ThemedLane t(theme, TrackKind::Audio, colour, other);
            const auto empty = paintSoftware(t.f.lane);
            t.f.lane.updateLiveRecordings({audioTake(t.tracks[0]), audioTake(t.tracks[1])});
            const auto image = paintSoftware(t.f.lane);

            for (int row = 0; row < 2; ++row) {
                const auto track = juce::Colour(row == 0 ? colour : other);
                const auto body = t.clipRect(row, 1.0, 4.0);
                const auto what = theme.name + " audio " + track.toDisplayString(false);
                const juce::Point<int> corner(body.getX() + 10, body.getY() + 3);
                expectColour(image.getPixelAt(corner.x, corner.y),
                             empty.getPixelAt(corner.x, corner.y).overlaidWith(track.withAlpha(0.12f)), what + " body");
                const auto ink = liveTakeColoursFor(track, theme.colors.bg1).ink;
                expectColour(image.getPixelAt(body.getX() + 10, body.getCentreY()), ink, what + " waveform");
                EXPECT_LT(hueGap(ink, track), 0.02f) << what;
                EXPECT_GE(
                    synth::ui::colourContrast(ink, theme.colors.bg1.overlaidWith(image.getPixelAt(corner.x, corner.y))),
                    2.8f)
                    << what;
            }
        }
}

TEST(LiveSurfaceTrackColourTest, ALoopTakeOnATakeLaneWearsTheTracksColour) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        ThemedLane t(theme, TrackKind::Audio, kRed, kGreen);
        const auto takeLane = t.f.doc.addTakeLane(t.tracks[0]);
        const int height = t.f.lane.getRowHeight();
        t.f.lane.setTrackExtraHeights({height, 0});
        t.f.lane.setTakeLaneHeights({{LaneSlot(height)}, {}});
        t.f.lane.refreshFromDoc();
        const auto empty = paintSoftware(t.f.lane);
        auto info = audioTake(t.tracks[0]);
        info.lane = takeLane;
        t.f.lane.updateLiveRecording(info);
        const auto image = paintSoftware(t.f.lane);

        const juce::Point<int> probe((int)t.f.state.beatToX(1.0) + 10, height + 3); // on the lane under the track
        expectColour(image.getPixelAt(probe.x, probe.y),
                     empty.getPixelAt(probe.x, probe.y).overlaidWith(juce::Colour(kRed).withAlpha(0.12f)),
                     theme.name + " take lane");
    }
}

TEST(LiveSurfaceTrackColourTest, AMutedTracksTakeIsGreyedLikeItsClips) {
    const auto theme = synth::theme::builtInThemes().front(); // a copy: the list is returned by value
    ThemedLane t(theme, TrackKind::Audio, kRed, kGreen);
    t.f.doc.setTrackMuted(t.tracks[0], true);
    t.f.lane.refreshFromDoc();
    const auto empty = paintSoftware(t.f.lane);
    t.f.lane.updateLiveRecording(audioTake(t.tracks[0]));
    const auto body = t.clipRect(0, 1.0, 4.0);
    const juce::Point<int> probe(body.getX() + 10, body.getY() + 3);
    const auto dimmed = synth::ui::dimmedForMute(juce::Colour(kRed));
    const auto bg = theme.colors.bg1; // compared as seen: a faint tint on a clear image rounds coarsely
    expectColour(bg.overlaidWith(paintSoftware(t.f.lane).getPixelAt(probe.x, probe.y)),
                 bg.overlaidWith(empty.getPixelAt(probe.x, probe.y)).overlaidWith(dimmed.withMultipliedAlpha(0.12f)),
                 "muted take");
}

TEST(LiveSurfaceTrackColourTest, TheDrawToolsGhostWearsItsRowsColour) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (int row = 0; row < 2; ++row) {
            ThemedLane t(theme, TrackKind::Midi, kRed, kGreen);
            t.f.lane.setActiveTool(EditTool::Draw);
            const auto empty = paintSoftware(t.f.lane);
            const float y = (float)t.clipRect(row, 0.0, 1.0).getCentreY();
            const juce::Point<float> from((float)t.f.state.beatToX(2.0), y), to((float)t.f.state.beatToX(6.0), y);
            t.f.lane.mouseDown(leftClick(t.f.lane, from));
            t.f.lane.mouseDrag(leftDrag(t.f.lane, to, from));
            const auto ghost = t.f.lane.getDrawGhostRectForTest();
            ASSERT_FALSE(ghost.isEmpty());
            const juce::Point<int> probe(ghost.getX() + 10, ghost.getY() + 4);
            const auto track = juce::Colour(row == 0 ? kRed : kGreen);
            expectColour(paintSoftware(t.f.lane).getPixelAt(probe.x, probe.y),
                         empty.getPixelAt(probe.x, probe.y).overlaidWith(track.withAlpha(0.18f)),
                         theme.name + " draw ghost");
        }
}

TEST(LiveSurfaceTrackColourTest, TheSplitLineIsAShadeOfTheClipsTrackColourThatStandsClearOfTheClip) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const auto colour : kColours) {
            ThemedLane t(theme, TrackKind::Midi, colour, kGreen);
            const auto clip = t.f.doc.addClip(t.tracks[0], 1.0, 4.0, "");
            t.f.lane.refreshFromDoc();
            t.f.lane.setActiveTool(EditTool::Split);
            const auto without = paintSoftware(t.f.lane);
            const auto rect = t.f.lane.getClipRect(clip);
            const int x = (int)t.f.state.beatToX(3.0);
            t.f.lane.mouseMove(
                makeClipMouseEvent(t.f.lane, {(float)x, (float)rect.getCentreY()}, {}, false, {(float)x, 0.0f}));
            ASSERT_TRUE(t.f.lane.getSplitPreviewForTest().has_value());
            const auto image = paintSoftware(t.f.lane);

            const int y = rect.getCentreY();
            // What the eye sees: the lane's background under the clip (the test image itself starts clear).
            const auto under = theme.colors.bg1.overlaidWith(without.getPixelAt(x, y));
            const auto ink = synth::ui::splitLineInkFor(juce::Colour(colour), under);
            const auto what = theme.name + " split " + juce::Colour(colour).toDisplayString(false);
            // A 1 px stroke on a pixel edge covers half of each neighbour.
            expectColour(theme.colors.bg1.overlaidWith(image.getPixelAt(x, y)),
                         under.overlaidWith(ink.withAlpha(0.45f)), what);
            EXPECT_GE(synth::ui::colourContrast(ink, under), 4.4f) << what;
        }
}

TEST(LiveSurfaceTrackColourTest, TheRenderToAudioGhostWearsTheColourOfTheRowItLandsOn) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        ThemedLane t(theme, TrackKind::Midi, kRed, kGreen);
        const auto audio = t.f.doc.addTrack(TrackKind::Audio, "Audio");
        t.f.doc.setTrackColour(audio, kNavy);
        const auto clip = t.f.doc.addClip(t.tracks[0], 4.0, 4.0, "");
        t.f.lane.renderableTracks = [](const std::vector<synth::TrackId>& ids) { return ids; };
        t.f.lane.onRenderToAudioRequested = [](std::vector<synth::ui::RenderSpan>) {};
        t.f.lane.refreshFromDoc();
        const auto empty = paintSoftware(t.f.lane);
        const auto from = centreOf(t.f.lane.getClipRect(clip));
        const juce::Point<float> to(from.x, (float)t.clipRect(2, 4.0, 4.0).getCentreY());
        t.f.lane.mouseDown(leftClick(t.f.lane, from));
        t.f.lane.mouseDrag(leftDrag(t.f.lane, to, from));
        const auto ghost = t.clipRect(2, 4.0, 4.0);
        const juce::Point<int> probe(ghost.getRight() - 8, ghost.getY() + 4); // clear of its label
        expectColour(paintSoftware(t.f.lane).getPixelAt(probe.x, probe.y),
                     empty.getPixelAt(probe.x, probe.y).overlaidWith(juce::Colour(kNavy).withAlpha(0.22f)),
                     theme.name + " render ghost");
    }
}

// The roll colours notes by velocity and scale, not by track (NoteColour.h): its live and half-drawn notes do too.
TEST(LiveSurfaceTrackColourTest, ThePianoRollsLiveAndDrawnNotesWearTheNoteColour) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        ThemedLane t(theme, TrackKind::Midi, kRed, kGreen);
        const auto clip = t.f.doc.addClip(t.tracks[0], 0.0, 8.0, "");
        TimelineViewState rollView;
        synth::ui::PianoRollComponent roll(rollView);
        roll.setLookAndFeel(&t.lf);
        roll.setTimelineDoc(&t.f.doc);
        roll.setSize(900, 300);
        roll.openClip(clip);
        const auto empty = paintSoftware(roll);

        auto& layer = t.f.lane.getLiveMidiTakes();
        layer.attachPianoRoll(&roll);
        synth::TakeClip take;
        take.track = t.tracks[0];
        take.length = 8.0;
        take.notes.push_back({2.0, 2.0, 60, 90, 1, false});
        layer.show({take});
        synth::MidiNote committed;
        committed.pitch = 60;
        committed.velocity = 90;
        const auto paint = roll.notePaintFor(committed);
        const juce::Point<int> probe((int)roll.beatToX(3.0), roll.yForPitch(60) + (int)roll.getPixelsPerSemitone() / 2);
        expectColour(paintSoftware(roll).getPixelAt(probe.x, probe.y),
                     empty.getPixelAt(probe.x, probe.y).overlaidWith(paint.fill.withMultipliedAlpha(0.7f)),
                     theme.name + " live roll note");
        layer.attachPianoRoll(nullptr);

        roll.setActiveTool(EditTool::Draw);
        const juce::Point<float> at((float)roll.beatToX(5.0) + 2.0f, (float)probe.y);
        roll.mouseDown(leftClick(roll, at));
        committed.velocity = 100;
        const juce::Point<int> drawn((int)at.x + 4, probe.y);
        expectColour(paintSoftware(roll).getPixelAt(drawn.x, drawn.y),
                     empty.getPixelAt(drawn.x, drawn.y)
                         .overlaidWith(roll.notePaintFor(committed).fill.withMultipliedAlpha(0.5f)),
                     theme.name + " drawn roll note");
        roll.setLookAndFeel(nullptr);
    }
}
