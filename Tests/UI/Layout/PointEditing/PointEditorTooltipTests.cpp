// PointEditorTooltipTests.cpp -- every point editor's hover tip shows the fine move chord. Walks the rows of the
// behaviour matrix, which PointEditorDiscoveryTests.cpp keeps complete, so a new point editor is checked as it joins.
#include "PointEditorMatrixDriver.h"
#include "UI/Layout/PointEditing/PointEditorKeys.h"
#include <gtest/gtest.h>
#include <map>

namespace {

// Rows with no fine move, so no chord to show; each is checked to really leave the chord alone.
const std::map<std::string, const char*> kNoFineMove = {
    {"Morph map", "a 2D map with its own keys: Shift+arrows is its bigger step and it has no finer one"}};

} // namespace

TEST(PointEditorTooltips, EveryPointEditorsTooltipShowsTheFineMoveChord) {
    const auto chord = synth::ui::fineChordLabel();
    ASSERT_TRUE(chord.endsWith("arrows")) << chord;
    int checked = 0;
    for (const auto& row : point_matrix::matrixRows()) {
        if (kNoFineMove.count(row.name))
            continue;
        auto driver = row.make();
        auto* client = dynamic_cast<juce::TooltipClient*>(&driver->surface());
        ASSERT_NE(client, nullptr) << row.name << ": a point editor needs a tooltip";
        EXPECT_TRUE(client->getTooltip().contains(chord))
            << row.name << ": the tooltip must show " << chord << " (use fineChordLabel()): " << client->getTooltip();
        ++checked;
    }
    EXPECT_GE(checked, 5);
}

TEST(PointEditorTooltips, ARowExemptFromTheChordStillHasNoFineMove) {
    size_t found = 0;
    for (const auto& row : point_matrix::matrixRows()) {
        if (!kNoFineMove.count(row.name))
            continue;
        ++found;
        auto driver = row.make();
        driver->selectPoint(0);
        EXPECT_FALSE(
            driver->key(juce::KeyPress::rightKey, juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier))
            << row.name << " takes the fine chord now: remove it from kNoFineMove and name the chord in its tooltip";
    }
    EXPECT_EQ(found, kNoFineMove.size()) << "stale name in kNoFineMove";
}
