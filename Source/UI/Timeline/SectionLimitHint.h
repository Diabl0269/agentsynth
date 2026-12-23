#pragma once

#include "UI/Timeline/AutomationLanes/PointReadout/PointValueBubble.h"

// SectionLimitHint -- the small text beside the pointer while a drag is held by its section's end (texts in
// SectionCapMessages.h). Painted by its owner (call paint() last), fades like PointValueBubble, and hides itself
// when the owner is hidden. Message thread only; the owner must outlive it.
namespace synth::ui {

class SectionLimitHint final : private juce::ComponentListener {
public:
    explicit SectionLimitHint(juce::Component& owner);
    ~SectionLimitHint() override;

    // A new gesture starts: hides, and forgets that the last one showed the hint.
    void press();
    // `text` null while the drag is not capped; `pointer` in owner coordinates.
    void update(const char* text, juce::Point<float> pointer);
    void hide() { bubble_.hide(); }
    void paint(juce::Graphics& g) { bubble_.paint(g); }

    // Whether the hint appeared since the last press(): such a gesture's release adds no toast.
    bool wasShown() const noexcept { return wasShown_; }
    // Empty when hidden.
    juce::String getShownText() const { return bubble_.isShown() ? bubble_.getText() : juce::String(); }
    float getOpacity() const noexcept { return bubble_.getOpacity(); }
    juce::Rectangle<int> getBounds() const { return bubble_.getBounds(); }

private:
    void componentVisibilityChanged(juce::Component& component) override;

    juce::Component& owner_;
    PointValueBubble bubble_;
    bool wasShown_ = false;
};

} // namespace synth::ui
