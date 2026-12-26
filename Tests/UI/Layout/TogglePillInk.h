// TogglePillInk.h -- what a toggle pill's text does against its ring and its fill, measured on drawn pixels.
//
// A pill whose label has a descender ("Sync", "Gy") must keep every letter, tail included, inside what the pill shows:
// at least 1 px clear of the focus ring's inner edge, and (lit) inside the accent body that steps in from the ring. The
// label's ink is the pixels that differ between a render with the text and one without it, so the ring and the fill
// cancel out. Shared by FocusRingSweepTests (rule 6) and OnCardEditorTests (the lane Sync buttons in Edit Layout).
#pragma once

#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>
#include <string>
#include <vector>

namespace synth::test::toggle_pill {

constexpr float kScale = 4.0f; // supersampled so a fraction of a pixel shows
constexpr int kMargin = 6;     // px of spare room round the pill in each render

inline juce::Image renderPill(juce::ToggleButton& pill, bool on, bool ring) {
    pill.setToggleState(on, juce::dontSendNotification);
    const int w = (int)std::ceil((float)(pill.getWidth() + 2 * kMargin) * kScale);
    const int h = (int)std::ceil((float)(pill.getHeight() + 2 * kMargin) * kScale);
    juce::Image image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    juce::Graphics g(image);
    g.fillAll(juce::Colours::black);
    g.addTransform(juce::AffineTransform::scale(kScale).translated((float)kMargin * kScale, (float)kMargin * kScale));
    synth::ui::setFocusRingsShownForTest(ring);
    pill.paintEntireComponent(g, false);              // starts the on glide ...
    synth::ui::ButtonStateEase::stepAllForTest(1.0f); // ... which is then finished, and the settled look painted
    g.fillAll(juce::Colours::black);
    pill.paintEntireComponent(g, false);
    synth::ui::setFocusRingsShownForTest(false);
    return image;
}

/** The label's ink in the pill's own pixels: where the render with its text differs from the one without. */
inline juce::Rectangle<float> labelInk(juce::ToggleButton& pill, bool on, bool ring) {
    const auto text = pill.getButtonText();
    const auto with = renderPill(pill, on, ring);
    pill.setButtonText({});
    const auto without = renderPill(pill, on, ring);
    pill.setButtonText(text);
    juce::Rectangle<int> ink;
    for (int y = 0; y < with.getHeight(); ++y)
        for (int x = 0; x < with.getWidth(); ++x) {
            const auto a = with.getPixelAt(x, y);
            const auto b = without.getPixelAt(x, y);
            const int diff = std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) +
                             std::abs(a.getBlue() - b.getBlue());
            if (diff > 60)
                ink = ink.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : ink.getUnion({x, y, 1, 1});
        }
    if (ink.isEmpty())
        return {};
    return ink.toFloat().translated(0.0f, 0.0f) / kScale - juce::Point<float>((float)kMargin, (float)kMargin);
}

/** The colour of the lit pill's body just inside its left cap, clear of the label: its fill. */
inline juce::Colour litFill(juce::ToggleButton& pill, const synth::theme::Theme& theme) {
    const auto image = renderPill(pill, true, false);
    const float inset = 1.0f + synth::ui::focusRingThickness(theme);
    const float x = ((float)kMargin + inset + 0.5f * (float)pill.getHeight() * 0.5f) * kScale;
    const float y = ((float)kMargin + 0.5f * (float)pill.getHeight()) * kScale;
    return image.getPixelAt((int)x, (int)y);
}

inline int channelDiff(juce::Colour a, juce::Colour b) {
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) +
           std::abs(a.getBlue() - b.getBlue());
}

/** How many pixels of the lit label fall off the lit body once the pill is focused. The label is dark on the accent, so
 *  where the stepped-in body ends the letter is dark on dark and reads as cut: the ink is found on the unfocused lit
 *  pill (the label does not move on focus) and each of its pixels must still have the fill under it when focused. */
inline int inkPixelsOffFocusedBody(juce::ToggleButton& pill) {
    const auto text = pill.getButtonText();
    const auto with = renderPill(pill, true, false);
    pill.setButtonText({});
    const auto without = renderPill(pill, true, false);
    const auto focused = renderPill(pill, true, true);
    pill.setButtonText(text);
    const auto fill = without.getPixelAt(without.getWidth() / 2, without.getHeight() / 2);
    int off = 0;
    for (int y = 0; y < with.getHeight(); ++y)
        for (int x = 0; x < with.getWidth(); ++x)
            if (channelDiff(with.getPixelAt(x, y), without.getPixelAt(x, y)) > 60 &&
                channelDiff(focused.getPixelAt(x, y), fill) > 40)
                ++off;
    return off;
}

/** What is wrong with `pill`'s label against its ring and its lit body, in the settled look: one line per finding. */
inline std::vector<std::string> inkFindings(juce::ToggleButton& pill, const synth::theme::Theme& theme) {
    std::vector<std::string> out;
    const float t = synth::ui::focusRingThickness(theme);
    const auto bounds = pill.getLocalBounds().toFloat();
    const auto ringInner = bounds.reduced(1.0f + t);
    const auto litBody = bounds.reduced(1.0f + t + synth::ui::kFocusFillGap);
    for (const bool on : {false, true})
        for (const bool ring : {false, true}) {
            const auto ink = labelInk(pill, on, ring);
            const std::string where = std::string(on ? "lit" : "off") + (ring ? " focused" : " at rest") + " \"" +
                                      pill.getButtonText().toStdString() + "\" ink " + ink.toString().toStdString() +
                                      " in " + std::to_string(pill.getWidth()) + "x" + std::to_string(pill.getHeight());
            if (ink.isEmpty()) {
                out.push_back(where + ": no ink");
                continue;
            }
            if (!bounds.reduced(1.0f).contains(ink))
                out.push_back(where + ": the label reaches past the pill's edge");
            if (ring && !ringInner.reduced(1.0f).contains(ink))
                out.push_back(where + ": less than 1 px between the label and the ring's inner edge");
            if (ring && on && !litBody.contains(ink))
                out.push_back(where + ": the label leaves the lit body that steps in from the ring");
        }
    if (const int off = inkPixelsOffFocusedBody(pill); off > 0)
        out.push_back("lit focused \"" + pill.getButtonText().toStdString() + "\": " + std::to_string(off) +
                      " ink pixels off the lit body (" + std::to_string(pill.getWidth()) + "x" +
                      std::to_string(pill.getHeight()) + ")");
    return out;
}

/** A pill that is not in the footer row (a lane's Sync) is still the shared pill: its label stays inside it and its
 *  ring, and it lights the same colour as the footer's. Leaves the toggle state as it found it. */
inline std::vector<std::string> sharedPillFindings(juce::ToggleButton& pill) {
    const auto& theme = synth::theme::themeOf(pill);
    const bool wasOn = pill.getToggleState();
    auto out = inkFindings(pill, theme);
    juce::ToggleButton footerPill(pill.getButtonText());
    footerPill.getProperties().set(synth::theme::AppLookAndFeel::kTogglePillProperty, true);
    const juce::Identifier glyph(synth::theme::AppLookAndFeel::kPillGlyphProperty);
    if (pill.getProperties().contains(glyph)) // the same picture, so the sampled spot differs in the fill alone
        footerPill.getProperties().set(glyph, pill.getProperties()[glyph]);
    footerPill.setLookAndFeel(&pill.getLookAndFeel());
    footerPill.setSize(pill.getWidth(), synth::theme::AppLookAndFeel::kTogglePillHeight);
    const auto lane = litFill(pill, theme).toString();
    const auto footer = litFill(footerPill, theme).toString();
    if (lane != footer)
        out.push_back(("lit " + lane + ", the footer pill lights " + footer).toStdString());
    footerPill.setLookAndFeel(nullptr);
    pill.setToggleState(wasOn, juce::dontSendNotification);
    return out;
}

} // namespace synth::test::toggle_pill
