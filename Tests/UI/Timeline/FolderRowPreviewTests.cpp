// FolderRowPreviewTests.cpp: the folder row's preview of its members (FolderRowPreview.h,
// docs/timeline/track-folders.md#the-folder-rows-preview). The lane layout and its overflow rule as plain geometry;
// then the real clip lane painted into a software image in every built-in theme, open and collapsed: each member's
// lane shows its own colour, a member's mute dims its lane and fades there (a frame between), and undo fades it back.
#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TrackFolders.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipColourGlide.h"
#include "UI/Timeline/TimelineClipLaneArea/FolderRowPreview.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackFolderFold.h"
#include <algorithm>
#include <gtest/gtest.h>

using synth::TrackId;
using synth::TrackKind;
using synth::ui::FolderPreviewLayout;
using synth::ui::layoutFolderPreview;

namespace {

const juce::Colour kRed = juce::Colour::fromRGB(230, 40, 40);
const juce::Colour kBlue = juce::Colour::fromRGB(40, 90, 235);

// A folder of `count` MIDI members, each with one clip of a few notes.
TrackId folderOf(synth::TimelineDoc& doc, int count, std::vector<TrackId>* members = nullptr) {
    std::vector<TrackId> ids;
    for (int i = 0; i < count; ++i) {
        const auto id = doc.addTrack(TrackKind::Midi, "Track " + juce::String(i + 1));
        doc.setTrackColour(id, (i % 2 == 0 ? kRed : kBlue).getARGB());
        const auto clip = doc.addClip(id, 0.0, 8.0, "Clip");
        for (int n = 0; n < 8; ++n) {
            synth::MidiNote note;
            note.startBeat = n;
            note.lengthBeats = 0.75;
            note.pitch = 48 + (n * 5) % 24;
            doc.addNote(clip, note);
        }
        ids.push_back(id);
    }
    if (members != nullptr)
        *members = ids;
    return doc.groupTracks(ids, "Folder", 0);
}

} // namespace

TEST(FolderRowPreviewLayout, EachMemberGetsALaneInTrackOrderInsideTheRow) {
    synth::TimelineDoc doc;
    std::vector<TrackId> members;
    const auto folder = folderOf(doc, 2, &members);
    const juce::Rectangle<int> row(0, 100, 600, 32);
    const auto layout = layoutFolderPreview(doc, folder, row);
    ASSERT_EQ(layout.lanes.size(), 2u);
    EXPECT_EQ(layout.overflow, 0);
    EXPECT_EQ(layout.lanes[0].tracks, std::vector<TrackId>{members[0]});
    EXPECT_EQ(layout.lanes[1].tracks, std::vector<TrackId>{members[1]});
    EXPECT_LT(layout.lanes[0].bounds.getBottom(), layout.lanes[1].bounds.getY() + 1) << "lanes do not overlap";
    for (const auto& lane : layout.lanes)
        EXPECT_TRUE(row.contains(lane.bounds));
}

TEST(FolderRowPreviewLayout, ThirtyMembersKeepTheRowAt32PxWithEightLanesAndPlusN) {
    synth::TimelineDoc doc;
    std::vector<TrackId> members;
    const auto folder = folderOf(doc, 30, &members);
    const juce::Rectangle<int> row(0, 0, 600, 32);
    const auto layout = layoutFolderPreview(doc, folder, row);
    ASSERT_EQ((int)layout.lanes.size(), synth::ui::kFolderPreviewMaxLanes);
    EXPECT_EQ(layout.overflow, 30 - (synth::ui::kFolderPreviewMaxLanes - 1)) << "the last lane carries the rest";
    EXPECT_EQ((int)layout.lanes.back().tracks.size(), layout.overflow);
    for (const auto& lane : layout.lanes) {
        EXPECT_GE(lane.bounds.getHeight(), 3) << "every lane still reads as a line of colour";
        EXPECT_TRUE(row.contains(lane.bounds));
    }
}

TEST(FolderRowPreviewLayout, AnEmptyFolderDrawsNoLanes) {
    synth::TimelineDoc doc;
    EXPECT_TRUE(layoutFolderPreview(doc, TrackId{}, {0, 0, 600, 32}).lanes.empty());
}

namespace {

/** A real panel and clip lane over a doc holding one folder of a red and a blue member. */
struct PreviewRig {
    synth::TimelineDoc doc;
    AppUndoManager undo;
    synth::ui::TimelinePanelComponent panel;
    std::vector<TrackId> members;
    TrackId folder;

    PreviewRig() {
        synth::ui::RestoredColourGlide::setAnimateOffScreenForTest(true);
        folder = folderOf(doc, 2, &members);
        panel.setSize(1200, 500);
        panel.setTimelineDoc(&doc);
        panel.setUndoManager(&undo);
        settle();
    }
    ~PreviewRig() {
        panel.setLookAndFeel(nullptr);
        synth::ui::RestoredColourGlide::setAnimateOffScreenForTest(false);
    }

    synth::ui::TimelineClipLaneArea& lane() { return panel.getClipLaneArea(); }
    void settle() { lane().getColourGlideForTest().glide.stepForTest(1000.0); }
    void stepMid() { lane().getColourGlideForTest().glide.stepForTest(60.0); }

    // The folder row in the lane's coordinates: the folder header's band, the lane's full width.
    juce::Rectangle<int> folderRow() {
        auto* header = panel.getTrackHeaderAt(0);
        const auto band = lane().getLocalArea(header, header->getLocalBounds());
        return {0, band.getY(), lane().getWidth(), band.getHeight()};
    }

    juce::Image paint() {
        juce::Image image(juce::Image::ARGB, lane().getWidth(), lane().getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        lane().paintEntireComponent(g, false);
        return image;
    }

    /** How strongly `colour`'s hue shows in `area` over the row's own fill: the sum, over pixels, of how much more
     *  each leans toward it than the row's empty right end (past every clip) does at the same height. */
    static double presenceOf(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour) {
        const juce::Image::BitmapData data(image, juce::Image::BitmapData::readOnly);
        const bool red = colour.getRed() > colour.getBlue();
        const auto lean = [red](juce::Colour c) {
            return red ? (int)c.getRed() - (int)c.getBlue() : (int)c.getBlue() - (int)c.getRed();
        };
        double sum = 0.0;
        for (int y = area.getY(); y < area.getBottom(); ++y) {
            const int empty = lean(data.getPixelColour(image.getWidth() - 3, y));
            for (int x = area.getX(); x < area.getRight(); ++x)
                sum += std::max(0, lean(data.getPixelColour(x, y)) - empty);
        }
        return sum;
    }
};

} // namespace

// Regression test for FRO2865: the folder row drew every member's clips as one bar in the folder's own colour.
TEST(FolderRowPreview, EachMembersLaneShowsItsOwnColourOpenAndCollapsedInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        for (const bool collapsed : {false, true}) {
            SCOPED_TRACE(theme.name + (collapsed ? " collapsed" : " open"));
            PreviewRig rig;
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            rig.panel.setLookAndFeel(&lf);
            if (collapsed)
                rig.doc.setFolderCollapsed(rig.folder, true);
            rig.settle();
            const auto row = rig.folderRow();
            ASSERT_GE(row.getHeight(), 20);
            const auto image = rig.paint();
            const auto top = row.withHeight(row.getHeight() / 2);
            const auto bottom = row.withTrimmedTop(row.getHeight() / 2);
            EXPECT_GT(PreviewRig::presenceOf(image, top, kRed), 3.0 * PreviewRig::presenceOf(image, top, kBlue))
                << "the first lane is the first member's red";
            EXPECT_GT(PreviewRig::presenceOf(image, bottom, kBlue), 3.0 * PreviewRig::presenceOf(image, bottom, kRed))
                << "the second lane is the second member's blue";
        }
    }
}

TEST(FolderRowPreview, AMembersMuteDimsItsLaneWithAFadeAndUndoFadesItBack) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name);
        PreviewRig rig;
        synth::theme::AppLookAndFeel lf;
        lf.applyTheme(theme);
        rig.panel.setLookAndFeel(&lf);
        rig.doc.setFolderCollapsed(rig.folder, true);
        rig.settle();
        const auto row = rig.folderRow();
        const auto top = row.withHeight(row.getHeight() / 2);
        const auto bottom = row.withTrimmedTop(row.getHeight() / 2);
        const double lit = PreviewRig::presenceOf(rig.paint(), top, kRed);
        const double other = PreviewRig::presenceOf(rig.paint(), bottom, kBlue);

        rig.undo.recordTimelineChange(rig.doc, [&] { rig.doc.setTrackMuted(rig.members[0], true); });
        rig.stepMid();
        const double fading = PreviewRig::presenceOf(rig.paint(), top, kRed);
        rig.settle();
        const double muted = PreviewRig::presenceOf(rig.paint(), top, kRed);
        EXPECT_LT(muted, lit * 0.6) << "a muted member's lane is dim";
        EXPECT_GT(fading, muted) << "with a frame between";
        EXPECT_LT(fading, lit);
        EXPECT_NEAR(PreviewRig::presenceOf(rig.paint(), bottom, kBlue), other, other * 0.02)
            << "the other member's lane is untouched";

        ASSERT_TRUE(rig.undo.undo());
        rig.stepMid();
        const double back = PreviewRig::presenceOf(rig.paint(), top, kRed);
        EXPECT_GT(back, muted);
        EXPECT_LT(back, lit);
        rig.settle();
        EXPECT_NEAR(PreviewRig::presenceOf(rig.paint(), top, kRed), lit, lit * 0.02);
    }
}

TEST(FolderRowPreview, TheFoldNeverDropsThePreviewFromTheRow) {
    PreviewRig rig;
    rig.panel.toggleFolderCollapsed(rig.folder);
    for (const float t : {0.25f, 0.5f, 0.75f, 1.0f}) {
        rig.panel.getFolderFoldForTest().stepForTest(t);
        const auto row = rig.folderRow();
        const auto image = rig.paint();
        EXPECT_GT(PreviewRig::presenceOf(image, row.withHeight(row.getHeight() / 2), kRed), 0.0) << "at " << t;
        EXPECT_GT(PreviewRig::presenceOf(image, row.withTrimmedTop(row.getHeight() / 2), kBlue), 0.0) << "at " << t;
    }
}

// Regression test for FRO3046: a folder row hidden in a collapsed folder still painted its lanes, a pixel high each,
// over the clips of the row below.
TEST(FolderRowPreview, AHiddenOrClosingRowPaintsNothingOverTheNextRow) {
    synth::TimelineDoc doc;
    const auto folder = folderOf(doc, 12);
    const auto& tracks = doc.getTracks();
    const auto at = std::find_if(tracks.begin(), tracks.end(), [&](const auto& t) { return t.id == folder; });
    ASSERT_NE(at, tracks.end());
    const int index = (int)(at - tracks.begin());
    synth::ui::FolderPreviewSource source;
    source.xSpan = [](double, double) { return juce::Range<int>(0, 200); };
    source.clipColour = [](const synth::Track&, int, const synth::Clip&) { return kRed; };
    source.labelInk = juce::Colours::white;
    source.labelFill = juce::Colours::black;
    for (const int height : {0, 1, 6, 32}) {
        const juce::Rectangle<int> row(0, 20, 200, height);
        juce::Image image(juce::Image::ARGB, 200, 80, true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            synth::ui::paintFolderRowPreview(g, doc, index, row, source);
        }
        int outside = 0, inside = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                if (image.getPixelAt(x, y).getAlpha() > 0)
                    ++(row.contains(x, y) ? inside : outside);
        EXPECT_EQ(outside, 0) << "a row " << height << " px high";
        if (height == 32)
            EXPECT_GT(inside, 0) << "an open row still shows its members";
    }
}
