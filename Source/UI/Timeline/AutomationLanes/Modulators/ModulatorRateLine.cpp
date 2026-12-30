// Concern: the modulator row's second line -- the places of Sync and the two rate controls, the cross-fade between
// them, and which of them can be used at the line's current opacity.
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRateLine.h"

#include "Modules/LfoRateDivisions.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {
std::unique_ptr<juce::Slider> makeFineDragSlider(); // FineDragSlider.h, whose reach is capped
}

namespace synth::ui {

std::unique_ptr<juce::Slider> makeFineDragSlider(); // FineDragSlider.h; not included, that header is wide

namespace {
constexpr int kControlHeight = 17;
constexpr int kSyncGap = 2;
constexpr double kSyncFadeMs = 160.0;
constexpr float kReadoutFontSize = 9.5f;
} // namespace

ModulatorRateLine::ModulatorRateLine()
    : hz_(synth::ui::makeFineDragSlider()) {
    setComponentID("modulatorRateLine");
    setInterceptsMouseClicks(false, true); // a press between the controls is the row's
    note_.setChoices(synth::lfoRateDivisions());
    hz_->setSliderStyle(juce::Slider::LinearBar);
    hz_->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    hz_->setNormalisableRange(juce::NormalisableRange<double>(0.01, 20.0, 0.01, 0.5));
    hz_->textFromValueFunction = [](double v) { return juce::String(v, v < 10.0 ? 2 : 1) + " Hz"; };
    sync_.setButtonText(actiontext::kSync);
    setTogglePillStyle(sync_, true);
    setTogglePillGlyph(sync_, synth::theme::kSyncGlyph);
    setTogglePillChip(sync_, true);
    int order = 0;
    for (juce::Component* c : std::initializer_list<juce::Component*>{&sync_, &note_, hz_.get()}) {
        c->setMouseClickGrabsKeyboardFocus(false);
        c->setExplicitFocusOrder(++order);
        addChildComponent(c);
    }
    applyLook();
}

ModulatorRateLine::~ModulatorRateLine() = default;

// The rate slot is the same rectangle in both modes, so a flip moves nothing.
void ModulatorRateLine::resized() {
    auto line = juce::Rectangle<int>(0, 0, getWidth(), kHeight).withSizeKeepingCentre(getWidth(), kControlHeight);
    sync_.setBounds(line.removeFromLeft(kSyncWidth));
    line.removeFromLeft(kSyncGap);
    auto slot = line.withWidth(juce::jmin(kSlotWidth, line.getWidth()));
    note_.setBounds(slot.withWidth(juce::jmin(kNoteWidth, slot.getWidth())));
    readout_ = slot.removeFromRight(kReadoutWidth);
    hz_->setBounds(slot.reduced(0, 2));
}

// Polled with the live value, so only a change does anything. Keyboard focus on the rate control that goes moves to the
// one that comes.
void ModulatorRateLine::setSynced(bool synced, bool land) {
    if (synced == synced_) {
        if (land && fade_.isRunning()) {
            fade_.stop(updater_);
            noteShare_ = synced ? 1.0f : 0.0f;
            applyLook();
        }
        return;
    }
    juce::Component& leaving = synced ? static_cast<juce::Component&>(*hz_) : note_;
    juce::Component& arriving = synced ? static_cast<juce::Component&>(note_) : *hz_;
    const bool hadFocus = leaving.hasKeyboardFocus(true);
    synced_ = synced;
    const float from = noteShare_;
    const float to = synced ? 1.0f : 0.0f;
    if (land || !FadeVisibility::canAnimateIn(this) || prefersReducedMotion()) {
        fade_.stop(updater_);
        noteShare_ = to;
        applyLook();
    } else {
        applyLook();
        fade_.start(
            updater_, kSyncFadeMs, easeOutCubic,
            [this, from, to](float t) {
                noteShare_ = from + (to - from) * t;
                applyLook();
            },
            [this, to] {
                noteShare_ = to;
                applyLook();
            });
    }
    if (hadFocus && arriving.isShowing())
        arriving.grabKeyboardFocus();
}

// The line's look at each height is read off these points, straight between them.
float ModulatorRateLine::opacityAt(int rowHeight) {
    struct Point {
        float height, opacity;
    };
    constexpr Point points[] = {{22.0f, 0.0f}, {27.0f, 0.15f}, {33.0f, 0.55f}, {40.0f, 1.0f}};
    const auto h = (float)rowHeight;
    if (h <= points[0].height)
        return 0.0f;
    for (size_t i = 1; i < std::size(points); ++i)
        if (h <= points[i].height)
            return juce::jmap(h, points[i - 1].height, points[i].height, points[i - 1].opacity, points[i].opacity);
    return 1.0f;
}

void ModulatorRateLine::setLineOpacity(float opacity) {
    if (lineOpacity_ == opacity)
        return;
    const bool wasLive = isLive();
    lineOpacity_ = opacity;
    if (wasLive && !isLive() && hasKeyboardFocus(true) && onFocusLeaving)
        onFocusLeaving();
    applyLook();
}

// The line's opacity is put on the controls, not on this component, whose own alpha the row's source swap animates.
// Only what is there to stay can be used: never the rate control that is fading out.
void ModulatorRateLine::applyLook() {
    const auto show = [this](juce::Component& c, float share, bool stays) {
        const float alpha = lineOpacity_ * share;
        c.setAlpha(alpha);
        c.setVisible(alpha > 0.0f || (stays && isLive()));
        const bool usable = stays && isLive();
        c.setInterceptsMouseClicks(usable, usable);
        c.setWantsKeyboardFocus(usable);
        c.setAccessible(usable);
    };
    show(sync_, 1.0f, true);
    show(note_, noteShare_, synced_);
    show(*hz_, 1.0f - noteShare_, !synced_);
    repaint();
}

bool ModulatorRateLine::hasControlAt(juce::Point<int> point) const {
    const auto has = [point](const juce::Component& c) { return c.isVisible() && c.getBounds().contains(point); };
    return isVisible() && isLive() && (has(sync_) || (synced_ ? has(note_) : has(*hz_)));
}

// The Hz value stands beside its bar: a text box in the slider would be one more nameless stop for a screen reader, and
// over the bar the cap would cover it. The Sync chip paints its own ring.
void ModulatorRateLine::paintOverChildren(juce::Graphics& g) {
    if (hz_->isVisible()) {
        g.setColour(synth::theme::themeOf(*this).colors.textPrimary.withMultipliedAlpha(hz_->getAlpha()));
        g.setFont(juce::Font(juce::FontOptions(kReadoutFontSize)));
        g.drawText(hz_->getTextFromValue(drawnValueOf(*hz_)), readout_, juce::Justification::centredRight, false);
    }
    for (juce::Component* c : std::initializer_list<juce::Component*>{&note_, hz_.get()})
        if (c->isVisible())
            synth::ui::paintFocusRing(g, c->getBounds().toFloat().expanded(1.0f), *c, 3.0f);
}

} // namespace synth::ui
