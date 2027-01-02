#include "PointZoomBar.h"

#include "PointZoomView.h"

namespace synth::ui {

PointZoomBar::PointZoomBar() {
    setComponentID("pointZoomBar");
    setInterceptsMouseClicks(false, true); // the gap it stands in is the window's while the bar is hidden
    bar_.setTitle("Zoomed part of the curve");
    refreshTooltip(nullptr);
    bar_.setAutoHide(false); // shown and hidden here, with the app's fade
    bar_.setRangeLimits(0.0, 1.0, juce::dontSendNotification);
    bar_.setWantsKeyboardFocus(false);
    bar_.addListener(this);
    bar_.setVisible(false); // off until the view zooms, so its first showing fades too
    addChildComponent(bar_);
}

PointZoomBar::~PointZoomBar() {
    bar_.removeListener(this);
    if (view_ != nullptr)
        view_->onViewChanged = nullptr;
}

void PointZoomBar::attachTo(PointZoomView& view) {
    view_ = &view;
    view.onViewChanged = [this] { sync(); };
    sync();
}

void PointZoomBar::placeUnder(juce::Rectangle<int> plot) {
    setBounds(plot.withY(plot.getBottom() + 1).withHeight(kHeight));
}

void PointZoomBar::refreshTooltip(const ShortcutManager* shortcuts) { bar_.setTooltip(pointZoomBarTooltip(shortcuts)); }

// At fit the bar keeps its last place while it fades out.
void PointZoomBar::sync() {
    const auto& view = view_->view();
    if (!view.isFit())
        bar_.setCurrentRange(view.start, view.span, juce::dontSendNotification);
    fade_.setShown(!view.isFit());
}

void PointZoomBar::scrollBarMoved(juce::ScrollBar*, double newRangeStart) {
    if (view_ != nullptr)
        view_->setView({newRangeStart, view_->view().span});
}

} // namespace synth::ui
