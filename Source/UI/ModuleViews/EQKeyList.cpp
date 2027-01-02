// EQKeyList.cpp -- draws the key list: a section heading, then one row per action with its keys as caps at the right.
// A screen reader reads the same rows from the component's description.

#include "EQKeyList.h"

#include "EQKeyCap.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kWidth = 300;
constexpr int kListPad = 10;
constexpr int kRowHeight = 20;
constexpr int kHeadingHeight = 20;
constexpr int kSectionGap = 8;
constexpr float kListTextPt = 11.5f;
} // namespace

EQKeyList::EQKeyList(const ShortcutManager* shortcuts, float scale)
    : sections_(makeEqKeyList(shortcuts))
    , scale_(scale) {
    setComponentID("eqKeyList");
    juce::StringArray spoken;
    int height = 2 * kListPad - kSectionGap;
    for (auto& section : sections_) {
        auto& rows = section.rows;
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](const EqKeyRow& r) { return r.keys.isEmpty(); }),
                   rows.end());
        spoken.add(section.title);
        for (const auto& row : rows)
            spoken.add(row.action + ": " + row.keys.joinIntoString(" "));
        height += kSectionGap + kHeadingHeight + kRowHeight * (int)rows.size();
    }
    setTitle("EQ keys");
    setDescription(spoken.joinIntoString(". "));
    setSize(juce::roundToInt((float)kWidth * scale_), juce::roundToInt((float)height * scale_));
}

void EQKeyList::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    // An opaque panel of its own: the call-out's bubble behind it is a translucent dark one in every theme.
    synth::theme::fillPopoverContent(g, *this);
    g.addTransform(juce::AffineTransform::scale(scale_));
    auto area = juce::Rectangle<int>(kWidth, juce::roundToInt((float)getHeight() / scale_)).reduced(kListPad);
    for (const auto& section : sections_) {
        g.setFont(juce::Font(kListTextPt, juce::Font::bold));
        g.setColour(colors.textPrimary);
        g.drawText(section.title, area.removeFromTop(kHeadingHeight), juce::Justification::centredLeft, false);
        for (const auto& row : section.rows) {
            auto line = area.removeFromTop(kRowHeight);
            for (int i = row.keys.size(); --i >= 0;) {
                const int width = eqKeyCapWidth(row.keys[i]);
                paintEqKeyCap(g, line.removeFromRight(width).toFloat(), row.keys[i], colors);
                line.removeFromRight(3);
            }
            g.setFont(juce::Font(kListTextPt));
            g.setColour(colors.textMuted);
            g.drawText(row.action, line, juce::Justification::centredLeft, true);
        }
        area.removeFromTop(kSectionGap);
    }
}

std::unique_ptr<juce::AccessibilityHandler> EQKeyList::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}

} // namespace synth::ui
