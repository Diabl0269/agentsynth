// TimelineTrackHeaderNameFitTests.cpp -- the guard (bug kinds layout-overlap and sibling-gap): on every
// kind of header row, at the shortest and tallest row and both sides of the one-row threshold, in the narrowest and the
// default column, at the top level and four folders deep, the name label is at least as high as its font, keeps a
// minimum width, and no two visible children overlap. The M/S/R buttons never stretch into bars on a tall row.
#include "TrackHeaderFitHost.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TrackFolderIndent.h"
#include "UI/Timeline/TrackTakesButton.h"
#include <gtest/gtest.h>

using synth::TimelineDoc;
using synth::TrackKind;
using synth::ui::TimelinePanelComponent;
using synth::ui::TimelineTrackHeaderComponent;

namespace {

constexpr int kScrollbar = 8;          // the header list's scrollbar takes this from every row
constexpr int kNameMinWidth = 48;      // a plain row
constexpr int kNameBesideBothMin = 44; // beside both the Takes icon and the warning mark
constexpr int kDeepWithExtrasMin = 22; // four folders deep beside the Takes icon or the warning mark
constexpr float kLegibleFont = 12.0f;
constexpr int kTallest = 672; // 56 px at the largest zoom (3) and row height (4)

struct Case {
    TrackKind kind;
    bool bound;
    bool takes;
    bool audioInProject;
};

juce::String overlaps(TimelineTrackHeaderComponent& header) {
    juce::String problems;
    std::vector<juce::Component*> shown;
    for (auto* child : header.getChildren()) {
        const auto id = child->getComponentID();
        // The resize strip and the input dot are laid over the row on purpose.
        if (child->isVisible() && !child->getBounds().isEmpty() && id != "trackHeightHandle" &&
            id != "trackActivityDot")
            shown.push_back(child);
    }
    for (size_t i = 0; i < shown.size(); ++i) {
        if (!header.getLocalBounds().contains(shown[i]->getBounds()))
            problems << shown[i]->getComponentID() << " leaves the header; ";
        for (size_t j = i + 1; j < shown.size(); ++j)
            if (shown[i]->getBounds().intersects(shown[j]->getBounds()))
                problems << shown[i]->getComponentID() << " overlaps " << shown[j]->getComponentID() << "; ";
    }
    return problems;
}

} // namespace

TEST(TimelineTrackHeaderNameFit, EveryRowKindKeepsAReadableNameAtEveryHeightWidthAndDepth) {
    const std::vector<Case> cases = {{TrackKind::Midi, true, false, false},     {TrackKind::Midi, false, false, true},
                                     {TrackKind::Audio, true, false, true},     {TrackKind::Audio, true, true, true},
                                     {TrackKind::Audio, false, true, true},     {TrackKind::Folder, true, false, true},
                                     {TrackKind::Automation, true, false, true}};
    for (const auto& c : cases) {
        TimelineDoc doc;
        const auto id = doc.addTrack(c.kind, "Vocal");
        if (c.audioInProject && c.kind != TrackKind::Audio)
            doc.addTrack(TrackKind::Audio, "Other");
        if (c.bound)
            doc.setTrackBinding(id, "node-1");
        trackheaderfit::EverythingHost host;
        TimelineTrackHeaderComponent header(doc, id, &host);
        for (const int column : {TimelinePanelComponent::kMinTrackHeaderWidth, 240})
            for (const int depth : {0, 4})
                for (const int height : {14, 28, 43, 44, 56, kTallest}) {
                    // Folder and section rows have one fixed height; a fold is the only thing that shrinks them.
                    if ((c.kind == TrackKind::Folder && height != 56) ||
                        (c.kind == TrackKind::Automation && (height != 56 || depth != 0)))
                        continue;
                    const int rowHeight =
                        c.kind == TrackKind::Folder ? 32 : (c.kind == TrackKind::Automation ? 26 : height);
                    const int right = column - kScrollbar;
                    const int indent = synth::ui::folderIndentPx((float)depth, right);
                    header.setBounds(indent, 0, right - indent, rowHeight);
                    header.refreshFromDoc();
                    if (c.takes) {
                        header.getTakesButton().setTakes(3, false, "Vocal", {});
                        header.getTakesButton().setShown(true);
                        header.resized();
                    }
                    const juce::String where = "kind " + juce::String((int)c.kind) + (c.bound ? "" : " unbound") +
                                               (c.takes ? " with takes" : "") + " at column " + juce::String(column) +
                                               ", depth " + juce::String(depth) + ", height " + juce::String(rowHeight);
                    auto& name = header.getNameLabel();
                    EXPECT_GE(name.getHeight(), juce::roundToInt(name.getFont().getHeight())) << where;
                    EXPECT_GE(name.getFont().getHeight(), kLegibleFont) << where;
                    const bool extras = c.takes || (!c.bound && c.kind != TrackKind::Folder);
                    const int plain = c.takes && !c.bound ? kNameBesideBothMin : kNameMinWidth;
                    EXPECT_GE(name.getWidth(), depth == 0 ? plain : (extras ? kDeepWithExtrasMin : kNameMinWidth))
                        << where;
                    EXPECT_EQ(overlaps(header), juce::String()) << where;
                    if (c.kind == TrackKind::Midi || c.kind == TrackKind::Audio) {
                        EXPECT_LE(header.getMuteButton().getHeight(), 25) << where;
                        EXPECT_LE(header.getSoloButton().getHeight(), 25) << where;
                        EXPECT_LE(header.getArmButton().getHeight(), 25) << where;
                        EXPECT_LE(header.getBindingChip().getHeight(), 21) << where;
                    }
                }
    }
}

// No width between the narrowest and the widest column starves a plain name, and at rest the kind badge is whole or
// gone, never half.
TEST(TimelineTrackHeaderNameFit, EveryColumnWidthKeepsTheNameItsMinimumAndTheBadgeWholeOrGone) {
    for (const bool audio : {false, true})
        for (const int height : {14, 56}) {
            TimelineDoc doc;
            const auto id = doc.addTrack(TrackKind::Midi, "Vocal");
            if (audio)
                doc.addTrack(TrackKind::Audio, "Other");
            doc.setTrackBinding(id, "node-1");
            trackheaderfit::EverythingHost host;
            TimelineTrackHeaderComponent header(doc, id, &host);
            for (int column = TimelinePanelComponent::kMinTrackHeaderWidth;
                 column <= TimelinePanelComponent::kMaxTrackHeaderWidth; ++column)
                for (int depth = 0; depth <= synth::ui::kMaxIndentedFolderDepth; ++depth) {
                    const int right = column - kScrollbar;
                    const int indent = synth::ui::folderIndentPx((float)depth, right);
                    header.setBounds(indent, 0, right - indent, height);
                    header.refreshFromDoc();
                    const juce::String where = juce::String(audio ? "audio" : "midi") + " project, column " +
                                               juce::String(column) + ", depth " + juce::String(depth) + ", height " +
                                               juce::String(height);
                    ASSERT_GE(header.getNameLabel().getWidth(), kNameMinWidth) << where;
                    const int badge = header.getKindBadgeBoundsForTest().getWidth();
                    ASSERT_TRUE(badge == 0 || badge == 20) << badge << " px badge, " << where;
                }
        }
}

// M, S and R stand in one column down the list: on every kind of track row, nested or not.
TEST(TimelineTrackHeaderNameFit, MuteSoloAndArmLineUpDownTheColumn) {
    for (const bool audio : {true, false})
        for (const int column : {TimelinePanelComponent::kMinTrackHeaderWidth, 216, 240}) {
            TimelineDoc doc;
            const auto midi = doc.addTrack(TrackKind::Midi, "Keys");
            const auto other = doc.addTrack(audio ? TrackKind::Audio : TrackKind::Midi, "Other");
            trackheaderfit::EverythingHost host;
            TimelineTrackHeaderComponent top(doc, midi, &host), nested(doc, other, &host);
            const int indent = synth::ui::folderIndentPx(4.0f, column);
            top.setBounds(0, 0, column, 56);
            nested.setBounds(indent, 56, column - indent, 56);
            const auto muteRight = [](TimelineTrackHeaderComponent& h) {
                return h.getX() + h.getMuteButton().getRight();
            };
            EXPECT_EQ(muteRight(top), muteRight(nested)) << column;
            EXPECT_EQ(top.getMuteButton().getWidth(), nested.getMuteButton().getWidth()) << column;
        }
}

// The sibling rows: an automation lane's header at its smallest (12 px) still shows its parameter name whole.
TEST(TimelineTrackHeaderNameFit, ALaneHeaderKeepsItsNameWholeAtEveryRowHeight) {
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Midi, "Bass");
    const auto lane = doc.addLane(track, "node-1", "cutoff", {});
    synth::ui::AutomationLaneHeaderComponent header(doc, lane, nullptr, nullptr, nullptr);
    for (const int column : {TimelinePanelComponent::kMinTrackHeaderWidth, 240})
        for (const int height : {12, 20, 27, 28, 40, 160}) {
            header.setBounds(0, 0, column - kScrollbar, height);
            auto& name = header.getNameButton();
            EXPECT_GE((float)name.getHeight(), synth::ui::LaneNameButton::kFontSize) << column << " x " << height;
            EXPECT_GE(name.getWidth(), juce::jmin(name.getPreferredWidth(), kNameMinWidth))
                << column << " x " << height;
            juce::String problems;
            for (auto* a : header.getChildren())
                for (auto* b : header.getChildren())
                    if (a < b && a->isVisible() && b->isVisible() && a->getBounds().intersects(b->getBounds()))
                        problems << a->getName() << "/" << a->getComponentID() << " overlaps " << b->getName() << "/"
                                 << b->getComponentID() << "; ";
            EXPECT_EQ(problems, juce::String()) << column << " x " << height;
        }
}
