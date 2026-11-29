#pragma once

// OnCardEditBarTitleCheck.h -- the edit bar against the card's title: the overlay's bar never covers the title's ink,
// whether it sits in the header or on its own row. Called by CardBodyOverlap.EveryCardsEditLayoutOutlinesClear...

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

/** Fails when the edit bar's bounds, or any pixel the bar draws, lies within kCaptionClear of the card title's ink,
 *  at 1x and 2x. Returns whether the title had ink to check. */
inline bool checkEditBarClearOfTitle(const juce::String& context, ModuleComponent& card,
                                     synth::ui::CardLayoutOnCardEditor& editor) {
    const float clear = (float)synth::ui::CardLayoutOutline::kCaptionClear;
    const auto cardInEditor = card.getPosition() - editor.getPosition();
    auto& bar = editor.getEditBarForTest();
    const auto barBounds = bar.getBounds().toFloat();
    bool checked = false;
    for (const float scale : {1.0f, 2.0f}) {
        const auto ink = cardTitleInk(card, scale);
        if (ink.isEmpty())
            continue;
        checked = true;
        const auto inkInEditor = ink.translated((float)cardInEditor.x, (float)cardInEditor.y);
        const auto zone = inkInEditor.expanded(clear);
        EXPECT_FALSE(barBounds.intersects(zone))
            << context << " scale " << scale << ": the edit bar " << barBounds.toString() << " lies within " << clear
            << " px of the card title \"" << card.cardTitle() << "\" ink " << inkInEditor.toString() << " (card "
            << card.getWidth() << " px wide)";
        juce::Image image(juce::Image::ARGB, (int)std::ceil((float)editor.getWidth() * scale),
                          (int)std::ceil((float)editor.getHeight() * scale), true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            g.addTransform(juce::AffineTransform::scale(scale));
            g.setOrigin(bar.getPosition());
            bar.paintEntireComponent(g, true);
        }
        const auto px = (zone * scale).getSmallestIntegerContainer().getIntersection(image.getBounds());
        std::optional<juce::Point<int>> hit;
        for (int y = px.getY(); y < px.getBottom() && !hit; ++y)
            for (int x = px.getX(); x < px.getRight() && !hit; ++x)
                if (image.getPixelAt(x, y).getAlpha() >= 64)
                    hit = juce::Point<int>(x, y);
        EXPECT_FALSE(hit.has_value()) << context << " scale " << scale << ": a pixel of the edit bar at "
                                      << (hit ? hit->toString() : juce::String()) << " lies within " << clear
                                      << " px of the card title ink " << inkInEditor.toString();
    }
    return checked;
}

} // namespace oncard_test
