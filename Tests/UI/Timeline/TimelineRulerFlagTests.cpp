// The ruler's flag row: tempo flags and song markers never cover each other or a bar number, each starts on its beat
// at every zoom, a crowded one shortens and keeps its stem, and clicks land on what is painted.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "Transport/TransportService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <vector>

using synth::TempoPosition;

namespace {
class Ruler : public synth::ui::TimelineRulerComponent {
public:
    using synth::ui::TimelineRulerComponent::TimelineRulerComponent;
    int markerMenus = 0;

protected:
    void openMarkerContextMenu(synth::MarkerId) override { ++markerMenus; }
};

// Several changes inside bar 3, one on each of the next bars, meters, and markers on shared and nearby beats.
struct Rig {
    synth::TransportService transport;
    synth::TimelineDoc doc;
    synth::ui::TimelineViewState view;
    Ruler ruler{view};

    Rig() {
        transport.prepare(48000.0, 512);
        view.pixelsPerBeat = 24.0;
        ruler.setSize(1600, 35);
        synth::TempoChangeList changes;
        changes.put({2, 92.24, 0, 0});
        changes.put({2, 140.0, 0, 0, false, 1.0});
        changes.put({2, 200.0, 0, 0, true, 1.5});
        changes.put({3, 140.0, 7, 8});
        changes.put({4, 75.5, 0, 0, true});
        changes.put({5, 0.0, 3, 4});
        transport.setTempoChanges(changes);
        ruler.setTransport(&transport);
        ruler.setTimelineDoc(&doc);
        ruler.adoptTempoChips();
        doc.addMarker(8.0, "Verse with a long name", 0xffE0A33D);
        doc.addMarker(9.25, "Drop", 0xff44AA88);
        doc.addMarker(28.0, "Outro", 0xff44AA88);
        ruler.syncMarkerColours();
    }

    std::vector<juce::Rectangle<float>> flags() const {
        std::vector<juce::Rectangle<float>> all;
        for (const auto& chip : ruler.drawnTempoChips())
            all.push_back(chip.bounds);
        for (const auto& flag : ruler.buildMarkerFlags())
            all.push_back(flag.bounds);
        return all;
    }
    void expectClear(const juce::String& where) const {
        const auto all = flags();
        for (std::size_t i = 0; i < all.size(); ++i) {
            EXPECT_GE(all[i].getY(), synth::ui::rulerLabelRowHeight(35)) << where << ": below the bar numbers";
            for (std::size_t j = i + 1; j < all.size(); ++j)
                EXPECT_FALSE(all[i].getWidth() > 0.0f && all[j].getWidth() > 0.0f && all[i].intersects(all[j]))
                    << where << ": " << all[i].toString() << " over " << all[j].toString();
        }
    }
    void zoom(double pixelsPerBeat) {
        view.pixelsPerBeat = pixelsPerBeat;
        ruler.viewChanged();
    }
    synth::ui::TimelineRulerComponent::TempoChip chipAt(TempoPosition position) const {
        for (const auto& chip : ruler.drawnTempoChips())
            if (chip.position == position)
                return chip;
        ADD_FAILURE() << "no flag there";
        return {};
    }
};
} // namespace

TEST(TimelineRulerFlagTest, NoTwoFlagsMeetAtAnyZoomAndEveryStemStaysOnItsBeat) {
    Rig rig;
    const auto& map = rig.transport.getTempoMap();
    for (const double ppb : {400.0, 100.0, 48.0, 24.0, 16.0, 9.0, 4.0, 2.0, 0.7}) {
        rig.zoom(ppb);
        const auto where = juce::String(ppb) + " px per beat";
        rig.expectClear(where);
        for (const auto& chip : rig.ruler.drawnTempoChips()) {
            EXPECT_NEAR(chip.anchorX, rig.view.beatToX(map.beatOf(chip.position)), 0.01) << where;
            EXPECT_NEAR(chip.bounds.getX(), chip.anchorX, 0.01) << where << ": a tempo flag starts on its beat";
        }
    }
}

TEST(TimelineRulerFlagTest, ACrowdedFlagDropsTheGlyphThenCutsTheTextThenKeepsItsStem) {
    Rig rig;
    rig.zoom(100.0);
    const auto roomy = rig.chipAt({2, 0.0});
    EXPECT_EQ(roomy.shown, "92.24");
    EXPECT_TRUE(roomy.glyph);
    rig.zoom(52.0);
    const auto tighter = rig.chipAt({2, 0.0});
    EXPECT_EQ(tighter.shown, "92.24");
    EXPECT_FALSE(tighter.glyph) << "the glyph goes first";
    rig.zoom(42.0);
    EXPECT_TRUE(rig.chipAt({2, 0.0}).shown.endsWith(juce::String::charToString(0x2026)));
    rig.zoom(8.0);
    const auto narrow = rig.chipAt({2, 0.0});
    EXPECT_EQ(narrow.shown, juce::String());
    EXPECT_GT(narrow.bounds.getWidth(), 0.0f);
}

TEST(TimelineRulerFlagTest, AMarkerOnATempoChangesBeatSitsJustAfterItAndLongNamesShorten) {
    Rig rig;
    rig.zoom(48.0);
    const auto tempo = rig.chipAt({2, 0.0});
    const auto markers = rig.ruler.buildMarkerFlags();
    ASSERT_EQ(markers.size(), 3u);
    EXPECT_FLOAT_EQ(markers[0].anchorX, tempo.anchorX);
    EXPECT_GT(markers[0].bounds.getX(), tempo.bounds.getRight());
    EXPECT_LT(markers[0].bounds.getRight(), (float)rig.view.beatToX(9.0));
    EXPECT_NE(markers[0].shown, markers[0].text);
    EXPECT_EQ(markers[2].shown, "Outro") << "with room it shows in full";
}

TEST(TimelineRulerFlagTest, ClicksLandOnWhatIsPaintedAndTheRestOfTheRowStillScrubs) {
    Rig rig;
    for (const double ppb : {48.0, 16.0}) {
        rig.zoom(ppb);
        for (const auto& chip : rig.ruler.drawnTempoChips())
            EXPECT_EQ(rig.ruler.tempoChipAt(chip.bounds.getCentre()), chip.position) << ppb;
        for (const auto& flag : rig.ruler.buildMarkerFlags())
            if (flag.bounds.getWidth() > 0.0f)
                EXPECT_EQ(rig.ruler.markerAt(flag.bounds.getCentre()), flag.id) << ppb;
    }
    rig.zoom(48.0);
    const auto marker = rig.ruler.buildMarkerFlags().front();
    rig.ruler.mouseDown(makeClickEvent(rig.ruler, marker.bounds.getCentre(), juce::ModifierKeys::rightButtonModifier));
    EXPECT_EQ(rig.ruler.markerMenus, 1);
    const juce::Point<float> empty((float)rig.view.beatToX(30.0), 28.0f);
    EXPECT_FALSE(rig.ruler.tempoChipAt(empty).has_value());
    const int seeks = rig.ruler.getSeekPostCountForTest();
    rig.ruler.mouseDown(makeClickEvent(rig.ruler, empty, juce::ModifierKeys::leftButtonModifier));
    EXPECT_EQ(rig.ruler.getSeekPostCountForTest(), seeks + 1);
}

TEST(TimelineRulerFlagTest, HoveringTellsTheWholeStory) {
    Rig rig;
    rig.zoom(16.0);
    const auto dot = " " + juce::String::charToString(0x00b7) + " ";
    const auto hover = [&rig](juce::Point<float> at) {
        rig.ruler.mouseMove(makeClickEvent(rig.ruler, at, juce::ModifierKeys()));
        return rig.ruler.getTooltip();
    };
    EXPECT_EQ(hover(rig.chipAt({2, 1.5}).bounds.getCentre()), "200 bpm" + dot + "glides here from 140");
    EXPECT_EQ(hover(rig.chipAt({3, 0.0}).bounds.getCentre()), "140 bpm" + dot + "7/8");
    const auto verse = rig.ruler.buildMarkerFlags().front();
    ASSERT_NE(verse.shown, verse.text);
    EXPECT_EQ(hover(verse.bounds.getCentre()), verse.text);
    EXPECT_EQ(hover({(float)rig.view.beatToX(30.0), 28.0f}), juce::String());
}

// A flag that changes size on a zoom or an edit eases there, and no frame of the way covers another flag.
TEST(TimelineRulerFlagTest, FlagsEaseToTheirNewRoomWithoutEverMeeting) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    Rig rig;
    rig.zoom(8.0);
    rig.ruler.stepFlagMotionForTest(1000.0);
    const auto narrow = rig.chipAt({2, 1.5}).bounds.getWidth();
    rig.zoom(48.0);
    EXPECT_NEAR(rig.chipAt({2, 1.5}).bounds.getWidth(), narrow, 0.01f) << "it starts from where it is drawn";
    for (int frame = 0; frame < 12; ++frame) {
        rig.ruler.stepFlagMotionForTest(16.0);
        rig.expectClear("zooming in, frame " + juce::String(frame));
    }
    EXPECT_GT(rig.chipAt({2, 1.5}).bounds.getWidth(), narrow);
    rig.zoom(16.0);
    rig.expectClear("zooming out, first frame");

    // A change added right after another: the earlier flag draws back and the new one waits for it.
    rig.zoom(48.0);
    rig.ruler.stepFlagMotionForTest(1000.0);
    auto changes = rig.transport.getDocumentState().changes;
    changes.put({4, 90.0, 0, 0, false, 0.5});
    ASSERT_TRUE(rig.transport.setTempoChanges(changes));
    rig.ruler.syncTempoChips();
    for (int frame = 0; frame < 12; ++frame) {
        rig.ruler.stepFlagMotionForTest(16.0);
        rig.ruler.stepTempoChipFadesForTest(16.0);
        rig.expectClear("adding, frame " + juce::String(frame));
    }
    rig.ruler.removeTempoChange({4, 0.5});
    for (int frame = 0; frame < 12; ++frame) {
        rig.ruler.stepFlagMotionForTest(16.0);
        rig.ruler.stepTempoChipFadesForTest(16.0);
        rig.expectClear("removing, frame " + juce::String(frame));
    }
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(TimelineRulerFlagTest, AFlagKeepsOutOfThePunchTabs) {
    Rig rig;
    rig.zoom(24.0);
    ASSERT_TRUE(rig.transport.setPunch(8.0, 20.0, true));
    rig.ruler.syncPunchFlags();
    for (const auto& punch : rig.ruler.buildPunchFlags())
        for (const auto& flag : rig.flags())
            EXPECT_FALSE(flag.getWidth() > 0.0f && flag.intersects(punch.bounds)) << flag.toString();
}

// Regression test for FRO3491: a song marker's flag popped in and out; it fades through painted in-between steps.
TEST(TimelineRulerFlagTest, ASongMarkersFlagFadesInAndOutThroughPaintedSteps) {
    struct FullMotion { // a CI machine may have the OS animations off
        FullMotion() { synth::ui::setReducedMotionForTest(false); }
        ~FullMotion() { synth::ui::setReducedMotionForTest(std::nullopt); }
    } motion;
    Rig rig;
    const auto sync = [&] {
        rig.ruler.syncMarkerFades();
        rig.ruler.viewChanged();
    };
    sync();
    rig.ruler.stepMarkerFadesForTest(1000.0);
    rig.ruler.stepMarkerFadesForTest(0.0); // forced to animate before the edit
    const juce::Point<int> inside((int)rig.view.beatToX(48.0) + 4, 23);
    const auto painted = [&] {
        // A software image, read after the Graphics is gone: a native Windows image shows nothing before that.
        juce::Image image(juce::Image::ARGB, rig.ruler.getWidth(), rig.ruler.getHeight(), true,
                          juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            rig.ruler.paintEntireComponent(g, true);
        }
        return image.getPixelAt(inside.x, inside.y);
    };
    const auto bare = painted().getRed();
    const auto id = rig.doc.addMarker(48.0, "New", 0xffE0A33D);
    sync();
    std::vector<int> in{painted().getRed()};
    for (const double ms : {30.0, 90.0}) { // the clock is time since the edit, not a step
        rig.ruler.stepMarkerFadesForTest(ms);
        in.push_back(painted().getRed());
    }
    rig.ruler.stepMarkerFadesForTest(500.0);
    const auto full = painted().getRed();
    EXPECT_NEAR(in[0], bare, 2) << "it starts from nothing";
    EXPECT_GT(in[1], in[0]);
    EXPECT_GT(in[2], in[1]);
    EXPECT_GT(full, in[2]);

    rig.doc.removeMarker(id);
    sync();
    EXPECT_NEAR(painted().getRed(), full, 2) << "it is still there when the removal lands";
    EXPECT_FALSE(rig.ruler.markerAt(inside.toFloat()).isValid()) << "a leaving flag takes no click";
    rig.ruler.stepMarkerFadesForTest(50.0);
    const auto leaving = painted().getRed();
    EXPECT_LT(leaving, full);
    EXPECT_GT(leaving, bare);
    EXPECT_EQ(rig.ruler.drawnMarkerStems().size(), 4u) << "its lane stem fades with it";
    rig.ruler.stepMarkerFadesForTest(500.0);
    EXPECT_NEAR(painted().getRed(), bare, 2);
    EXPECT_EQ(rig.ruler.drawnMarkerStems().size(), 3u);
}
