#pragma once

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// One change of an edit plan, on one line: "Filter 1   Cutoff   2.0 kHz -> 800 Hz", the old value dimmed and struck
// through, the new one in the accent. The part and the setting give way (with an ellipsis) before the values do. To a
// screen reader the row reads "Filter 1, Cutoff, 2.0 kHz to 800 Hz". Not a Tab stop: the card's Tab order is its
// buttons.
class PlanRowView : public juce::Component {
public:
    static constexpr int kHeight = 20;

    PlanRowView(const PlanChangeRow& row, int index)
        : row_(row) {
        setComponentID("planRow:" + juce::String(index));
        setInterceptsMouseClicks(false, false);
        setTitle(spoken());
    }

    void setColours(const synth::theme::Colors& colours) {
        colours_ = colours;
        repaint();
    }

    juce::String spoken() const {
        juce::StringArray parts{row_.part, row_.setting};
        if (row_.before.isNotEmpty())
            parts.add(row_.before + " to " + row_.after);
        else
            parts.add(row_.after);
        parts.removeEmptyStrings();
        return parts.joinIntoString(", ");
    }

    void paint(juce::Graphics& g) override {
        const juce::Font font(12.0f);
        const juce::Font bold(12.0f, juce::Font::bold);
        auto area = getLocalBounds();
        auto width = [](const juce::Font& f, const juce::String& text) {
            return juce::GlyphArrangement::getStringWidthInt(f, text);
        };
        // The values keep their room; part and setting share what is left.
        const int arrow = row_.before.isNotEmpty() ? width(font, " -> ") : 0;
        const int afterWidth = width(font, row_.after);
        const int beforeWidth = row_.before.isNotEmpty() ? width(font, row_.before) : 0;
        const int valuesWidth = beforeWidth + arrow + afterWidth;
        const int labelsRoom = juce::jmax(24, area.getWidth() - valuesWidth - 8);
        const int partWidth = juce::jmin(width(bold, row_.part) + 12, labelsRoom * 2 / 5);
        const int settingWidth = juce::jmin(width(font, row_.setting) + 12, labelsRoom - partWidth);

        g.setFont(bold);
        g.setColour(colours_.textPrimary);
        g.drawText(row_.part, area.removeFromLeft(partWidth), juce::Justification::centredLeft, true);
        g.setFont(font);
        g.setColour(colours_.textMuted);
        g.drawText(row_.setting, area.removeFromLeft(settingWidth), juce::Justification::centredLeft, true);
        area.removeFromLeft(4);
        if (row_.before.isNotEmpty()) {
            auto beforeArea = area.removeFromLeft(beforeWidth + 2);
            g.setColour(colours_.textMuted.withMultipliedAlpha(0.7f));
            g.drawText(row_.before, beforeArea, juce::Justification::centredLeft, true);
            const float y = (float)beforeArea.getCentreY();
            g.drawLine((float)beforeArea.getX(), y, (float)beforeArea.getX() + (float)beforeWidth, y, 1.0f);
            g.setColour(colours_.textMuted);
            g.drawText(" -> ", area.removeFromLeft(arrow), juce::Justification::centred, false);
        }
        g.setColour(colours_.accent);
        g.drawText(row_.after, area, juce::Justification::centredLeft, true);
    }

private:
    PlanChangeRow row_;
    synth::theme::Colors colours_;
};

} // namespace synth
