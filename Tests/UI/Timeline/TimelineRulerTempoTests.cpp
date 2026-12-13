// The ruler's tempo flags and their editor: what is shown for each change, and what applying and removing write.

#include "Transport/TransportService.h"
#include "UI/Timeline/TempoChangeEditor.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include <gtest/gtest.h>

using synth::TransportService;
using synth::ui::TempoChangeEditor;

namespace {
struct Rig {
    TransportService transport;
    synth::ui::TimelineViewState view;
    synth::ui::TimelineRulerComponent ruler{view};

    Rig() {
        transport.prepare(48000.0, 512);
        view.pixelsPerBeat = 24.0;
        ruler.setSize(1600, 30);
        ruler.setTransport(&transport);
    }
};
} // namespace

TEST(TimelineRulerTempoTest, ApplyingAChangeShowsItsFlagAtTheBarAndRemovingTakesItAway) {
    Rig rig;
    EXPECT_TRUE(rig.ruler.buildTempoChips().empty());

    TempoChangeEditor editor(rig.transport, 8);
    editor.tempoFieldForTest().setText("90", false);
    editor.signatureFieldForTest().setText("3/4", false);
    ASSERT_TRUE(editor.apply());
    rig.ruler.syncTempoChips();

    const auto chips = rig.ruler.buildTempoChips();
    ASSERT_EQ(chips.size(), 1u);
    EXPECT_EQ(chips[0].bar, 8);
    EXPECT_EQ(chips[0].text, "90 bpm  3/4");
    EXPECT_GT(chips[0].bounds.getX(), (float)rig.view.beatToX(32.0));
    EXPECT_LE(chips[0].bounds.getBottom(), synth::ui::rulerLabelRowHeight(30)) << "clear of the marker band";
    EXPECT_EQ(rig.ruler.tempoChipBarAt(chips[0].bounds.getCentre()), 8);

    rig.ruler.removeTempoChange(8);
    EXPECT_TRUE(rig.ruler.buildTempoChips().empty());
    EXPECT_EQ(rig.transport.getDocumentState().changes.count, 0);
}

TEST(TimelineRulerTempoTest, BarOneSetsTheSongsOwnTempoAndBadTextChangesNothing) {
    Rig rig;
    TempoChangeEditor first(rig.transport, 0);
    EXPECT_EQ(first.tempoFieldForTest().getText(), "120");
    first.tempoFieldForTest().setText("100", false);
    ASSERT_TRUE(first.apply());
    EXPECT_DOUBLE_EQ(rig.transport.getDocumentState().bpm, 100.0);

    TempoChangeEditor second(rig.transport, 4);
    second.tempoFieldForTest().setText("5000", false);
    EXPECT_FALSE(second.apply());
    second.tempoFieldForTest().setText("", false);
    second.signatureFieldForTest().setText("3/7", false);
    EXPECT_FALSE(second.apply());
    EXPECT_FALSE(second.errorTextForTest().isEmpty());
    EXPECT_EQ(rig.transport.getDocumentState().changes.count, 0);
}
