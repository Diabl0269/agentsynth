#include "ClipLoopPreview.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Theme/IconGlyphs.h"
#include <cmath>
#include <limits>

namespace synth::ui {

namespace {
const juce::KeyPress kPlayClipDefaultKey(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier, 0);
} // namespace

void ClipLoopButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    if (getWidth() >= kMinTextWidth) {
        juce::TextButton::paintButton(g, highlighted, down);
        return;
    }
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground(g, *this, findColour(on ? buttonOnColourId : buttonColourId), highlighted,
                                          down);
    synth::theme::paintGlyph(g, on ? synth::theme::Glyph::Stop : synth::theme::Glyph::Play,
                             getLocalBounds().toFloat().reduced(6.0f, 3.0f),
                             findColour(on ? textColourOnId : textColourOffId));
}

juce::String ClipLoopButton::getTooltip() {
    const auto tip = juce::TextButton::getTooltip();
    const bool iconOnly = getWidth() > 0 && getWidth() < kMinTextWidth; // not before layout
    return !iconOnly ? tip : getTitle() + ": " + tip;
}

ClipLoopPreview::ClipLoopPreview(juce::Component& editor, ClipLoopHooks& hooks, const juce::String& buttonId)
    : editor_(editor)
    , hooks_(hooks)
    , fade_(editor) {
    editor.addAndMakeVisible(button_);
    fade_.repaintArea = [this] {
        return lineStrip ? lineStrip(songBeat_).getUnion(lineStrip(loopBeat_)) : editor_.getLocalBounds();
    };
    button_.setComponentID(buttonId);
    button_.setClickingTogglesState(false);
    button_.setMouseClickGrabsKeyboardFocus(false); // the grid keeps its keys after a click
    button_.onClick = [this] { toggle(); };
    refreshTexts();
}

void ClipLoopPreview::setShortcutManager(const ShortcutManager* manager) {
    shortcuts_ = manager;
    refreshTexts();
}

void ClipLoopPreview::refreshTexts() {
    const juce::String label = playing_ ? actiontext::kStopClip : actiontext::kPlayClip;
    button_.setTitle(label);
    button_.setButtonText(label);
    button_.setTooltip(formatShortcutHint(playing_ ? actiontext::kStopClipTip : actiontext::kPlayClipTip,
                                          shortcutHintFor(shortcuts_, "drumMachinePlayClip", kPlayClipDefaultKey)));
}

bool ClipLoopPreview::handleKey(const juce::KeyPress& key) {
    bool matches = key == kPlayClipDefaultKey;
    if (shortcuts_ != nullptr) {
        const auto binding = shortcuts_->getBinding("drumMachinePlayClip"); // invalid: the user cleared it
        matches = binding.isValid() && ShortcutManager::keyPressMatches(binding, key);
    }
    if (matches)
        toggle();
    return matches;
}

void ClipLoopPreview::toggle() {
    if (playing_)
        stop();
    else
        start();
}

// Loops the clip's own range. The owner answers false when nothing can play it.
void ClipLoopPreview::start() {
    double start = 0.0, end = 0.0;
    if (!clipRange || !hooks_.onStartClipPreview || !clipRange(start, end) || !(end > start))
        return;
    if (!hooks_.onStartClipPreview(start, end)) {
        stop(); // a restart the owner can no longer serve ends the loop
        return;
    }
    const bool changed = !playing_;
    playing_ = true;
    start_ = start;
    end_ = end;
    if (changed)
        loopBeat_ = start;
    button_.setToggleState(true, juce::dontSendNotification);
    refreshTexts();
    fade_.setShown(true);
    if (changed && hooks_.onClipPreviewChanged)
        hooks_.onClipPreviewChanged(true);
    editor_.repaint();
}

void ClipLoopPreview::stop() {
    if (!playing_)
        return;
    playing_ = false;
    if (hooks_.onStopClipPreview)
        hooks_.onStopClipPreview();
    button_.setToggleState(false, juce::dontSendNotification);
    refreshTexts();
    fade_.setShown(false);
    if (hooks_.onClipPreviewChanged)
        hooks_.onClipPreviewChanged(false);
    editor_.repaint();
}

void ClipLoopPreview::clipMayHaveMoved() {
    double start = 0.0, end = 0.0;
    if (playing_ && clipRange && clipRange(start, end) && (start != start_ || end != end_))
        this->start();
}

void ClipLoopPreview::follow(double& beat) {
    if (std::isfinite(beat))
        songBeat_ = beat;
    if (!playing_)
        return;
    const double polled = hooks_.clipPreviewBeat ? hooks_.clipPreviewBeat() : std::numeric_limits<double>::quiet_NaN();
    if (std::isfinite(polled))
        beat = loopBeat_ = polled;
    else
        stop();
}

void ClipLoopPreview::paintPlayhead(juce::Graphics& g, juce::Rectangle<int> grid, float width, juce::Colour colour,
                                    int lineX, const std::function<double(double)>& beatToX) const {
    const auto line = [&](int x, float alpha) {
        if (alpha <= 0.0f || x < grid.getX() || x > grid.getRight())
            return;
        g.setColour(colour.withMultipliedAlpha(alpha));
        g.fillRect(static_cast<float>(x) - width * 0.5f, static_cast<float>(grid.getY()), width,
                   static_cast<float>(grid.getHeight()));
    };
    const float loop = fade_.value();
    if (loop <= 0.0f) {
        line(lineX, 1.0f);
        return;
    }
    line(juce::roundToInt(beatToX(songBeat_)), 1.0f - loop);
    line(juce::roundToInt(beatToX(loopBeat_)), loop);
}

} // namespace synth::ui
