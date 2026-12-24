// CableScopePopup.cpp -- the scope's box: the shared tooltip skin, a caption and the card scope's own waveform. Its
// FadeVisibility owns the alpha, and visibilityChanged stops the waveform's timer with it.
#include "UI/Graph/CableScope/CableScopePopup.h"

namespace synth::ui {

namespace {
constexpr int kInset = 6;
constexpr int kCaptionHeight = 16;
constexpr int kGapFromPointer = 16;
constexpr int kEdgeMargin = 6;
} // namespace

CableScopePopup::CableScopePopup(VisualBuffer& ring)
    : ring_(ring)
    , scope_(ring) {
    setComponentID("cableScope");
    setTitle("Cable scope");
    // Never under the mouse: the canvas would see the pointer leave the cable and hide the box it had just shown.
    setInterceptsMouseClicks(false, false);
    scope_.setAccessible(false); // the box speaks for it
    addChildComponent(scope_);
    setSize(kWidth, kHeight);
    setVisible(false);
}

void CableScopePopup::setCaption(const juce::String& caption) {
    if (caption == caption_)
        return;
    caption_ = caption;
    setTitle("Cable scope: " + caption);
    setDescription("Live waveform of what this cable carries");
    repaint();
}

juce::Rectangle<int> CableScopePopup::placeAt(juce::Point<int> at, juce::Rectangle<int> area,
                                              const std::vector<juce::Rectangle<int>>& avoid) {
    const auto view = area.reduced(kEdgeMargin);
    const juce::Rectangle<int> box(at.x - kWidth / 2, at.y - kGapFromPointer - kHeight, kWidth, kHeight);
    const auto below = box.withY(at.y + kGapFromPointer);
    const auto fits = [&](const juce::Rectangle<int>& r) {
        return r.getY() >= view.getY() && r.getBottom() <= view.getBottom() &&
               std::none_of(avoid.begin(), avoid.end(), [&](const auto& a) { return a.intersects(r); });
    };
    const auto above = box.constrainedWithin(view);
    if (fits(box.withX(above.getX())))
        return above;
    if (const auto placed = below.withX(above.getX()); fits(placed))
        return placed;
    return box.getY() >= view.getY() ? above : below.constrainedWithin(view);
}

juce::Rectangle<int> CableScopePopup::placeAlong(const std::vector<juce::Point<int>>& spots, juce::Rectangle<int> area,
                                                 juce::Rectangle<int> panel) {
    const auto clear = [&](const juce::Rectangle<int>& box) { return !box.intersects(panel); };
    for (const auto at : spots)
        if (const auto box = placeAt(at, area, {panel}); area.contains(at) && !panel.contains(at) && clear(box))
            return box;
    const auto box = placeAt(spots.front(), area, {panel});
    if (clear(box))
        return box;
    for (const int y : {panel.getY() - kEdgeMargin - kHeight, panel.getBottom() + kEdgeMargin})
        if (const auto past = box.withY(y); area.reduced(kEdgeMargin).contains(past))
            return past;
    return box;
}

void CableScopePopup::setShown(bool shown) { fade_.setShown(shown); }

void CableScopePopup::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    synth::theme::paintTooltipBox(g, getLocalBounds().toFloat(), theme);
    g.setColour(theme.colors.textPrimary);
    g.setFont(juce::FontOptions(theme.type.label));
    g.drawText(caption_, getLocalBounds().reduced(kInset, 3).removeFromTop(kCaptionHeight),
               juce::Justification::centredLeft, true);
}

void CableScopePopup::resized() {
    scope_.setBounds(getLocalBounds().reduced(kInset).withTrimmedTop(kCaptionHeight - 2));
}

// A scope runs its timer while it is visible itself, whatever its parent is.
void CableScopePopup::visibilityChanged() { scope_.setVisible(isVisible()); }

std::unique_ptr<juce::AccessibilityHandler> CableScopePopup::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::image);
}

void CableScopePopup::addTestModeState(juce::DynamicObject& into) const {
    into.setProperty("shown", isShown());
    into.setProperty("caption", caption_);
    into.setProperty("peak", (double)ring_.peakMagnitude());
}

} // namespace synth::ui
