// The clip lanes' side of a pattern copy: a clip made by a card's button grows out of that button and an undo sends it
// back there, a clip dragged onto a card is copied and not moved, Esc and leaving put the light out, and a dragged
// pattern lights only a track it can land on. Kinds: motion-origin, drag-no-cancel, preview-vs-commit.
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipSequencerLink.h"

namespace {

struct LinkRig : ClipLaneFixture {
    juce::Component window;
    juce::Component button;
    synth::TrackId track = doc.addTrack(TrackKind::Midi, "Drums");
    synth::TrackId audio = doc.addTrack(TrackKind::Audio, "Vocal");

    LinkRig() {
        window.setSize(1200, 800);
        window.addAndMakeVisible(button);
        window.addAndMakeVisible(lane);
        lane.setTopLeftPosition(0, 400);
        button.setBounds(600, 100, 120, 24);
        lane.refreshFromDoc();
        lane.getClipGlideForTest().forceAnimateForTest(true);
        lane.getEnterExitForTest().forceAnimateForTest(true);
    }
    ClipId addClip(double start) {
        ClipId clip;
        undo.recordTimelineChange(doc, [&] {
            clip = doc.addClip(track, start, 4.0, "Beat");
            doc.addNote(clip, makeNote(0.0, 36));
        });
        lane.refreshFromDoc();
        return clip;
    }
    synth::ui::ClipSequencerLink& link() { return lane.sequencerLink(); }
    juce::Point<float> middleOf(ClipId clip) { return centreOf(lane.getClipRect(clip)); }
};

} // namespace

TEST(ClipSequencerLink, RestingRectIsWhereTheLaneDrawsTheClip) {
    LinkRig r;
    const auto clip = r.addClip(2.0);
    EXPECT_EQ(r.link().restingRect(clip), r.lane.getClipRect(clip));
    EXPECT_TRUE(r.link().restingRect(ClipId{9999}).isEmpty());
}

// The button is only asked where it is while it is on screen, which a test window never is: the origin is set by hand.
TEST(ClipSequencerLink, AnUndoneClipShrinksTowardTheButtonItGrewOutOf) {
    LinkRig r;
    const auto clip = r.addClip(2.0);
    const juce::Rectangle<float> from(600.0f, -300.0f, 120.0f, 24.0f);
    r.lane.getEnterExitForTest().setGrowOrigin(clip.value, [from] { return std::optional(from); });
    r.lane.getClipGlideForTest().stepForTest(1000.0);

    ASSERT_TRUE(r.undo.undo());
    r.lane.refreshFromDoc();

    ASSERT_EQ(r.lane.getEnterExitForTest().ghosts().size(), 1u);
    ASSERT_TRUE(r.lane.getEnterExitForTest().ghosts()[0].toward.has_value());
    EXPECT_EQ(*r.lane.getEnterExitForTest().ghosts()[0].toward, from);

    r.lane.getEnterExitForTest().stepForTest(1000.0);
    ASSERT_TRUE(r.undo.redo());
    r.lane.refreshFromDoc();
    const auto drawn = r.lane.getDrawnClipRectForTest(clip);
    EXPECT_LT(drawn.getY(), r.lane.getClipRect(clip).getY()) << "it comes out of the button again";
    r.lane.getClipGlideForTest().stepForTest(1000.0);
    EXPECT_EQ(r.lane.getDrawnClipRectForTest(clip), r.lane.getClipRect(clip));
}

TEST(ClipSequencerLink, AClipLetGoOnACardIsCopiedAndStaysWhereItWas) {
    LinkRig r;
    const auto clip = r.addClip(2.0);
    int dropped = 0;
    bool lit = false;
    r.link().clipOver = [&](ClipId, std::optional<juce::Point<int>> screen) { return lit = screen.has_value(); };
    r.link().clipDropped = [&](ClipId id, juce::Point<int>) {
        EXPECT_EQ(id, clip);
        ++dropped;
    };
    const auto from = r.middleOf(clip);
    const juce::Point<float> card(from.x + 200.0f, -120.0f);
    r.undo.clearUndoHistory();

    r.lane.mouseDown(leftClick(r.lane, from));
    r.lane.mouseDrag(leftDrag(r.lane, card, from));
    EXPECT_TRUE(lit);
    r.lane.mouseUp(leftDrag(r.lane, card, from));
    EXPECT_EQ(dropped, 1);
    EXPECT_FALSE(lit);
    EXPECT_DOUBLE_EQ(r.doc.getClip(clip)->startBeat, 2.0);
    EXPECT_FALSE(r.undo.canUndo()) << "nothing moved";

    r.lane.mouseDown(leftClick(r.lane, from));
    r.lane.mouseDrag(leftDrag(r.lane, card, from));
    ASSERT_TRUE(lit);
    EXPECT_TRUE(r.lane.cancelDrag());
    EXPECT_FALSE(lit) << "Esc puts the light out";
    r.lane.mouseUp(leftDrag(r.lane, card, from));
    EXPECT_EQ(dropped, 1) << "and copies nothing";
}

TEST(ClipSequencerLink, ADraggedPatternLandsOnTheMidiRowItLightsAndNowhereElse) {
    LinkRig r;
    std::vector<std::pair<std::int64_t, double>> dropped;
    r.link().patternDroppedAt = [&](juce::uint32 sequencer, std::optional<synth::TrackId> track, double beat) {
        EXPECT_EQ(sequencer, 7u);
        dropped.push_back({track ? track->value : 0, beat});
    };
    // The strip under the tracks takes a drop once the app takes MIDI files there, which it always does.
    r.lane.onMidiFileDropped = [](std::optional<synth::TrackId>, double, juce::File) {};
    const auto layout = r.lane.getRowLayout();
    const juce::Point<int> onMidi(162, layout.rowTop(0) + 8), onAudio(162, layout.rowTop(1) + 8);
    const juce::Point<int> under(162, r.lane.getBelowTracksStripForTest().getCentreY());

    r.link().patternDragMove(onMidi);
    EXPECT_EQ(r.lane.getFileDropRowForTest(), 0);
    r.link().patternDropped(7, onMidi);
    r.link().patternDragMove(onAudio);
    EXPECT_EQ(r.lane.getFileDropRowForTest(), -1);
    r.link().patternDropped(7, onAudio);
    r.link().patternDragMove(under);
    EXPECT_TRUE(r.lane.isBelowTracksHintForTest());
    r.link().patternDropped(7, under);
    r.link().patternDragMove(std::nullopt);
    EXPECT_FALSE(r.lane.isBelowTracksHintForTest());

    EXPECT_EQ(dropped, (std::vector<std::pair<std::int64_t, double>>{{r.track.value, 4.0}, {0, 4.0}}));
}

namespace {

// Keeps the menu Shift+F10 asks for instead of showing it (a real juce::PopupMenu needs a display).
class CopyMenuLane : public TimelineClipLaneArea {
public:
    using TimelineClipLaneArea::TimelineClipLaneArea;
    juce::PopupMenu shown;

protected:
    void showClipContextMenu(synth::ClipId id, juce::Point<int> pos) override { shown = buildClipContextMenu(id, pos); }
};

} // namespace

TEST(ClipSequencerLink, ShiftF10OnASelectedClipHoldsCopyToSequencerAndSaysWhyWhenNothingFits) {
    LinkRig r;
    const auto clip = r.addClip(2.0);
    CopyMenuLane lane{r.state, r.selection};
    lane.setTimelineDoc(&r.doc);
    lane.setUndoManager(&r.undo);
    lane.setSize(1200, 400);
    synth::ui::ClipSequencerLink::Targets fitting;
    fitting.cards.push_back({7, {}, "Drum Sequencer"});
    lane.sequencerLink().targets = [&](ClipId) { return fitting; };
    std::vector<juce::uint32> copied;
    lane.sequencerLink().copyTo = [&](ClipId id, const synth::ui::ClipSequencerLink::Target& target) {
        EXPECT_EQ(id, clip);
        copied.push_back(target.node);
    };
    const auto rowOf = [&]() -> std::optional<juce::PopupMenu::Item> {
        for (juce::PopupMenu::MenuItemIterator it(lane.shown); it.next();)
            if (it.getItem().text.startsWith("Copy to sequencer"))
                return it.getItem();
        return std::nullopt;
    };

    r.selection.setSelection({clip});
    ASSERT_TRUE(lane.showContextMenuForKeyboardFocus());
    auto row = rowOf();
    ASSERT_TRUE(row.has_value());
    EXPECT_TRUE(row->isEnabled);
    ASSERT_NE(row->subMenu, nullptr);
    juce::PopupMenu::MenuItemIterator cards(*row->subMenu);
    ASSERT_TRUE(cards.next());
    EXPECT_EQ(cards.getItem().text, "Drum Sequencer");
    ASSERT_TRUE(cards.getItem().action != nullptr);
    cards.getItem().action();
    EXPECT_EQ(copied, std::vector<juce::uint32>{7u});

    fitting = {{}, "no notes"};
    ASSERT_TRUE(lane.showContextMenuForKeyboardFocus());
    row = rowOf();
    ASSERT_TRUE(row.has_value());
    EXPECT_FALSE(row->isEnabled);
    EXPECT_EQ(row->text, "Copy to sequencer (no notes)");
}
