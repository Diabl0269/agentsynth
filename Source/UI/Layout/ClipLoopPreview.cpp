#include "ClipLoopPreview.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/IconButton.h"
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
    paintGlyphPill(g, *this, getToggleState() ? synth::theme::Glyph::Stop : synth::theme::Glyph::Play, highlighted,
                   down);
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
    button_.setTooltip(
        unavailable_.isNotEmpty()
            ? unavailable_
            : formatShortcutHint(playing_ ? actiontext::kStopClipTip : actiontext::kPlayClipTip,
                                 shortcutHintFor(shortcuts_, "drumMachinePlayClip", kPlayClipDefaultKey)));
}

void ClipLoopPreview::setUnavailable(const juce::String& reason) {
    if (reason == unavailable_)
        return;
    unavailable_ = reason;
    if (reason.isNotEmpty())
        stop();
    button_.setEnabled(reason.isEmpty());
    refreshTexts();
}

bool ClipLoopPreview::handleKey(const juce::KeyPress& key) {
    bool matches = key == kPlayClipDefaultKey;
    if (shortcuts_ != nullptr) {
        const auto binding = shortcuts_->getBinding("drumMachinePlayClip"); // invalid: the user cleared it
        matches = binding.isValid() && ShortcutManager::keyPressMatches(binding, key);
    }
    if (matches && unavailable_.isEmpty())
        toggle();
    else if (matches && onRefused)
        onRefused();
    return matches;
}

bool ClipLoopPreview::isLoopRunning() const {
    return hooks_.clipPreviewBeat && std::isfinite(hooks_.clipPreviewBeat());
}

// The button can only be trusted as far as the audio side agrees: the module ends a loop on its own (the song started,
// the track went, a device restart), and the UI hears of it only from the playhead frames. A press acts on the real
// state, so a loop that already ended is forgotten first and the press starts it again instead of "stopping" silence.
void ClipLoopPreview::forgetLoopThatEnded() {
    if (playing_ && hooks_.clipPreviewBeat && !isLoopRunning())
        stop();
}

void ClipLoopPreview::toggle() {
    if (startAfterSongStops_) { // a second press before the song has stopped takes the first one back
        startAfterSongStops_ = false;
        return;
    }
    forgetLoopThatEnded();
    if (playing_)
        stop();
    else
        start();
}

// Loops the clip's own range. The owner answers false when nothing can play it. With the song playing, the press
// switches to the clip: the owner stops the song, and the loop starts on the poll that sees it stopped. Both go through
// the transport's own order, so the module never takes the loop request in a block that still plays the song.
void ClipLoopPreview::start() {
    double start = 0.0, end = 0.0;
    if (!clipRange || !hooks_.onStartClipPreview || !clipRange(start, end) || !(end > start))
        return;
    if (!playing_ && hooks_.onStopSongForClipPreview && hooks_.onStopSongForClipPreview()) {
        startAfterSongStops_ = true;
        return;
    }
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
    startAfterSongStops_ = false; // every way the loop ends also cancels one waiting to start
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

void ClipLoopPreview::transportChanged(bool songPlaying) {
    if (songPlaying) {
        if (playing_)
            stop(); // the song takes over; the module has ended (or will end) the loop's notes itself
        return;
    }
    if (startAfterSongStops_) {
        startAfterSongStops_ = false;
        start();
    }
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
