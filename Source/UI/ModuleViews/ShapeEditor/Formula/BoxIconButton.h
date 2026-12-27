#pragma once

// BoxIconButton.h -- the "Draw or type" box's small line-art buttons: an icon alone (a pen, the magnet, the arrows that
// grow the box) or an icon with its words beside it (a Tidy up row). A lit one is filled with the accent.
#include "UI/Layout/FadeAmount.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShape.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

enum class BoxGlyph { select, grow, shrink, magnet, plus, fullHeight, centre, joinEnds, reverse, flip };

/** The glyph as a path in a 24 x 24 box. */
juce::Path boxGlyphPath(BoxGlyph glyph);
/** Strokes a path of the 24 x 24 box centred in `area`, as every icon of the box is drawn. */
void strokeBoxIcon(juce::Graphics& g, juce::Path icon, juce::Rectangle<float> area, juce::Colour colour);

class BoxIconButton final : public juce::Button {
public:
    /** `name` is what a screen reader says and the tooltip starts with. */
    BoxIconButton(const juce::String& name, juce::Path icon, float iconSize = 14.0f);

    void setIcon(juce::Path icon);
    /** Shows the button's name beside its icon. */
    void setShowsName(bool shows);

    void paintButton(juce::Graphics& g, bool over, bool down) override;
    void enablementChanged() override { repaint(); }

private:
    void buttonStateChanged() override;

    juce::Path icon_;
    float iconSize_;
    bool showsName_ = false;
    FadeAmount hover_{*this}, lit_{*this};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BoxIconButton)
};

} // namespace synth::ui
