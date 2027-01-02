// LiveMidiTakeLayerTests.cpp: a recording MIDI take's notes drawn over the clip lane. What it draws (the take's body
// and its notes, as the committed clip will place them), that a held note growing repaints only the sliver it grew
// by, and that clearing it at commit repaints the body it covered.
#include "TimelineClipLaneTestFixture.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/Timeline/TimelineClipLaneArea/LiveMidiTakeLayer.h"

namespace {

synth::TakeClip takeOn(synth::TrackId track, double heldLength) {
    synth::TakeClip take;
    take.track = track;
    take.notes.push_back({1.25, 0.5, 60, 100, 1, false});
    take.notes.push_back({2.0, heldLength, 67, 100, 1, true});
    return synth::takeClip(track, take.notes, 1.0 / 32.0);
}

// The take as the recorder's preview makes it with the playhead at `playhead`.
synth::TakeClip takeAt(synth::TrackId track, double playhead) {
    auto take = takeOn(track, std::max(playhead - 2.0, 0.05));
    take.liveEnd = playhead;
    return take;
}

juce::Image paintSoftware(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, true);
    return image;
}

int litPixelsInColumn(const juce::Image& image, int x, int yFrom, int yTo) {
    int lit = 0;
    for (int y = yFrom; y < yTo; ++y)
        if (image.getPixelAt(x, y).getAlpha() > 0)
            ++lit;
    return lit;
}

} // namespace

TEST(LiveMidiTakeLayerTest, DrawsTheTakeOverItsTrackRow) {
    ClipLaneFixture f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Keys");
    auto& layer = f.lane.getLiveMidiTakes();
    layer.show({takeOn(track, 0.5)});

    EXPECT_EQ(layer.getBounds(), f.lane.getLocalBounds()) << "the layer covers the lane";
    bool clicks = true, childClicks = true;
    layer.getInterceptsMouseClicks(clicks, childClicks);
    EXPECT_FALSE(clicks) << "the layer never takes a click from the lane";
    ASSERT_EQ(layer.getTakes().size(), 1u);

    const auto image = paintSoftware(layer);
    const auto body = TimelineClipLaneArea::computeClipRect(f.state, f.lane.getRowLayout(), 0, 1.0, 2.0);
    EXPECT_GT(litPixelsInColumn(image, body.getX() + 4, body.getY(), body.getBottom()), 0) << "the body is drawn";
    EXPECT_EQ(litPixelsInColumn(image, body.getRight() + 20, 0, f.lane.getHeight()), 0) << "nothing past the take";
}

TEST(LiveMidiTakeLayerTest, AHeldNoteGrowingRepaintsOnlyTheSliverItGrewBy) {
    ClipLaneFixture f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Keys");
    auto& layer = f.lane.getLiveMidiTakes();
    layer.show({takeOn(track, 0.4)}); // body [1, 3)
    const int repaintsBefore = layer.getRepaintCountForTest();

    layer.show({takeOn(track, 0.6)}); // 0.2 beat longer = 8 px at 40 px/beat, same body
    ASSERT_EQ(layer.getRepaintCountForTest(), repaintsBefore + 1);
    const auto dirty = layer.getLastDirtyForTest();
    EXPECT_LE(dirty.getWidth(), 8 + 2 * 2 + 2) << "only the grown part plus the line's edge";
    EXPECT_LE(dirty.getHeight(), 5);
    EXPECT_GE(dirty.getRight(), (int)f.state.beatToX(2.6));

    layer.show({takeOn(track, 0.6)});
    EXPECT_EQ(layer.getRepaintCountForTest(), repaintsBefore + 1) << "an unchanged take repaints nothing";
}

// The box's right edge is the playhead, not the next whole beat: it moves with every frame and repaints the strip it
// grew by.
TEST(LiveMidiTakeLayerTest, TheBoxEdgeFollowsThePlayheadAndRepaintsOnlyWhatItGrewBy) {
    ClipLaneFixture f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Keys");
    auto& layer = f.lane.getLiveMidiTakes();
    layer.show({takeAt(track, 2.3)});
    const auto row = f.lane.getRowLayout();
    const auto boxAt = [&](double end) {
        return TimelineClipLaneArea::computeClipRect(f.state, row, 0, 1.0, end - 1.0);
    };
    EXPECT_EQ(layer.getTakes()[0].liveEnd, 2.3);
    const int before = layer.getRepaintCountForTest();

    layer.show({takeAt(track, 2.4)}); // 0.1 beat = 4 px; still inside the whole beat the old box rounded up to
    ASSERT_EQ(layer.getRepaintCountForTest(), before + 1) << "the edge moved without waiting for a beat line";
    const auto dirty = layer.getLastDirtyForTest();
    EXPECT_EQ(dirty.getRight() - 1, boxAt(2.4).getRight()) << "the repaint reaches the new edge";
    EXPECT_LE(dirty.getWidth(), 4 + 4 + 2) << "only the strip it grew by, not the 60 px body";
    EXPECT_GE(dirty.getX(), boxAt(2.3).getRight() - 5);

    // Drawn: pixels up to the new edge, none past it.
    const auto image = paintSoftware(layer);
    const auto edge = boxAt(2.4);
    EXPECT_GT(litPixelsInColumn(image, edge.getRight() - 1, edge.getY(), edge.getBottom()), 0);
    EXPECT_EQ(litPixelsInColumn(image, edge.getRight() + 3, edge.getY(), edge.getBottom()), 0);

    layer.show({takeAt(track, 3.9)});
    EXPECT_GE(layer.getLastDirtyForTest().getRight(), boxAt(3.9).getRight()) << "a long jump repaints what it covered";
}

TEST(LiveMidiTakeLayerTest, ClearAtCommitRepaintsTheBodyAndDrawsNothing) {
    ClipLaneFixture f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Keys");
    auto& layer = f.lane.getLiveMidiTakes();
    layer.show({takeOn(track, 0.5)});
    const auto body = TimelineClipLaneArea::computeClipRect(f.state, f.lane.getRowLayout(), 0, 1.0, 2.0);
    layer.clear();
    EXPECT_TRUE(layer.getTakes().empty());
    EXPECT_TRUE(layer.getLastDirtyForTest().contains(body));
    const auto image = paintSoftware(layer);
    EXPECT_EQ(litPixelsInColumn(image, body.getX() + 4, body.getY(), body.getBottom()), 0);
}

// At Stop the take's strip turns into the clip over a fade: the frame after the commit still shows the strip.
TEST(LiveMidiTakeLayerTest, TheTakeFadesIntoTheClipItLandsAs) {
    struct AnimateOffScreen {
        AnimateOffScreen() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
        ~AnimateOffScreen() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(false); }
    } animate;
    ClipLaneFixture f;
    struct Ground : juce::Component {
        void paint(juce::Graphics& g) override { g.fillAll(juce::Colours::darkgrey); }
    } ground; // the panel's background, which the lane itself does not paint
    ground.setSize(f.lane.getWidth() + 30, f.lane.getHeight() + 20);
    ground.setVisible(true);
    ground.addAndMakeVisible(f.lane);
    f.lane.setTopLeftPosition(30, 20);
    const auto track = f.doc.addTrack(TrackKind::Midi, "Keys");
    auto& layer = f.lane.getLiveMidiTakes();
    layer.land([] {});
    EXPECT_FALSE(layer.isLandingForTest()) << "no take, nothing to fade";

    layer.show({takeOn(track, 0.5)});
    const auto before = paintSoftware(ground);
    const auto body = TimelineClipLaneArea::computeClipRect(f.state, f.lane.getRowLayout(), 0, 1.0, 2.0);
    bool committed = false;
    layer.land([&] {
        EXPECT_EQ(layer.getTakes().size(), 1u) << "pictured with the take still drawn";
        f.doc.addClip(track, 1.0, 2.0, "Take");
        committed = true;
    });
    EXPECT_TRUE(committed);
    EXPECT_TRUE(layer.getTakes().empty());
    ASSERT_TRUE(layer.isLandingForTest());
    const auto at = juce::Point<int>(30 + body.getX() + 6, 20 + body.getBottom() - 6);
    // The most any colour channel moved there. Blending the picture back may round a shade by one.
    const auto movedFromBefore = [&] {
        const auto now = paintSoftware(ground).getPixelAt(at.x, at.y), was = before.getPixelAt(at.x, at.y);
        return std::max({std::abs(now.getRed() - was.getRed()), std::abs(now.getGreen() - was.getGreen()),
                         std::abs(now.getBlue() - was.getBlue())});
    };
    EXPECT_LE(movedFromBefore(), 1);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(layer.isLandingForTest());
    EXPECT_GT(movedFromBefore(), 4) << "then the clip shows";
    ground.removeChildComponent(&f.lane);
}

TEST(LiveMidiTakeLayerTest, FeedIsPulledOnRefreshAndATakeOnAMissingTrackDrawsNothing) {
    ClipLaneFixture f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Keys");
    auto& layer = f.lane.getLiveMidiTakes();
    int pulls = 0;
    layer.setFeed([&] {
        ++pulls;
        return std::vector<synth::TakeClip>{takeOn(synth::TrackId{track.value + 99}, 0.5)};
    });
    layer.refresh();
    EXPECT_EQ(pulls, 1);
    EXPECT_EQ(layer.getRepaintCountForTest(), 0) << "a take whose track is gone has nothing to show";
}

// The piano roll draws the take only while the clip it has open is on a track the take records into.
TEST(LiveMidiTakeLayerTest, ThePianoRollDrawsTheTakeOnlyForItsOpenClipsTrack) {
    ClipLaneFixture f;
    const auto keys = f.doc.addTrack(TrackKind::Midi, "Keys");
    const auto bass = f.doc.addTrack(TrackKind::Midi, "Bass");
    const auto clip = f.doc.addClip(keys, 8.0, 4.0, "Earlier");
    TimelineViewState rollView;
    synth::ui::PianoRollComponent roll(rollView);
    roll.setTimelineDoc(&f.doc);
    roll.setSize(900, 300);
    roll.openClip(clip);
    ASSERT_TRUE(roll.isOpen());

    auto& layer = f.lane.getLiveMidiTakes();
    layer.attachPianoRoll(&roll);
    layer.show({takeOn(keys, 0.5)});
    EXPECT_EQ(layer.getRollNoteCountForTest(), 2) << "the open clip is on the recording track";

    layer.show({takeOn(bass, 0.5)});
    EXPECT_EQ(layer.getRollNoteCountForTest(), 0) << "another track's take stays off the roll";

    layer.show({takeOn(keys, 0.5)});
    layer.clear();
    EXPECT_EQ(layer.getRollNoteCountForTest(), 0) << "commit clears the roll too";
    layer.attachPianoRoll(nullptr);
}
