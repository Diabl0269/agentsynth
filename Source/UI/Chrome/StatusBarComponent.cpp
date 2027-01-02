#include "StatusBarComponent.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReadOnlyTextValue.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"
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

// Transport cluster geometry: the four buttons at a fixed pitch, then the "bar.beat.ticks   BPM" readout. It rests
// after the round-trip segment, or in that segment's place when the window is too narrow for both.
constexpr int kRoundTripX = 236;
constexpr int kRoundTripWidth = 90;
constexpr int kTransportGap = 6;
constexpr int kTransportX = kRoundTripX + kRoundTripWidth + kTransportGap;
constexpr int kTransportTextGap = 4; // past the last button's pitch, ahead of the readout
constexpr int kTransportButtonsWidth =
    StatusBarComponent::kTransportButtonCount * StatusBarComponent::kTransportButtonPitch + kTransportTextGap;
// From the first button's left edge to the last one's right edge: the trailing gap is not painted.
constexpr int kTransportButtonsExtent =
    (StatusBarComponent::kTransportButtonCount - 1) * StatusBarComponent::kTransportButtonPitch +
    StatusBarComponent::kTransportButtonSize;
constexpr int kTransportTextWidth = 118;
constexpr double kFoldMs = 160.0;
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
        into.setProperty("record", !bar_.recordButton_.getToggleState() ? "off"
                                   : bar_.recordButton_.isWaiting()     ? "waiting"
                                                                        : "recording");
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

    masterMuteButton_.setTooltip("Mute master");
    masterMuteButton_.setMouseClickGrabsKeyboardFocus(false);
    setWantsKeyboardFocus(true); // a focus region: taking it hands the keys to Play (focusGained)
    setMouseClickGrabsKeyboardFocus(false);

    transportButton_.setGlyphWhenOn(synth::theme::Glyph::Stop); // playing: accent, shows the stop square
    recordButton_.setGlyphWhenOn(synth::theme::Glyph::RecordOn);
    recordButton_.setOnColour(juce::Colour(synth::theme::kRecordRedArgb));
    setUpTransportButton(transportButton_, 0, "Play / Stop");
    setUpTransportButton(recordButton_, 1, "Record");
    setUpTransportButton(loopButton_, 2, "Loop");
    setUpTransportButton(metronomeButton_, 3, "Metronome");
    transportButton_.setComponentID("statusBarTransportPlayStop"); // play also keeps its long-standing id
}

// Without setTitle, Button::getButtonText() (the ctor's internal name) leaks as the screen-reader title.
void StatusBarComponent::setUpTransportButton(TransportButton& button, int index, const juce::String& title) {
    addAndMakeVisible(button);
    button.setComponentID(button.getName());
    button.setClickingTogglesState(false); // the transport is the truth
    // A click leaves the keys where they were, so Space after it still runs the transport; a Tab stop presses it.
    button.setMouseClickGrabsKeyboardFocus(false);
    button.setTitle(title);
    button.setTooltip(title);
    button.setExplicitFocusOrder(index + 1); // left to right, ahead of master mute
    button.onPress = [this] {
        if (onTransportPressed)
            onTransportPressed();
    };
    button.onPopupClick = [this, &button, index] {
        if (onTransportContextMenu)
            onTransportContextMenu(transportActionIds()[(size_t)index], button);
    };
}

void StatusBarComponent::TransportButton::mouseDown(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu()) {
        synth::ui::IconButton::mouseDown(e);
        if (onPress)
            onPress();
    } else if (onPopupClick) {
        onPopupClick();
    }
}

void StatusBarComponent::TransportButton::mouseUp(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu())
        synth::ui::IconButton::mouseUp(e);
}

const std::array<const char*, StatusBarComponent::kTransportButtonCount>& StatusBarComponent::transportActionIds() {
    static const std::array<const char*, kTransportButtonCount> ids{"transportTogglePlayStop", "transportRecord",
                                                                    "transportToggleLoop", "transportToggleMetronome"};
    return ids;
}

juce::Button* StatusBarComponent::getTransportButtonFor(const juce::String& actionId) {
    const auto stops = getKeyboardStops();
    for (int i = 0; i < kTransportButtonCount; ++i)
        if (actionId == transportActionIds()[(size_t)i])
            return stops[(size_t)i];
    return nullptr;
}

bool StatusBarComponent::updateTransportMark(const juce::String& actionId, const juce::String& midiLabel, bool armed) {
    for (int i = 0; i < kTransportButtonCount; ++i) {
        if (actionId != transportActionIds()[(size_t)i])
            continue;
        auto& mark = marks_[(size_t)i];
        const bool changed = mark.label != midiLabel;
        if (changed || armed || mark.armed)
            repaint(getKeyboardStops()[(size_t)i]->getBounds().expanded(2));
        mark = {midiLabel, armed};
        return changed;
    }
    return false;
}

void StatusBarComponent::setRecordWaiting(bool waiting) {
    recordButton_.setWaiting(waiting);
    recordButton_.setDescription(waiting ? synth::theme::kRecordWaitingDescription : "");
}

void StatusBarComponent::updateTransportSwitches(bool recording, bool looping, bool metronomeOn) {
    // setToggleState is already a no-op, repaint included, when nothing changes.
    recordButton_.setToggleState(recording, juce::dontSendNotification);
    loopButton_.setToggleState(looping, juce::dontSendNotification);
    metronomeButton_.setToggleState(metronomeOn, juce::dontSendNotification);
}

// ---------------------------------------------------------------------------
std::array<juce::Button*, StatusBarComponent::kTransportButtonCount + 1> StatusBarComponent::getKeyboardStops() {
    return {&transportButton_, &recordButton_, &loopButton_, &metronomeButton_, &masterMuteButton_};
}

juce::Button* StatusBarComponent::stepTarget(const juce::Component* current, bool forward) {
    const auto stops = getKeyboardStops();
    for (int i = 0; i < (int)stops.size(); ++i) {
        if (stops[(size_t)i] != current)
            continue;
        const int next = i + (forward ? 1 : -1);
        return next >= 0 && next < (int)stops.size() ? stops[(size_t)next] : nullptr;
    }
    return nullptr;
}

// Tab is the app's step to its next area, so the bar claims it between its own stops and lets it go past either end;
// Left and Right walk the same stops, as in any bar of controls.
bool StatusBarComponent::keyPressed(const juce::KeyPress& key) {
    std::optional<bool> forward = readTabKey ? readTabKey(key) : std::nullopt;
    if (!forward && !key.getModifiers().isAnyModifierKeyDown()) {
        if (key.isKeyCode(juce::KeyPress::leftKey))
            forward = false;
        else if (key.isKeyCode(juce::KeyPress::rightKey))
            forward = true;
    }
    if (!forward)
        return false;
    auto* target = stepTarget(juce::Component::getCurrentlyFocusedComponent(), *forward);
    if (target == nullptr)
        return false;
    target->grabKeyboardFocus();
    return true;
}

void StatusBarComponent::focusGained(juce::Component::FocusChangeType) { transportButton_.grabKeyboardFocus(); }

void StatusBarComponent::paintOverChildren(juce::Graphics& g) {
    if (!paintTransportOverlay)
        return;
    const auto stops = getKeyboardStops();
    for (int i = 0; i < kTransportButtonCount; ++i)
        paintTransportOverlay(g, transportActionIds()[(size_t)i], stops[(size_t)i]->getBounds());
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
    if (geometry_.readout && transportDisplayText_.isNotEmpty()) {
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
    return roundTripText_.isNotEmpty() && geometry_.roundTrip;
}

// One function for every reader of the layout: what rests where at this width. The round-trip reading leaves first
// (the cluster takes its place), then the position readout; the four buttons always stay.
StatusBarComponent::Geometry StatusBarComponent::geometryFor(int width, int height) {
    const int limit = width - kMuteSlotWidth - kPadH - kVoiceSlotWidth - kPadH;
    Geometry g;
    g.roundTrip = kTransportX + kTransportButtonsWidth + kTransportTextWidth <= limit;
    g.readout = g.roundTrip || kRoundTripX + kTransportButtonsWidth + kTransportTextWidth <= limit;
    g.buttonsX = g.roundTrip ? kTransportX : kRoundTripX;
    g.roundTripBounds = {kRoundTripX, 1, kRoundTripWidth, height - 2};
    g.readoutBounds = {g.buttonsX + kTransportButtonsWidth, 1, kTransportTextWidth, height - 2};
    const int y = (height - kTransportButtonSize) / 2;
    for (int i = 0; i < kTransportButtonCount; ++i)
        g.buttons[(size_t)i] = {g.buttonsX + i * kTransportButtonPitch, y, kTransportButtonSize, kTransportButtonSize};
    return g;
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
    if (geometry_.readout && transportDisplayText_.isNotEmpty()) {
        if (x >= geometry_.readoutBounds.getX() && x < geometry_.readoutBounds.getRight())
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
        // Transient message overrides the normal status text, on whichever side of the buttons holds it.
        if (swapping_) {
            g.setColour(textPrimary.withMultipliedAlpha(msgA * (1.0f - messageSwap_)));
            g.drawText(prevMessage_, messageBounds(prevMessage_), juce::Justification::centredLeft, true);
        }
        g.setColour(textPrimary.withMultipliedAlpha(msgA * (swapping_ ? messageSwap_ : 1.0f)));
        g.drawText(displayedMessage_, messageBounds(displayedMessage_), juce::Justification::centredLeft, true);
    }
}

// The transport buttons stay up and clickable under a message, so it never runs under them: one that fits left of
// them starts at the left edge, a longer one after them.
juce::Rectangle<int> StatusBarComponent::messageBounds(const juce::String& message) const {
    const int rightEdge = getWidth() - kMuteSlotWidth - kPadH;
    const int buttonsLeft = transportButton_.getX();
    const int roomLeft = buttonsLeft - kTransportGap - kPadH;
    const int rightX = buttonsLeft + kTransportButtonsExtent + kTransportGap;
    const int roomRight = juce::jmax(0, rightEdge - rightX);
    // Too long for either side (a narrow window): the wider one, ellipsised.
    const float textWidth = juce::GlyphArrangement::getStringWidth(juce::Font(11.0f), message);
    const bool onLeft = textWidth <= (float)roomLeft || (textWidth > (float)roomRight && roomLeft >= roomRight);
    const int x = onLeft ? kPadH : rightX;
    const int width = onLeft ? roomLeft : roomRight;
    return {x, 1, width, getHeight() - 2};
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

    // Round trip — after CPU, and only while the window has room for it beside the transport cluster
    // (geometry_); it fades as the cluster slides into or out of its place.
    if (roundTripText_.isNotEmpty() && roundTripAlpha_ > 0.0f) {
        g.setColour(textMuted.withMultipliedAlpha(roundTripAlpha_));
        g.drawText(roundTripText_, geometry_.roundTripBounds, juce::Justification::centredLeft, true);
    }

    // Transport cluster readout ("001.1.000   120.0 BPM") — after the four buttons, wherever they are drawn now.
    // Accent while playing, the same "obviously running" cue as the play glyph.
    if (readoutAlpha_ > 0.0f && transportDisplayText_.isNotEmpty()) {
        g.setColour((transportPlaying_ ? accentColour : textMuted).withMultipliedAlpha(readoutAlpha_));
        g.drawText(transportDisplayText_,
                   geometry_.readoutBounds.withX(transportButton_.getX() + kTransportButtonsWidth),
                   juce::Justification::centredLeft, true);
    }

    // Voice count — right-aligned before mute button
    const juce::String voiceStr = formatVoices(voices_);
    g.setColour(textMuted);
    g.drawText(voiceStr, rightEdge - kVoiceSlotWidth, textY, kVoiceSlotWidth, textH, juce::Justification::centredRight,
               true);
}

// ---------------------------------------------------------------------------
// Only crossing a threshold starts a fold; a resize that stays on one side places things at once, so dragging the
// window never lags.
void StatusBarComponent::resized() {
    masterMuteButton_.setBounds(getWidth() - kMuteSlotWidth, 2, 20, getHeight() - 4);

    const auto next = geometryFor(getWidth(), getHeight());
    const bool folded = next.roundTrip != geometry_.roundTrip || next.readout != geometry_.readout;
    geometry_ = next;
    if (!laidOut_) {
        laidOut_ = getWidth() > 0;
        landFold();
    } else if (folded) {
        startFold();
    } else if (!foldMotion_.isRunning()) {
        landFold();
    } else {
        placeTransportButtons();
    }
}

void StatusBarComponent::startFold() {
    foldMotion_.stop(vblankUpdater_);
    if (!synth::ui::FadeVisibility::canAnimateIn(this)) {
        landFold();
        return;
    }
    // From wherever things are now, so a threshold crossed back mid-way turns round without a jump.
    foldFromX_ = clusterX_;
    foldFromRoundTrip_ = roundTripAlpha_;
    foldFromReadout_ = readoutAlpha_;
    slides_ = !synth::ui::prefersReducedMotion(); // Reduce Motion: the buttons jump, the readings only fade
    foldMotion_.start(
        vblankUpdater_, synth::ui::motionMs(kFoldMs, synth::ui::FadeVisibility::kReducedMs), [](float t) { return t; },
        [this](float t) { applyFold(t); }, [this] { landFold(); });
    applyFold(0.0f);
}

// A leaving reading is gone by half way and an arriving one starts there, so neither sits under the sliding buttons.
void StatusBarComponent::applyFold(float t) {
    const auto fade = [t](float from, bool shown) {
        return shown ? from + (1.0f - from) * juce::jlimit(0.0f, 1.0f, 2.0f * t - 1.0f)
                     : from * juce::jlimit(0.0f, 1.0f, 1.0f - 2.0f * t);
    };
    const float eased = slides_ ? synth::ui::easeOutCubic(t) : 1.0f;
    clusterX_ = foldFromX_ + ((float)geometry_.buttonsX - foldFromX_) * eased;
    roundTripAlpha_ = fade(foldFromRoundTrip_, geometry_.roundTrip);
    readoutAlpha_ = fade(foldFromReadout_, geometry_.readout);
    placeTransportButtons();
    repaint();
}

void StatusBarComponent::landFold() {
    foldMotion_.stop(vblankUpdater_);
    clusterX_ = (float)geometry_.buttonsX;
    roundTripAlpha_ = geometry_.roundTrip ? 1.0f : 0.0f;
    readoutAlpha_ = geometry_.readout ? 1.0f : 0.0f;
    placeTransportButtons();
    repaint();
}

void StatusBarComponent::stepFoldForTest(float t) {
    if (!foldMotion_.isRunning())
        return;
    if (t >= 1.0f)
        landFold();
    else
        applyFold(t);
}

// Held short of the voice count, so a window snapped narrow mid-slide never overlaps it.
void StatusBarComponent::placeTransportButtons() {
    const int limit = getWidth() - kMuteSlotWidth - kPadH - kVoiceSlotWidth - kPadH;
    const int x = juce::jmin(juce::roundToInt(clusterX_), juce::jmax(kRoundTripX, limit - kTransportButtonsExtent));
    const auto stops = getKeyboardStops();
    for (int i = 0; i < kTransportButtonCount; ++i)
        stops[(size_t)i]->setBounds(geometry_.buttons[(size_t)i].withX(x + i * kTransportButtonPitch));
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
