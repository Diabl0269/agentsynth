#pragma once

// OnCardEditBarTitleCheck.h -- the edit bar's tab against the card's title: it stands on the card's top edge, joined to
// it, and neither the bar nor its glow and outline come near the title's ink. Called by
// CardBodyOverlap.EveryCardsEditLayoutOutlinesClear...

#include "OnCardTestHelpers.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutEditBar.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutOutline.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>
#include <optional>

namespace oncard_test {

/** The card title's ink (what the theme paints, alpha of at least a fifth) in card pixels at `scale`, divided back. */
inline juce::Rectangle<float> cardTitleInk(ModuleComponent& card, float scale) {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&card.getLookAndFeel());
    if (lf == nullptr)
        return {};
    const int w = std::max(1, (int)std::ceil((float)card.getWidth() * scale));
    const int h = std::max(1, (int)std::ceil((float)ModuleComponent::kHeaderHeight * 2.0f * scale));
    juce::Image image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        g.addTransform(juce::AffineTransform::scale(scale));
        lf->drawModulePanelTitle(g, card.getLocalBounds().toFloat(), ModuleComponent::kHeaderHeight, card.cardTitle(),
                                 false, false);
    }
    juce::Rectangle<int> ink;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (image.getPixelAt(x, y).getAlpha() >= 48)
                ink = ink.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : ink.getUnion({x, y, 1, 1});
    return ink.toFloat() / scale;
}

/** Fails when the tab is not joined to the card's top edge, or when the bar's bounds above that edge, or any pixel the
 *  tab draws, lie within kCaptionClear of the card title's ink, at 1x and 2x. Returns whether the title had ink at both
 * scales. */
inline bool checkEditBarClearOfTitle(const juce::String& context, ModuleComponent& card,
                                     synth::ui::CardLayoutOnCardEditor& editor) {
    using synth::ui::CardLayoutEditBar;
    const float clear = (float)synth::ui::CardLayoutOutline::kCaptionClear;
    const auto cardInEditor = card.getPosition() - editor.getPosition();
    auto& tab = editor.getEditTabForTest();
    const auto bar = editor.getEditBarForTest().getBounds() + tab.getPosition();
    EXPECT_EQ(bar.getBottom() - CardLayoutEditBar::kJoin, cardInEditor.y)
        << context << ": the tab's foot meets the card's top edge";
    EXPECT_LT(bar.getY(), cardInEditor.y) << context << ": the tab stands above the card";
    EXPECT_GE(bar.getX(), cardInEditor.x) << context;
    EXPECT_LE(bar.getRight(), cardInEditor.x + card.getWidth()) << context;
    EXPECT_LE(std::abs(bar.getCentreX() - (cardInEditor.x + card.getWidth() / 2)), 1) << context << ": centred";
    int checked = 0;
    for (const float scale : {1.0f, 2.0f}) {
        const auto ink = cardTitleInk(card, scale);
        if (ink.isEmpty())
            continue;
        ++checked;
        const auto inkInEditor = ink.translated((float)cardInEditor.x, (float)cardInEditor.y);
        const auto zone = inkInEditor.expanded(clear);
        EXPECT_FALSE(bar.toFloat().intersects(zone))
            << context << " scale " << scale << ": the edit bar " << bar.toString() << " lies within " << clear
            << " px of the card title \"" << card.cardTitle() << "\" ink " << inkInEditor.toString();
        juce::Image image(juce::Image::ARGB, (int)std::ceil((float)editor.getWidth() * scale),
                          (int)std::ceil((float)editor.getHeight() * scale), true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            g.addTransform(juce::AffineTransform::scale(scale));
            g.setOrigin(tab.getPosition());
            tab.paintEntireComponent(g, true);
        }
        const auto px = (zone * scale).getSmallestIntegerContainer().getIntersection(image.getBounds());
        std::optional<juce::Point<int>> hit;
        for (int y = px.getY(); y < px.getBottom() && !hit; ++y)
            for (int x = px.getX(); x < px.getRight() && !hit; ++x)
                if (image.getPixelAt(x, y).getAlpha() >= 16)
                    hit = juce::Point<int>(x, y);
        EXPECT_FALSE(hit.has_value()) << context << " scale " << scale << ": a pixel of the tab at "
                                      << (hit ? hit->toString() : juce::String()) << " lies within " << clear
                                      << " px of the card title ink " << inkInEditor.toString();
    }
    return checked == 2;
}

} // namespace oncard_test
