// SoundBrowserDetails.cpp -- which details a sound's row, spoken text and footer list (Preferences "Sound list: show
// ..."), and the cross-fade from the old details to the new ones when that changes.
#include "UI/Layout/ReducedMotion.h"
#include "UI/Library/SoundBrowser/SoundBrowserComponent.h"
#include "UI/Library/SoundBrowser/SoundBrowserText.h"

namespace synth::ui {

void SoundBrowserComponent::setDetailFields(const SoundDetailFields& fields, bool animate) {
    if (fields == detailFields_)
        return;
    detailAnim_.completeForTest(); // a change during a fade starts from where that fade was going
    previousDetailFields_ = detailFields_;
    detailFields_ = fields;
    for (auto& row : rows_)
        if (row.kind == RowKind::Sound && row.entry.has_value())
            row.detail = soundDetailText(*row.entry, detailFields_);
    refreshAccessibilityValue();

    if (!animate || (!isShowing() && !animateOffscreenForTest_)) {
        detailFade_ = 1.0f;
        repaint();
        return;
    }
    if (!vblank_.has_value())
        vblank_.emplace(this);
    detailFade_ = 0.0f;
    detailAnim_.start(
        *vblank_, motionMs(160.0, 80.0), easeOutCubic,
        [this](float t) {
            detailFade_ = t;
            repaint();
        },
        [this] {
            detailFade_ = 1.0f;
            repaint();
        });
    repaint();
}

juce::String SoundBrowserComponent::shownDetailText(int index) const {
    if (index < 0 || index >= (int)rows_.size() || rows_[(size_t)index].kind != RowKind::Sound)
        return {};
    return soundDetailTextFitting(*rows_[(size_t)index].entry, juce::Font(juce::FontOptions(12.0f)),
                                  soundDetailMaxWidth(contentWidth()), detailFields_);
}

juce::String SoundBrowserComponent::footerLineForTest(int index) const {
    if (index < 0 || index >= (int)rows_.size() || rows_[(size_t)index].kind != RowKind::Sound)
        return {};
    return soundFooterLine(*rows_[(size_t)index].entry, detailFields_);
}

juce::String SoundBrowserComponent::spokenRowForTest() const { return getAccessibilityValueText(); }

} // namespace synth::ui
