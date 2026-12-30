// PictureChipRowTests.cpp -- the Show Spectrum / Show Response / Open EQ Window chips of the Filter and Parametric EQ
// cards stand in a row above their picture (docs/layout/filter-picture.md, docs/layout/module-card-layout.md): the
// chips and their rings touch neither each other nor the plot, and paint nothing over its dots, curve or axis labels,
// in every built-in theme, at the default and at a narrow card (bug kind layout-overlap).
// Regression test for FRO2855: the chips sat inside the plot's top right corner, over its 10 kHz label and its dots,
// with rings that nearly met.

#include "../../Layout/ChipSweepSupport.h"
#include "../CardBody/CardCanvas.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include <gtest/gtest.h>

namespace {

using cardbody_test::CardCanvas;

std::vector<synth::ui::CardIconToggle*> pictureChips(ModuleComponent& card) {
    std::vector<synth::ui::CardIconToggle*> chips;
    for (auto* child : card.getChildren())
        if (auto* chip = dynamic_cast<synth::ui::CardIconToggle*>(child);
            chip != nullptr && chip->getComponentID() != "scopeToggle" && chip->getComponentID() != "snapshotsButton" &&
            chip->isVisible())
            chips.push_back(chip);
    return chips;
}

juce::Component* plotOf(ModuleComponent& card, const juce::String& type) {
    for (auto* child : card.getChildren()) {
        if (type == "Filter" && dynamic_cast<FrequencyResponseComponent*>(child) != nullptr)
            return child;
        if (type == "Parametric EQ" && child->getComponentID() == "eqCardCurve")
            return child;
    }
    return nullptr;
}

// The chip's painted square widened by `reach`: the most its ring can paint.
juce::Rectangle<int> painted(const synth::ui::CardIconToggle& chip, int reach) {
    return synth::ui::cardChipIn(chip.getBounds()).toNearestInt().expanded(reach);
}

} // namespace

TEST(PictureChipRowTest, TheChipsAndTheirRingsTouchNeitherEachOtherNorThePlotInEveryThemeAndSize) {
    using namespace chipsweep;
    const AnimationsOff animationsOff;
    int checked = 0;
    for (const auto& base : synth::theme::builtInThemes())
        for (const juce::String type : {"Filter", "Parametric EQ"}) {
            SCOPED_TRACE(base.id.toStdString() + " " + type.toStdString());
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(base);
            CardCanvas canvas;
            const auto id = canvas.add(synth::AIStateMapper::createModule(type), 0, 0);
            canvas.editor.updateComponents();
            auto* card = canvas.card(id);
            ASSERT_NE(card, nullptr);
            card->setLookAndFeel(&lf);
            const int defaultWidth = card->getWidth();
            const int ring = (int)std::ceil(synth::ui::focusRingThickness(base));
            for (const int width : {defaultWidth, defaultWidth * 3 / 4}) {
                SCOPED_TRACE(width);
                card->setSize(width, card->getHeight());
                const auto chips = pictureChips(*card);
                ASSERT_EQ(chips.size(), 2u);
                auto* plot = plotOf(*card, type);
                ASSERT_NE(plot, nullptr);
                const auto plotBox = plot->getBounds();
                for (auto* chip : chips) {
                    EXPECT_TRUE(card->getLocalBounds().contains(painted(*chip, ring))) << "inside the card";
                    // The chip (its ring is its own edge) stands at least 4 px clear of the plot's component, which
                    // holds the dots, curve and labels and its own focus ring.
                    EXPECT_FALSE(painted(*chip, 3).intersects(plotBox)) << "the chip stands clear of the plot";
                    EXPECT_LT(chip->getBounds().getY() + synth::ui::kCardChipRoom + synth::ui::kCardChipSide,
                              plotBox.getY())
                        << "the row is above the plot";
                    ++checked;
                }
                EXPECT_FALSE(painted(*chips[0], 1).intersects(painted(*chips[1], 1)))
                    << "the two chips and their rings do not touch";

                // Painted: with both chips lit and ringed, the plot's pixels are those of the card without them.
                const auto image = [&](bool chipsShown) {
                    for (auto* chip : chips) {
                        chip->setToggleState(true, juce::dontSendNotification);
                        chip->setVisible(chipsShown);
                    }
                    synth::ui::ButtonStateEase::stepAllForTest(1.0f);
                    return render(*card);
                };
                synth::ui::setFocusRingsShownForTest(true);
                const auto with = image(true);
                const auto without = image(false);
                synth::ui::setFocusRingsShownForTest(false);
                for (auto* chip : chips)
                    chip->setVisible(true);
                for (int y = plotBox.getY(); y < plotBox.getBottom(); ++y)
                    for (int x = plotBox.getX(); x < plotBox.getRight(); ++x)
                        ASSERT_LE(channelDiff(with.getPixelAt(x, y), without.getPixelAt(x, y)), 3)
                            << "a chip or its ring paints over the plot at " << x << "," << y;
            }
            card->setLookAndFeel(nullptr);
        }
    EXPECT_GE(checked, 30);
}
