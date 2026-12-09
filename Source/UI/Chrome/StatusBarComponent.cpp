#include "StatusBarComponent.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReadOnlyTextValue.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace {
// Mute-button slot (matches resized()'s `getWidth() - kMuteSlotWidth` and the `padH` every text
// segment in paint() insets from the edges).
constexpr int kMuteSlotWidth = 28;
constexpr int kPadH = 6;
// Matches the voice-count draw's own width in paint() (`rightEdge - kVoiceSlotWidth`).
constexpr int kVoiceSlotWidth = 80;
// The CPU % segment, right after the patch name. Named (unlike when it was inline in paint()) so
// getTooltipForPosition() can hit-test the exact same range paint() draws into.
constexpr int kCpuX = 170;
constexpr int kCpuWidth = 60;

// Transport cluster geometry: play/stop glyph button + "bar.beat.ticks   BPM" readout, placed
// right after the round-trip segment (x=236, width 90 — see paint()). Named constants here (unlike
// the older segments' inline literals) because, unlike the round-trip TEXT, the play/stop button is
// a live child component: resized() has to run the exact same fit check paint() uses so it can
// actually hide the button, not merely skip drawing over it.
constexpr int kRoundTripX = 236;
constexpr int kRoundTripWidth = 90;
constexpr int kTransportGap = 6;
constexpr int kTransportX = kRoundTripX + kRoundTripWidth + kTransportGap;
constexpr int kTransportButtonSize = 16;
constexpr int kTransportTextGap = 4;
constexpr int kTransportTextWidth = 118;
constexpr int kTransportClusterWidth = kTransportButtonSize + kTransportTextGap + kTransportTextWidth;
} // namespace

// ---------------------------------------------------------------------------
// A hidden 1x1 child (id "statusBar") so the bar's header need not include the test-mode state interface.
class StatusBarComponent::StateProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit StateProbe(const StatusBarComponent& bar)
        : bar_(bar) {
        setComponentID("statusBar");
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        into.setProperty("message", bar_.transientMessage_);
        into.setProperty("voices", bar_.voices_);
        into.setProperty("cpuPercent", (double)bar_.cpuPct_);
        into.setProperty("roundTrip", bar_.roundTripText_);
    }

private:
    const StatusBarComponent& bar_;
};

StatusBarComponent::StatusBarComponent() {
    setTitle("Status bar");
    setComponentID("statusBarStrip"); // the bar itself; "statusBar" is its state probe
    stateProbe_ = std::make_unique<StateProbe>(*this);
    addChildComponent(*stateProbe_);
    addAndMakeVisible(masterMuteButton_);

    transportButton_.setGlyphWhenOn(synth::theme::Glyph::Stop); // playing: accent, shows the stop square
    addAndMakeVisible(transportButton_);
    transportButton_.setComponentID("statusBarTransportPlayStop");
    transportButton_.setClickingTogglesState(false); // the transport is the truth — see updateTransport()
    transportButton_.setTooltip("Play / Stop");
    // Without this, Button::getButtonText() (this button's ctor "name" argument,
    // "statusBarTransportPlayStop") leaks as the AX title -- see
    // ButtonAccessibilityHandler::getTitle()'s own fallback.
    transportButton_.setTitle("Play / Stop");
}

// ---------------------------------------------------------------------------
void StatusBarComponent::update(float cpuPct, int voices, const juce::String& patch) {
    const bool changed = (std::abs(cpuPct - lastCpu_) > 0.5f) || (voices != lastVoices_) || (patch != lastPatch_);
    if (!changed)
        return;

    cpuPct_ = cpuPct;
    voices_ = voices;
    patchName_ = patch;
    lastCpu_ = cpuPct;
    lastVoices_ = voices;
    lastPatch_ = patch;

    repaint();
}

// ---------------------------------------------------------------------------
void StatusBarComponent::updateRoundTripLatency(double milliseconds, bool available) {
    const juce::String text = formatRoundTrip(milliseconds, available);
    if (text == roundTripText_)
        return; // nothing a repaint would change

    roundTripText_ = text;
    ++roundTripRepaintCount_;
    repaint();
}

// ---------------------------------------------------------------------------
void StatusBarComponent::updateTransport(bool playing, const juce::String& positionText, double bpm) {
    const juce::String text = positionText + "   " + juce::String(bpm, 1) + " BPM";
    const bool changed = (playing != transportPlaying_) || (text != transportDisplayText_);
    if (!changed)
        return;

    transportPlaying_ = playing;
    transportDisplayText_ = text;
    transportPositionText_ = positionText;
    transportBpm_ = bpm;
    transportButton_.setToggleState(playing, juce::dontSendNotification);
    ++transportRepaintCount_;
    repaint();
}

// ---------------------------------------------------------------------------
// The painted text has no components for a screen reader to walk, so the bar speaks as one value built
// from the same visibility rules paint() uses.
juce::String StatusBarComponent::getAccessibilityText() const {
    if (transientMessage_.isNotEmpty())
        return transientMessage_;

    juce::StringArray items;
    items.add(formatPatch(patchName_));
    items.add("CPU " + juce::String(juce::roundToInt(cpuPct_)) + "%");
    if (isRoundTripSegmentVisible())
        items.add(roundTripText_.endsWith("ms") ? roundTripText_ : "RT unavailable");
    if (transportClusterFits_ && transportDisplayText_.isNotEmpty()) {
        items.add("position " + transportPositionText_);
        const bool wholeBpm = std::abs(transportBpm_ - std::round(transportBpm_)) < 0.05;
        items.add((wholeBpm ? juce::String(juce::roundToInt(transportBpm_)) : juce::String(transportBpm_, 1)) + " BPM");
    }
    items.add(formatVoices(voices_));
    return items.joinIntoString(", ");
}

std::unique_ptr<juce::AccessibilityHandler> StatusBarComponent::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::group, juce::AccessibilityActions{},
        juce::AccessibilityHandler::Interfaces{
            std::make_unique<synth::ui::ReadOnlyTextValue>([this] { return getAccessibilityText(); })});
}

// ---------------------------------------------------------------------------
bool StatusBarComponent::isRoundTripSegmentVisible() const noexcept {
    const int rightEdge = getWidth() - kMuteSlotWidth - kPadH;
    return roundTripText_.isNotEmpty() && kRoundTripX + kRoundTripWidth <= rightEdge - kVoiceSlotWidth - kPadH;
}

// ---------------------------------------------------------------------------
// getTooltip()/getTooltipForPosition() — see the header's class comment and the two methods' own
// comments for why this exists (painted text has no component of its own for juce::TooltipWindow
// to hit-test) and why the mapping is split into a pure, testable half.
juce::String StatusBarComponent::getTooltip() { return getTooltipForPosition(synth::ui::pointerIn(*this)); }

juce::String StatusBarComponent::getTooltipForPosition(juce::Point<int> localPosition) const {
    if (transientMessage_.isNotEmpty())
        return {}; // the transient message covers this row; nothing painted underneath to explain

    if (localPosition.y < 0 || localPosition.y >= getHeight())
        return {};

    const int x = localPosition.x;

    // CPU % — AudioEngine::isHosted() ? 0.0f : deviceManager.getCpuUsage() * 100.0, read at
    // MainComponent::timerCallback's 5 Hz status-bar poll (see docs/layout/chrome.md). getCpuUsage() is
    // JUCE's own "proportion of the audio callback's time budget spent in the callback" figure.
    if (x >= kCpuX && x < kCpuX + kCpuWidth)
        return "Audio-engine DSP load: percentage of the audio callback's time budget spent "
               "rendering this block.";

    // Round trip — AudioEngine::getRecordingLatencySamples() (input device + graph + output
    // device), converted to ms at the transport's sample rate; see updateRoundTripLatencyReadout()
    // and this class's own updateRoundTripLatency() doc comment. Only "hit" while actually drawn.
    if (isRoundTripSegmentVisible() && x >= kRoundTripX && x < kRoundTripX + kRoundTripWidth)
        return "Round-trip latency: input device + audio graph + output device delay - the amount "
               "a recorded take is shifted back to line it up.";

    // Transport position + tempo readout — only "hit" while the cluster fits and has a reading.
    if (transportClusterFits_ && transportDisplayText_.isNotEmpty()) {
        const int transportTextX = kTransportX + kTransportButtonSize + kTransportTextGap;
        if (x >= transportTextX && x < transportTextX + kTransportTextWidth)
            return "Playback position (bar.beat.ticks) and tempo (BPM).";
    }

    return {};
}

// ---------------------------------------------------------------------------
void StatusBarComponent::showMessage(const juce::String& msg, int durationMs) {
    const juce::String previous = displayedMessage_;
    transientMessage_ = msg;
    displayedMessage_ = msg;
    messageIsSticky_ = false;
    fadeMessageTo(true, previous);
    // (Re-)start the single-shot auto-clear timer: fires once.
    startTimer(durationMs);
}

// ---------------------------------------------------------------------------
void StatusBarComponent::showStickyMessage(const juce::String& msg) {
    stopTimer(); // no auto-clear -- clearMessage()/a later showMessage() ends it
    const juce::String previous = displayedMessage_;
    transientMessage_ = msg;
    displayedMessage_ = msg;
    messageIsSticky_ = true;
    fadeMessageTo(true, previous);
}

// ---------------------------------------------------------------------------
void StatusBarComponent::clearMessage() {
    if (!messageIsSticky_)
        return; // nothing sticky is showing: empty, or a transient message running its own timer
    transientMessage_ = {};
    messageIsSticky_ = false;
    fadeMessageTo(false);
}

// ---------------------------------------------------------------------------
void StatusBarComponent::timerCallback() {
    stopTimer();
    transientMessage_ = {};
    fadeMessageTo(false);
}

// ---------------------------------------------------------------------------
// The message and the normal text cross-fade on one tween (messageAlpha_). Off screen, or with
// Animations Off, the final state lands before this returns. A message that replaces another
// keeps the current opacity; a clear mid fade-in turns round from where it is.
// A message that replaces a different, fully visible one (`replaced`) cross-fades old out / new in
// on the same tween (messageSwap_), ~100 ms.
void StatusBarComponent::fadeMessageTo(bool shown, const juce::String& replaced) {
    const float to = shown ? 1.0f : 0.0f;
    const float from = messageAlpha_;
    messageFade_.stop(vblankUpdater_);
    prevMessage_ = {};
    messageSwap_ = 1.0f;
    swapping_ = false;
    if (shown && from == 1.0f && replaced.isNotEmpty() && replaced != displayedMessage_ &&
        synth::ui::FadeVisibility::canAnimateIn(this)) {
        prevMessage_ = replaced;
        swapping_ = true;
        messageSwap_ = 0.0f;
        fadeFrom_ = 0.0f;
        fadeTo_ = 1.0f;
        messageFade_.start(
            vblankUpdater_, synth::ui::motionMs(100.0, 80.0), [](float t) { return t; },
            [this](float t) {
                messageSwap_ = t;
                repaint();
            },
            [this] { landMessageAt(1.0f); });
        repaint();
        return;
    }
    if (!synth::ui::FadeVisibility::canAnimateIn(this) || from == to) {
        landMessageAt(to);
        return;
    }
    fadeFrom_ = from;
    fadeTo_ = to;
    const double ms = shown ? synth::ui::motionMs(160.0, 80.0) : synth::ui::motionMs(110.0, 80.0);
    messageFade_.start(
        vblankUpdater_, ms, [](float t) { return t; },
        [this](float t) {
            messageAlpha_ = fadeFrom_ + (fadeTo_ - fadeFrom_) * t;
            repaint();
        },
        [this] { landMessageAt(fadeTo_); });
}

void StatusBarComponent::stepMessageFadeForTest(float t) {
    if (!messageFade_.isRunning())
        return;
    if (t >= 1.0f)
        landMessageAt(fadeTo_);
    else if (swapping_)
        messageSwap_ = t;
    else
        messageAlpha_ = fadeFrom_ + (fadeTo_ - fadeFrom_) * t;
}

// The final state of a fade. Stopping the driver destroys the callback that called this, so `to` is a
// parameter, not a capture.
void StatusBarComponent::landMessageAt(float to) {
    messageFade_.stop(vblankUpdater_);
    messageAlpha_ = to;
    swapping_ = false;
    messageSwap_ = 1.0f;
    prevMessage_ = {};
    if (to == 0.0f)
        displayedMessage_ = {};
    repaint();
}

// ---------------------------------------------------------------------------
void StatusBarComponent::paint(juce::Graphics& g) {
    using namespace synth::theme;

    const auto& c = themeOf(*this).colors;
    const auto bg0 = c.bg0;
    const auto border = c.border;
    const auto textPrimary = c.textPrimary;

    const auto bounds = getLocalBounds().toFloat();

    // Background
    g.fillAll(bg0);

    // 1 px top separator
    g.setColour(border);
    g.drawHorizontalLine(0, bounds.getX(), bounds.getRight());

    const int padH = kPadH;
    const int textY = 1;
    const int textH = getHeight() - 2;

    // Reserve space for mute button on the right (28 px wide slot)
    const int muteSlotWidth = kMuteSlotWidth;
    const int rightEdge = getWidth() - muteSlotWidth - padH;

    g.setFont(juce::Font(11.0f));

    // The message and the normal text cross-fade: each is drawn in its own transparency layer.
    const float msgA = messageAlpha_;
    if (msgA < 1.0f) {
        if (msgA > 0.0f)
            g.beginTransparencyLayer(1.0f - msgA);
        paintStatusText(g, rightEdge, textY, textH);
        if (msgA > 0.0f)
            g.endTransparencyLayer();
    }
    if (msgA > 0.0f) {
        // Transient message overrides the normal status text — draw it centred across the
        // full available width (left pad to right edge before the mute button slot).
        if (swapping_) {
            g.setColour(textPrimary.withMultipliedAlpha(msgA * (1.0f - messageSwap_)));
            g.drawText(prevMessage_, padH, textY, rightEdge - padH, textH, juce::Justification::centredLeft, true);
        }
        g.setColour(textPrimary.withMultipliedAlpha(msgA * (swapping_ ? messageSwap_ : 1.0f)));
        g.drawText(displayedMessage_, padH, textY, rightEdge - padH, textH, juce::Justification::centredLeft, true);
    }
}

// ---------------------------------------------------------------------------
void StatusBarComponent::paintStatusText(juce::Graphics& g, int rightEdge, int textY, int textH) const {
    using namespace synth::theme;

    const auto& c = themeOf(*this).colors;
    const auto textPrimary = c.textPrimary;
    const auto textMuted = c.textMuted;
    const auto warningColour = c.warning;
    const auto accentColour = c.accent;
    const int padH = kPadH;
    g.setFont(juce::Font(11.0f));

    // Normal status: patch name, CPU, voice count.

    // Patch name — left-aligned
    const juce::String patchStr = formatPatch(patchName_);
    g.setColour(textPrimary);
    g.drawText(patchStr, padH, textY, 160, textH, juce::Justification::centredLeft, true);

    // CPU — after patch name, warning colour if > 80 %
    const juce::String cpuStr = formatCpu(cpuPct_ / 100.0f);
    g.setColour(cpuPct_ > 80.0f ? warningColour : textMuted);
    g.drawText(cpuStr, kCpuX, textY, kCpuWidth, textH, juce::Justification::centredLeft, true);

    // Round trip — after CPU, and only while it actually fits before the voice count's own
    // slot (isRoundTripSegmentVisible() — shared with getTooltipForPosition() so the two can
    // never disagree about whether this segment is on screen).
    if (isRoundTripSegmentVisible()) {
        g.setColour(textMuted);
        g.drawText(roundTripText_, kRoundTripX, textY, kRoundTripWidth, textH, juce::Justification::centredLeft, true);
    }

    // Transport cluster readout ("001.1.000   120.0 BPM") — after the play/stop glyph button
    // (see resized() for its bounds), and only while the whole cluster fits before the
    // voice-count slot; transportClusterFits_ is computed once in resized() rather than here
    // because the button is a live child component that resized() must actually hide, not just
    // skip drawing over — see the header comment. Accent while playing, same "obviously
    // running" cue as the button's own glyph colour.
    if (transportClusterFits_ && transportDisplayText_.isNotEmpty()) {
        g.setColour(transportPlaying_ ? accentColour : textMuted);
        const int transportTextX = kTransportX + kTransportButtonSize + kTransportTextGap;
        g.drawText(transportDisplayText_, transportTextX, textY, kTransportTextWidth, textH,
                   juce::Justification::centredLeft, true);
    }

    // Voice count — right-aligned before mute button
    const juce::String voiceStr = formatVoices(voices_);
    g.setColour(textMuted);
    g.drawText(voiceStr, rightEdge - kVoiceSlotWidth, textY, kVoiceSlotWidth, textH, juce::Justification::centredRight,
               true);
}

// ---------------------------------------------------------------------------
void StatusBarComponent::resized() {
    masterMuteButton_.setBounds(getWidth() - kMuteSlotWidth, 2, 20, getHeight() - 4);

    // Transport cluster fit check — the SAME "does it fit before the voice-count slot" gate the
    // round-trip segment uses in paint(), evaluated here too because the play/stop button is a live
    // child component and paint() alone cannot hide it (see the header's class comment).
    const int rightEdge = getWidth() - kMuteSlotWidth - kPadH;
    transportClusterFits_ = kTransportX + kTransportClusterWidth <= rightEdge - kVoiceSlotWidth - kPadH;
    transportButton_.setVisible(transportClusterFits_);
    if (transportClusterFits_) {
        const int buttonY = (getHeight() - kTransportButtonSize) / 2;
        transportButton_.setBounds(kTransportX, buttonY, kTransportButtonSize, kTransportButtonSize);
    }
}

// ---------------------------------------------------------------------------
juce::String StatusBarComponent::formatCpu(float fraction) {
    // fraction is 0.0 – 1.0 (or 0.0 – 100.0 normalised externally); the spec says
    // "0.756f -> 75.6%", meaning this receives a 0..1 value.
    const float pct = fraction * 100.0f;
    // One decimal place; avoid printing "-0.0%"
    const float clamped = std::max(0.0f, pct);
    return juce::String(clamped, 1) + "%";
}

// ---------------------------------------------------------------------------
juce::String StatusBarComponent::formatVoices(int n) {
    if (n == 1)
        return "1 voice";
    return juce::String(n) + " voices";
}

// ---------------------------------------------------------------------------
juce::String StatusBarComponent::formatPatch(const juce::String& s) {
    if (s.trim().isEmpty())
        return "Untitled";
    return s;
}

// ---------------------------------------------------------------------------
juce::String StatusBarComponent::formatRoundTrip(double milliseconds, bool available) {
    if (!available)
        return "RT --"; // there is no round trip of ours
    return "RT " + juce::String(std::max(0.0, milliseconds), 1) + " ms";
}
