// The ruler's flags and their editor for tempo changes inside a bar: two in one bar are two flags with their own
// hover, press, fades and delete, and the editor works on exactly the change it was opened for.
// Regression test for FRO3486: a flag was known by its bar alone.

#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "Transport/TransportService.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include "UI/Timeline/TempoChangeEditor.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UI/Timeline/TransportReadout.h"
#include <gtest/gtest.h>

using synth::TempoPosition;
using synth::ui::TempoChangeEditor;

namespace {
struct Rig {
    synth::TransportService transport;
    synth::ui::TimelineViewState view;
    synth::ui::TimelineRulerComponent ruler{view};

    // Two tempos inside bar 3, on beats 2 and 4, far enough apart that their flags do not touch.
    Rig() {
        transport.prepare(48000.0, 512);
        view.pixelsPerBeat = 60.0;
        ruler.setSize(1600, 30);
        synth::TempoChangeList changes;
        changes.put({2, 90.0, 0, 0, false, 1.0});
        changes.put({2, 70.0, 0, 0, true, 3.0});
        transport.setTempoChanges(changes);
        ruler.setTransport(&transport);
        ruler.stepTempoChipFadesForTest(1000.0);
    }
    juce::Image snapshot() {
        juce::Image image(juce::Image::ARGB, ruler.getWidth(), ruler.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        ruler.paintEntireComponent(g, true);
        return image;
    }
};

bool differsIn(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area) {
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                return true;
    return false;
}

const juce::PopupMenu::Item* itemStarting(const juce::PopupMenu& menu, const juce::String& start) {
    juce::PopupMenu::MenuItemIterator it(menu, true);
    while (it.next())
        if (it.getItem().text.startsWith(start))
            return &it.getItem();
    return nullptr;
}
} // namespace

TEST(TimelineRulerTempoOffBarTest, AFlagSitsAtItsOwnBeatAndTwoInABarAreTwoFlags) {
    Rig rig;
    const auto chips = rig.ruler.buildTempoChips();
    ASSERT_EQ(chips.size(), 2u);
    EXPECT_NEAR(chips[0].bounds.getX(), rig.view.beatToX(9.0), 0.01) << "exactly on its beat";
    EXPECT_NEAR(chips[1].bounds.getX(), rig.view.beatToX(11.0), 0.01);
    EXPECT_EQ(rig.ruler.tempoChipAt(chips[0].bounds.getCentre()), TempoPosition(2, 1.0));
    EXPECT_EQ(rig.ruler.tempoChipAt(chips[1].bounds.getCentre()), TempoPosition(2, 3.0));
    EXPECT_EQ(chips[0].slope, 0) << "a jump";
    EXPECT_EQ(chips[1].slope, -1) << "ramps down from the 90 just before it";
}

TEST(TimelineRulerTempoOffBarTest, HoverLightsOnlyTheFlagUnderThePointer) {
    Rig rig;
    const auto chips = rig.ruler.buildTempoChips();
    auto& ruler = static_cast<juce::Component&>(rig.ruler);
    // Rests on empty ruler at the flags' height, so the strip's own hover wash is in both pictures.
    ruler.mouseMove(makeClickEvent(ruler, chips[1].bounds.getCentre().translated(200.0f, 0.0f), juce::ModifierKeys()));
    const auto resting = rig.snapshot();
    ruler.mouseMove(makeClickEvent(ruler, chips[1].bounds.getCentre(), juce::ModifierKeys()));
    rig.ruler.stepTempoChipFadesForTest(1000.0); // the wash eases in
    const auto hovered = rig.snapshot();
    EXPECT_TRUE(differsIn(resting, hovered, chips[1].bounds.toNearestInt()));
    EXPECT_FALSE(differsIn(resting, hovered, chips[0].bounds.toNearestInt()));
}

TEST(TimelineRulerTempoOffBarTest, DeletingOneFadesOnlyItsFlag) {
    Rig rig;
    const auto chips = rig.ruler.buildTempoChips();
    const auto before = rig.snapshot();
    const auto menu = rig.ruler.buildRulerMenu({2, 1.0});
    ASSERT_NE(itemStarting(menu, "Edit tempo change at bar 3.2..."), nullptr);
    const auto* remove = itemStarting(menu, "Delete tempo change at bar 3.2");
    ASSERT_NE(remove, nullptr);
    remove->action();
    ASSERT_EQ(rig.transport.getDocumentState().changes.count, 1);
    EXPECT_EQ(rig.transport.getDocumentState().changes.items[0].position(), TempoPosition(2, 3.0));

    const auto left = rig.ruler.buildTempoChips();
    ASSERT_EQ(left.size(), 1u);
    rig.ruler.stepTempoChipFadesForTest(1.0);
    const auto fading = rig.snapshot();
    const auto word = chips[0].bounds.toNearestInt();
    EXPECT_FALSE(differsIn(before, fading, chips[1].bounds.toNearestInt().reduced(1))) << "its neighbour stays put";
    rig.ruler.stepTempoChipFadesForTest(1000.0);
    EXPECT_TRUE(differsIn(fading, rig.snapshot(), word)) << "the deleted flag was still fading out";
}

TEST(TimelineRulerTempoOffBarTest, EmptyRulerAsksForTheBarLine) {
    Rig rig;
    EXPECT_NE(itemStarting(rig.ruler.buildRulerMenu(2), "Tempo or time signature change at bar 3..."), nullptr)
        << "bar 3's own line has no change";
}

TEST(TimelineRulerTempoOffBarTest, TheEditorAppliesToAndRemovesExactlyTheChangeItWasOpenedFor) {
    Rig rig;
    TempoChangeEditor editor(rig.transport, {2, 3.0});
    EXPECT_EQ(editor.barFieldForTest().getText(), "3.4");
    EXPECT_EQ(editor.tempoFieldForTest().getText(), "70");
    EXPECT_TRUE(editor.rampToggleForTest().getToggleState());
    EXPECT_FALSE(editor.signatureFieldForTest().isEnabled());
    EXPECT_TRUE(editor.signatureFieldForTest().getTooltip().contains("bar line")) << "it says why";
    editor.tempoFieldForTest().setText("75", false);
    ASSERT_TRUE(editor.apply());
    const auto& changes = rig.transport.getDocumentState().changes;
    ASSERT_EQ(changes.count, 2);
    EXPECT_DOUBLE_EQ(changes.items[0].bpm, 90.0);
    EXPECT_DOUBLE_EQ(changes.items[1].bpm, 75.0);
    editor.remove();
    ASSERT_EQ(changes.count, 1);
    EXPECT_EQ(changes.items[0].position(), TempoPosition(2, 1.0));
}

TEST(TimelineRulerTempoOffBarTest, AChangeInsideBarOneIsNotTheSongsOwnTempo) {
    Rig rig;
    synth::TempoChangeList changes;
    changes.put({0, 80.0, 0, 0, false, 2.0});
    ASSERT_TRUE(rig.transport.setTempoChanges(changes));
    TempoChangeEditor editor(rig.transport, {0, 2.0});
    EXPECT_EQ(editor.tempoFieldForTest().getText(), "80");
    EXPECT_TRUE(editor.rampToggleForTest().isEnabled());
    editor.tempoFieldForTest().setText("85", false);
    ASSERT_TRUE(editor.apply());
    EXPECT_DOUBLE_EQ(rig.transport.getDocumentState().bpm, 120.0);
    EXPECT_DOUBLE_EQ(rig.transport.getDocumentState().changes.items[0].bpm, 85.0);
}

TEST(TimelineRulerTempoOffBarTest, TypingAnotherBarGoesToThatBarsLineAndHalfAPlaceIsRefused) {
    Rig rig;
    TempoChangeEditor editor(rig.transport, {2, 1.0});
    editor.barFieldForTest().setText("5", true);
    editor.barFieldForTest().onTextChange();
    EXPECT_TRUE(editor.signatureFieldForTest().isEnabled()) << "a bar line can change the signature";
    editor.tempoFieldForTest().setText("100", false);
    ASSERT_TRUE(editor.apply());
    ASSERT_NE(rig.transport.getDocumentState().changes.atBar(4), nullptr);
    EXPECT_EQ(rig.transport.getDocumentState().changes.count, 3);

    editor.barFieldForTest().setText("3.", true);
    editor.barFieldForTest().onTextChange();
    EXPECT_FALSE(editor.apply());
    EXPECT_EQ(editor.errorTextForTest(), "Type a whole bar number");
    EXPECT_EQ(rig.transport.getDocumentState().changes.count, 3);
}

// Regression test for FRO3486: the ruler painted the song's flags at once and only then started their fades, so a
// repaint between an edit and the panel's poll flashed the finished flag for a frame. A number under a flag went in
// one frame too.
TEST(TimelineRulerTempoOffBarTest, AMovedFlagAndTheBarNumberUnderItChangeOnlyThroughTheFade) {
    Rig rig;
    const auto numberArea = [&rig](int bar) {
        return juce::Rectangle<int>((int)rig.view.beatToX(4.0 * bar) + 3, 0, 7,
                                    (int)synth::ui::rulerLabelRowHeight(30));
    };
    const auto move = [&rig](double offset) {
        synth::TempoChangeList changes;
        changes.put({2, 90.0, 0, 0, false, offset});
        ASSERT_TRUE(rig.transport.setTempoChanges(changes));
    };
    move(1.0);
    rig.ruler.adoptTempoChips();
    const auto before = rig.snapshot();
    move(3.6); // its flag now starts just before bar 4
    const auto whole = rig.ruler.getLocalBounds();
    EXPECT_FALSE(differsIn(before, rig.snapshot(), whole)) << "nothing shows before the fade starts";

    rig.ruler.syncTempoChips();
    EXPECT_FALSE(differsIn(before, rig.snapshot(), whole)) << "the fade's first frame is where it was";
    rig.ruler.stepTempoChipFadesForTest(60.0);
    const auto halfway = rig.snapshot();
    const auto drawn = rig.ruler.drawnTempoChips();
    ASSERT_EQ(drawn.size(), 2u);
    for (const auto& chip : drawn) {
        EXPECT_GT(chip.alpha, 0.0f);
        EXPECT_LT(chip.alpha, 1.0f);
    }

    // Undone halfway: each flag goes on from how it is drawn now.
    move(1.0);
    EXPECT_FALSE(differsIn(halfway, rig.snapshot(), whole));
    rig.ruler.syncTempoChips();
    EXPECT_FALSE(differsIn(halfway, rig.snapshot(), whole));
    rig.ruler.stepTempoChipFadesForTest(1000.0);
    rig.ruler.syncTempoChips();
    EXPECT_FALSE(differsIn(before, rig.snapshot(), numberArea(3))) << "bar 4's number is back";
}

// A flag that has faded out covers nothing: the label it lay over is back without waiting for another edit.
TEST(TimelineRulerTempoOffBarTest, ADeletedFlagStopsHidingTheLabelsUnderItOnceItHasFaded) {
    using Mode = synth::ui::TimeDisplayMode;
    struct Case {
        Mode mode;
        double pixelsPerBeat, offset;
    };
    for (const auto& c : {Case{Mode::Time, 60.0, 2.0}, Case{Mode::Time, 6000.0, 0.1}, Case{Mode::Bars, 6000.0, 0.1}}) {
        SCOPED_TRACE(std::to_string((int)c.mode) + " at " + std::to_string(c.pixelsPerBeat));
        Rig rig;
        rig.view.pixelsPerBeat = c.pixelsPerBeat;
        rig.ruler.setTimeDisplayMode(c.mode);
        rig.ruler.completeUnitFadeForTest();
        ASSERT_TRUE(rig.transport.setTempoChanges({}));
        rig.ruler.adoptTempoChips();
        const auto plain = rig.snapshot();
        synth::TempoChangeList changes;
        changes.put({0, 90.0, 0, 0, false, c.offset});
        ASSERT_TRUE(rig.transport.setTempoChanges(changes));
        rig.ruler.adoptTempoChips();
        ASSERT_EQ(rig.ruler.drawnTempoChips().size(), 1u);

        ASSERT_TRUE(rig.transport.setTempoChanges({}));
        rig.ruler.syncTempoChips();
        rig.ruler.stepTempoChipFadesForTest(1000.0);
        EXPECT_FALSE(differsIn(plain, rig.snapshot(), rig.ruler.getLocalBounds()));
    }
}
