// AudioClipEditorStrip: see the header. The grow is the shared one of everything that grows out of its opener.

#include "AudioClipEditorStrip.h"

#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

using popup_motion::Frame;
using popup_motion::Phase;

AudioClipEditorStrip::AudioClipEditorStrip(std::vector<Action> actions)
    : actions_(std::move(actions)) {
    setComponentID("audioEditorSelectionStrip");
    setTitle("Selected part");
    setMouseClickGrabsKeyboardFocus(false);
    for (const auto& action : actions_) {
        auto button = std::make_unique<ToolbarButton>(action.label);
        button->setComponentID(action.componentID);
        button->setMouseClickGrabsKeyboardFocus(false); // the editor keeps the keyboard, so its keys still answer
        button->setLook(ToolbarButtonLook::Neutral);    // the look of the timeline bar's own tools
        button->setLayout(ToolbarButtonLayout::InlineStrip);
        button->setIcon(action.icon, ToolbarGroup::Edit);
        button->setLabel(action.label, true);
        button->onClick = action.run;
        addAndMakeVisible(*button);
        buttons_.push_back(std::move(button));
    }
    setVisible(false);
}

AudioClipEditorStrip::~AudioClipEditorStrip() { driver_.stop(updater_); }

int AudioClipEditorStrip::widthFor(bool captions) const {
    int width = 2 * kSidePad + kGap * std::max(0, (int)buttons_.size() - 1);
    for (std::size_t i = 0; i < buttons_.size(); ++i)
        width += buttons_[i]->getPreferredWidthFor(captions ? actions_[i].label : juce::String());
    return width;
}

void AudioClipEditorStrip::setCaptions(bool shown) {
    if (shown == captions_)
        return;
    captions_ = shown;
    for (std::size_t i = 0; i < buttons_.size(); ++i)
        buttons_[i]->setLabel(actions_[i].label, shown);
    refresh(); // an icon-only button's tooltip names it
}

void AudioClipEditorStrip::refresh() {
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        buttons_[i]->setEnabled(actions_[i].enabled());
        setButtonTooltip(*buttons_[i], actions_[i].tooltip());
    }
}

void AudioClipEditorStrip::showAt(juce::Rectangle<int> anchor, juce::Rectangle<int> room) {
    setCaptions(widthFor(true) <= room.getWidth());
    const int width = std::min(widthFor(captions_), room.getWidth());
    const int x =
        std::clamp(anchor.getCentreX() - width / 2, room.getX(), std::max(room.getX(), room.getRight() - width));
    setBounds(x, std::max(room.getY(), room.getBottom() - kHeight), width, kHeight);
    resized(); // the captions may have changed at the same size
    refresh();
    if (shown_) {
        apply(frame_); // the pivot moved with the bounds
        return;
    }
    shown_ = true;
    setInterceptsMouseClicks(true, true);
    setVisible(true);
    play(Phase::In);
}

void AudioClipEditorStrip::hide() {
    if (!shown_)
        return;
    shown_ = false;
    setInterceptsMouseClicks(false, false);
    if (hasKeyboardFocus(true) && onFocusLeft)
        onFocusLeft();
    play(Phase::Out);
}

void AudioClipEditorStrip::hideNow() {
    shown_ = false;
    driver_.stop(updater_);
    setInterceptsMouseClicks(false, false);
    setVisible(false);
    apply({0.0f, 1.0f, {}});
}

// A turn halfway starts from what is on screen: in from the size and opacity it had shrunk to, out from those it had
// grown to.
void AudioClipEditorStrip::play(Phase phase) {
    const bool in = phase == Phase::In;
    const auto land = [this, in] {
        setVisible(in);
        apply({in ? 1.0f : 0.0f, 1.0f, {}});
    };
    const bool reduce = prefersReducedMotion();
    auto style = popup_motion::growStyle();
    const double ms = popup_motion::durationMs(phase, reduce, style);
    if (ms <= 0.0 || !FadeVisibility::canAnimateIn(this)) {
        driver_.stop(updater_);
        land();
        return;
    }
    const auto from = frame_;
    if (in && from.alpha > 0.0f)
        style.inStartScale = from.scale;
    const auto step = [this, phase, in, reduce, style, from](float t) {
        auto next = popup_motion::frameAt(phase, popup_motion::ease(phase, t, style), {0, 0}, reduce, style, t);
        if (in) {
            next.alpha = std::max(next.alpha, from.alpha);
        } else {
            next.alpha *= from.alpha;
            next.scale *= from.scale;
        }
        apply(next);
    };
    step(0.0f);
    driver_.start(updater_, ms, [](float t) { return t; }, step, land);
}

void AudioClipEditorStrip::apply(Frame frame) {
    frame_ = frame;
    setAlpha(std::clamp(frame.alpha, 0.0f, 1.0f));
    const auto rest = getBounds().toFloat(); // the untransformed bounds
    setTransform(frame.scale == 1.0f
                     ? juce::AffineTransform()
                     : juce::AffineTransform::scale(frame.scale, frame.scale, rest.getCentreX(), rest.getBottom()));
}

std::vector<juce::Component*> AudioClipEditorStrip::stops() const {
    std::vector<juce::Component*> out;
    if (shown_)
        for (const auto& button : buttons_)
            out.push_back(button.get());
    return out;
}

ToolbarButton* AudioClipEditorStrip::buttonFor(const juce::String& componentID) const {
    for (const auto& button : buttons_)
        if (button->getComponentID() == componentID)
            return button.get();
    return nullptr;
}

void AudioClipEditorStrip::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto area = getLocalBounds().toFloat();
    g.setColour(theme.colors.surfaceHi.withAlpha(1.0f));
    g.fillRoundedRectangle(area, kCornerRadius);
    g.setColour(theme.colors.accent);
    g.drawRoundedRectangle(area.reduced(0.75f), kCornerRadius - 0.75f, 1.5f);
}

void AudioClipEditorStrip::resized() {
    auto area = getLocalBounds().reduced(kSidePad, 1);
    for (auto& button : buttons_) {
        button->setBounds(area.removeFromLeft(button->getPreferredWidth()));
        area.removeFromLeft(kGap);
    }
}

} // namespace synth::ui
