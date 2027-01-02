#include "TimelineTransportBar.h"
#include "Transport/Metronome.h"
#include "Transport/MetronomeOptions.h"
#include "Transport/TapTempo.h"
#include "UI/Controls/FineDrag/FineDrag.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/LaneStateProbe.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReadingFocusOrder.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Timeline/MetronomeOptionsPanel.h"
#include "UI/Timeline/TransportReadout.h"
#include "UI/Timeline/TransportRowFold.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Every button is a neutral chip (neutralChipSpec) with this much between two of a group; groups stand kGroupGap apart.
constexpr int kButtonGap = 4;
constexpr int kGroupGap = 12;
constexpr int kGap = 8; // between the readouts
// The bar's own padding inside its strip.
constexpr int kEdgePaddingX = 4;
constexpr int kEdgePaddingY = 2;
constexpr int kBpmLabelWidth = 52;
constexpr int kTimeSigLabelWidth = 40;
constexpr int kSongKeyFieldWidth = 132;
// Wide enough for the clock line ("00:10.3 / 03:25") in every mode, so switching the display moves nothing beside it.
constexpr int kReadoutWidth = 124;
// How long the Tap button stays lit after a tap: one short flash, however fast the taps come.
constexpr int kTapFlashMs = 160;
// How often a tap key that is still down is checked for its release.
constexpr int kTapKeyPollMs = 15;
// The tempo digits ease to a tapped value over this long.
constexpr double kBpmEaseMs = 160.0;
// The design system's space unit: the gap a label keeps to the control it names.
constexpr int kCaptionGap = 6;
// The tempo and time signature labels stop this far above the bar's bottom edge, which with the 2 px inset of the
// Add Track button under the bar leaves a caption gap between the two.
constexpr int kLabelHeightInset = 4;

// Persistence keys — restored/persisted in setApplicationProperties(), the same idiom
// TimelinePanelComponent uses for its own "timelineSnap" key.
constexpr const char* kMetronomeEnabledKey = "timelineMetronomeEnabled";
constexpr const char* kCountInBarsKey = "timelineCountInBars";

// BPM drag tuning: this many pixels of vertical drag per 1.0 BPM (Shift slows the travel to a tenth through FineDrag).
constexpr float kBpmDragPixelsPerStep = 4.0f;

// A beat is always a quarter note regardless of the file's notated denominator — same formula
// TransportService::getPosition() and TimelineRulerComponent::beatsPerBarFrom use, kept in sync
// there rather than shared (message-thread-only UI vs. the audio-thread-facing service).
double beatsPerBarFrom(int numerator, int denominator) noexcept {
    const double v = (double)numerator * 4.0 / (double)std::max(1, denominator);
    return v > 0.0 ? v : 4.0;
}
} // namespace

//==============================================================================
TimelineTransportBar::GlyphButton::GlyphButton(const juce::String& name, Glyph glyph)
    : SpaceClaimingButton<ToolbarButton>(name)
    , glyph_(glyph) {
    // A press leaves the keys where they were, so Space after it runs the song; a Tab stop still presses it.
    setMouseClickGrabsKeyboardFocus(false);
    setCaption({});
    setLook(ToolbarButtonLook::Neutral);
    setLayout(ToolbarButtonLayout::Inline);
    // Record is the exception to "lit == accent": engaged is always kRecordRedArgb, whatever the theme says.
    if (glyph == Glyph::Record)
        setLitColour(juce::Colour(kRecordRedArgb));
}

void TimelineTransportBar::GlyphButton::paintOwnGlyph(juce::Graphics& g, juce::Rectangle<float> cell, juce::Colour ink,
                                                      bool lit) const {
    using Shape = synth::theme::Glyph;
    if (glyph_ == Glyph::Tap) {
        g.setColour(ink);
        g.setFont(theme::AppLookAndFeel::uiSemiBoldFont(neutralChipSpec(ToolbarButtonLayout::Inline).captionSize));
        g.drawText("Tap", cell, juce::Justification::centred, false);
        return;
    }
    const auto shape = [this, lit] {
        switch (glyph_) {
        case Glyph::PlayStop:
            return lit ? Shape::Stop : Shape::Play;
        case Glyph::Record:
            return lit ? Shape::RecordOn : Shape::RecordIdle;
        case Glyph::Loop:
            return Shape::Loop;
        case Glyph::Punch:
            return Shape::Punch;
        case Glyph::Metronome:
            return Shape::Metronome;
        case Glyph::ReturnToStart:
        case Glyph::Tap:
            break;
        }
        return Shape::ReturnToStart;
    }();
    synth::theme::paintGlyph(g, shape, cell, ink);
}

//==============================================================================
TimelineTransportBar::BpmDragLabel::BpmDragLabel(TimelineTransportBar& owner)
    : owner_(owner)
    , fine_(std::make_unique<FineDrag>()) {}

TimelineTransportBar::BpmDragLabel::~BpmDragLabel() = default;

void TimelineTransportBar::BpmDragLabel::mouseDown(const juce::MouseEvent& e) {
    juce::Label::mouseDown(e);
    dragAnchorY_ = e.position.y;
    fine_->begin(e.position);
    dragAnchorBpm_ = owner_.currentBpmForDrag();
}

void TimelineTransportBar::BpmDragLabel::mouseDrag(const juce::MouseEvent& e) {
    if (isBeingEdited())
        return; // the text editor owns the mouse now — never fight it
    owner_.applyDraggedBpm(dragAnchorBpm_, dragAnchorY_ - fine_->advance(e).y);
}

//==============================================================================
TimelineTransportBar::~TimelineTransportBar() = default;

TimelineTransportBar::TimelineTransportBar()
    : readout_(std::make_unique<TransportReadout>())
    , tapEstimator_(std::make_unique<synth::TapTempo>())
    , metronomeOptions_(std::make_unique<MetronomeOptions>()) {
    addAndMakeVisible(returnToStartButton_);
    returnToStartButton_.setComponentID("timelineTransportReturnToStart");
    returnToStartButton_.setTitle("Return to Start");
    returnToStartButton_.setDescription("Move the playhead to the start of the timeline");
    returnToStartButton_.setTooltip("Return to Start");
    returnToStartButton_.onClick = [this] {
        if (transport_ != nullptr && transport_->refusesUser())
            return;
        if (onReturnToStart)
            onReturnToStart();
        else if (transport_ != nullptr)
            transport_->locateBeat(0.0);
    };

    addAndMakeVisible(playStopButton_);
    playStopButton_.setTitle("Play / Stop");
    playStopButton_.setComponentID("timelineTransportPlayStop");
    playStopButton_.setClickingTogglesState(false); // the transport is the truth
    playStopButton_.setTooltip("Play / Stop");
    playStopButton_.onClick = [this] {
        if (transport_ == nullptr || transport_->refusesUser())
            return;
        if (transport_->getDisplaySnapshot().playing) {
            transport_->stop();
        } else {
            transport_->play();
            if (onPlayStarted)
                onPlayStarted();
        }
    };

    addAndMakeVisible(recordButton_);
    recordButton_.setTitle("Record");
    recordButton_.setComponentID("timelineTransportRecord");
    recordButton_.setClickingTogglesState(false); // the owner is authoritative — see setRecordingState
    recordButton_.setTooltip("Record (records onto the armed tracks; implies Play)");
    recordButton_.onClick = [this] {
        if (onRecordToggled)
            onRecordToggled(!recordButton_.getToggleState());
    };

    addAndMakeVisible(loopButton_);
    loopButton_.setTitle("Loop");
    loopButton_.setComponentID("timelineTransportLoop");
    loopButton_.setClickingTogglesState(false); // the transport is the truth
    loopButton_.setTooltip("Loop");
    loopButton_.onClick = [this] {
        if (transport_ == nullptr || transport_->refusesUser())
            return;
        const auto snap = transport_->getDisplaySnapshot();
        transport_->setLoop(snap.loopStartPpq, snap.loopEndPpq, !snap.looping);
    };

    addAndMakeVisible(punchButton_);
    punchButton_.setTitle("Punch In/Out");
    punchButton_.setDescription("While on, recording happens only inside the punch range, and playing through it "
                                "records the armed tracks");
    punchButton_.setComponentID("timelineTransportPunch");
    punchButton_.setClickingTogglesState(false); // the transport is the truth
    punchButton_.setTooltip("Punch In/Out");
    punchButton_.onClick = [this] {
        if (transport_ != nullptr && !transport_->refusesUser() && onPunchToggled)
            onPunchToggled();
    };

    // The bar's own mouseDown() is the right-click MIDI Learn menu (TimelineTransportBarMidiLearn.cpp): it only hears
    // a glyph button's click when it is registered on the button, or no menu opens.
    for (GlyphButton* button :
         std::initializer_list<GlyphButton*>{&returnToStartButton_, &playStopButton_, &recordButton_, &loopButton_,
                                             &punchButton_, &metronomeButton_, &tapButton_})
        button->addMouseListener(this, false);

    addAndMakeVisible(metronomeButton_);
    metronomeButton_.setTitle("Metronome");
    metronomeButton_.setComponentID("timelineTransportMetronome");
    metronomeButton_.setClickingTogglesState(false); // this bar owns the visual explicitly below
    metronomeButton_.onOpenOptions = [this] { openMetronomeOptions(); };
    metronomeButton_.onClick = [this] {
        const bool newState = !metronomeButton_.getToggleState();
        metronomeButton_.setToggleState(newState, juce::dontSendNotification);
        pendingMetronomeEnabled_ = newState;
        if (metronome_ != nullptr)
            metronome_->setEnabled(newState);
        if (appProperties_ != nullptr && appProperties_->getUserSettings() != nullptr) {
            appProperties_->getUserSettings()->setValue(kMetronomeEnabledKey, newState);
            appProperties_->saveIfNeeded();
        }
    };

    addAndMakeVisible(bpmLabel_);
    bpmLabel_.setComponentID("timelineTransportBpmLabel");
    bpmLabel_.setJustificationType(juce::Justification::centred);
    bpmLabel_.setTitle("Tempo");
    bpmLabel_.setTooltip("Tempo at the playhead (double-click or Space to type, Return to tap, drag to scrub - hold "
                         "Shift for fine)");
    bpmLabel_.setEditable(false, true, false); // double-click to edit, same idiom as the track-name label
    bpmLabel_.setText(formatBpm(120.0), juce::dontSendNotification);
    bpmLabel_.onTextChange = [this] {
        if (transport_ != nullptr)
            transport_->setBpmAt(transport_->getDisplaySnapshot().ppq, bpmLabel_.getText().getDoubleValue());
    };

    addAndMakeVisible(timeSigLabel_);
    timeSigLabel_.setComponentID("timelineTransportTimeSigLabel");
    timeSigLabel_.setTitle("Time signature");
    timeSigLabel_.setJustificationType(juce::Justification::centred);
    timeSigLabel_.setTooltip("Time signature at the playhead (double-click to type as N/D)");
    timeSigLabel_.setEditable(false, true, false);
    timeSigLabel_.setText(formatTimeSig(4, 4), juce::dontSendNotification);
    timeSigLabel_.onTextChange = [this] {
        const juce::String text = timeSigLabel_.getText();
        const int slashPos = text.indexOfChar('/');
        bool applied = false;
        if (slashPos > 0 && transport_ != nullptr) {
            const int numerator = text.substring(0, slashPos).trim().getIntValue();
            const int denominator = text.substring(slashPos + 1).trim().getIntValue();
            applied = transport_->setTimeSignatureAt(transport_->getDisplaySnapshot().ppq, numerator, denominator);
        }
        if (!applied) {
            // Revert to whatever the transport is CURRENTLY reporting (not a remembered value —
            // a rejected edit never posted anything, so the transport's own snapshot is still the
            // last known-good time signature).
            int numerator = 4, denominator = 4;
            if (transport_ != nullptr) {
                const auto snap = transport_->getDisplaySnapshot();
                numerator = snap.timeSigNumerator;
                denominator = snap.timeSigDenominator;
            }
            timeSigLabel_.setText(formatTimeSig(numerator, denominator), juce::dontSendNotification);
        }
    };

    addAndMakeVisible(tapButton_);
    tapButton_.setComponentID("timelineTransportTap");
    tapButton_.setTitle("Tap tempo");
    tapButton_.setDescription("Tap in time with the song to set the tempo");
    tapButton_.setClickingTogglesState(false); // the toggle state is the one-shot flash after a tap
    tapButton_.setTriggeredOnMouseDown(true);  // a tap is timed from the press, not from how long it was held
    tapButton_.onClick = [this] { tapTempo(); };
    refreshTapTooltip();

    addAndMakeVisible(songKeyField_);
    songKeyField_.popupAnchor = [this] { return foldedAnchor ? foldedAnchor() : nullptr; };

    addAndMakeVisible(*readout_);
    readout_->onClick = [this] { cycleTimeDisplayMode(); };
    readout_->setDescription("Shows the playhead position. Press to switch between bars, clock time and both");
    refreshReadoutTooltip();

    // An editor opened mid-ease starts from the tempo itself, and the ease must not write under it.
    bpmLabel_.onEditorShow = [this] {
        if (!bpmAnim_.isRunning())
            return;
        bpmAnim_.stop();
        if (auto* editor = bpmLabel_.getCurrentTextEditor())
            editor->setText(formatBpm(currentBpmForDrag()), false);
    };

    applyReadingOrder();
    refreshMetronomeTooltip();

    stateProbe_ = makeLaneStateProbe("timelineTransportState", [this](juce::DynamicObject& into) {
        into.setProperty("record", !recordButton_.getToggleState() ? "off"
                                   : isRecordingWaiting()          ? "waiting"
                                                                   : "recording");
        into.setProperty("punch", punchButton_.getToggleState());
        into.setProperty("playing", playStopButton_.getToggleState());
    });
    addChildComponent(*stateProbe_);
}

void TimelineTransportBar::setFollowButton(juce::Component& button) {
    followButton_ = &button;
    addAndMakeVisible(button);
    applyReadingOrder();
    resized();
}

// The labels and buttons are centred in the strip at different heights, which would sort them by top edge.
void TimelineTransportBar::applyReadingOrder() {
    if (auto* follow = followButton_.getComponent())
        synth::ui::setReadingFocusOrder({&returnToStartButton_, &playStopButton_, &recordButton_, &loopButton_,
                                         &punchButton_, &metronomeButton_, follow, &bpmLabel_, &tapButton_,
                                         &timeSigLabel_, &songKeyField_, readout_.get()});
    else
        synth::ui::setReadingFocusOrder({&returnToStartButton_, &playStopButton_, &recordButton_, &loopButton_,
                                         &punchButton_, &metronomeButton_, &bpmLabel_, &tapButton_, &timeSigLabel_,
                                         &songKeyField_, readout_.get()});
}

//==============================================================================
double TimelineTransportBar::currentBpmForDrag() const noexcept {
    return transport_ != nullptr ? transport_->getDisplaySnapshot().bpm : bpmLabel_.getText().getDoubleValue();
}

void TimelineTransportBar::applyDraggedBpm(double anchorBpm, float deltaY) {
    if (transport_ == nullptr)
        return;
    bpmAnim_.stop(); // the drag is the digits' own feedback
    const double newBpm = anchorBpm + (double)(deltaY / kBpmDragPixelsPerStep);
    transport_->setBpmAt(transport_->getDisplaySnapshot().ppq, newBpm);
    const double clamped = juce::jlimit(synth::TransportService::kMinBpm, synth::TransportService::kMaxBpm, newBpm);
    bpmLabel_.setText(formatBpm(clamped), juce::dontSendNotification);
}

//==============================================================================
void TimelineTransportBar::setRecordingState(bool recording) noexcept {
    recordButton_.setWaiting(false);
    recordButton_.setDescription({});
    recordButton_.setToggleState(recording, juce::dontSendNotification);
}

void TimelineTransportBar::setRecordingWaiting() {
    recordButton_.setWaiting(true);
    recordButton_.setDescription(synth::theme::kRecordWaitingDescription);
    recordButton_.setToggleState(true, juce::dontSendNotification);
}

//==============================================================================
void TimelineTransportBar::setMetronome(synth::Metronome* metronome) noexcept {
    metronome_ = metronome;
    if (metronome_ != nullptr) {
        metronome_->setEnabled(pendingMetronomeEnabled_);
        metronome_->setOptions(*metronomeOptions_);
    }
}

void TimelineTransportBar::setApplicationProperties(juce::ApplicationProperties* props) {
    appProperties_ = props;
    songKeyField_.setApplicationProperties(props);
    if (appProperties_ == nullptr || appProperties_->getUserSettings() == nullptr)
        return;

    auto* settings = appProperties_->getUserSettings();
    pendingMetronomeEnabled_ = settings->getBoolValue(kMetronomeEnabledKey, false);
    countInBars_ = juce::jlimit(0, 2, settings->getIntValue(kCountInBarsKey, 0));
    timeDisplayMode_ = timeDisplayModeFromString(settings->getValue(kTimeDisplayModeKey, "bars"));
    refreshReadoutTooltip();
    if (onTimeDisplayModeChanged)
        onTimeDisplayModeChanged(timeDisplayMode_);

    metronomeButton_.setToggleState(pendingMetronomeEnabled_, juce::dontSendNotification);
    refreshMetronomeTooltip();

    restoreMetronomeOptions(*settings);

    if (metronome_ != nullptr) {
        metronome_->setEnabled(pendingMetronomeEnabled_);
        metronome_->setOptions(*metronomeOptions_);
    }
}

// The count-in lives in the options popover, so it is kept here and shown in the button's tooltip and the open panel.
void TimelineTransportBar::setCountInBars(int bars) {
    countInBars_ = juce::jlimit(0, 2, bars);
    if (appProperties_ != nullptr && appProperties_->getUserSettings() != nullptr) {
        appProperties_->getUserSettings()->setValue(kCountInBarsKey, countInBars_);
        appProperties_->saveIfNeeded();
    }
    if (auto* panel = dynamic_cast<MetronomeOptionsPanel*>(getOpenMetronomeOptions()))
        panel->setCountInBars(countInBars_);
    refreshMetronomeTooltip();
}

void TimelineTransportBar::setMetronomeShortcuts(const juce::String& toggleKey, const juce::String& optionsKey) {
    metronomeToggleKey_ = toggleKey;
    metronomeOptionsKey_ = optionsKey;
    refreshMetronomeTooltip();
}

// Two lines: what the button toggles (with its key), then the count-in it records with and how the options open (with
// their key). Through setGlyphTooltip, so a MIDI mapping's line stays under them.
void TimelineTransportBar::refreshMetronomeTooltip() {
    const juce::String countIn = countInBars_ == 0 ? "Off" : (countInBars_ == 1 ? "1 bar" : "2 bars");
    setGlyphTooltip(
        metronomeButton_,
        formatShortcutHint("Metronome click (summed after the graph - never recorded or bounced)",
                           metronomeToggleKey_) +
            "\n" +
            formatShortcutHint("Count-in: " + countIn + ". Options: press the corner or hold", metronomeOptionsKey_));
}

//==============================================================================
void TimelineTransportBar::updateFromTransport(const synth::TransportService::PositionSnapshot& snapshot) {
    playStopButton_.setToggleState(snapshot.playing, juce::dontSendNotification);
    loopButton_.setToggleState(snapshot.looping, juce::dontSendNotification);
    punchButton_.setToggleState(transport_ != nullptr && transport_->getDocumentState().punching(),
                                juce::dontSendNotification);

    // Never stomp on an in-progress edit: juce::Label::setText() unconditionally discards any open
    // editor's contents (see Label::hideEditor's call site), so a poll landing mid-keystroke would
    // otherwise fight the user's own typing.
    // A tempo that moved by a whole BPM or more under the label (an undo or redo, a tap series, a MIDI mapping) eases
    // there; a drag moves the label itself, and a smaller change just lands.
    if (!bpmLabel_.isBeingEdited() && !bpmAnim_.isRunning()) {
        if (!bpmLabel_.isMouseButtonDown() && std::abs(bpmLabel_.getText().getDoubleValue() - snapshot.bpm) >= 1.0)
            easeBpmTo(snapshot.bpm);
        else
            bpmLabel_.setText(formatBpm(snapshot.bpm), juce::dontSendNotification);
    }
    if (!timeSigLabel_.isBeingEdited())
        timeSigLabel_.setText(formatTimeSig(snapshot.timeSigNumerator, snapshot.timeSigDenominator),
                              juce::dontSendNotification);

    songKeyField_.refreshFromTransport();
    refreshReadout(snapshot);
    // No timer of its own -- rides the SAME 10 Hz poll as everything else this method
    // resyncs (the class comment's "never any faster" rule).
    refreshMidiLearnBadges();
    // Same poll also keeps the armed breathing outline animating -- see
    // repaintArmedMidiLearnOutline()'s own comment.
    repaintArmedMidiLearnOutline();
}

// The clock line reads the tempo map (so a tempo change or ramp keeps it true), the song length is the end of the last
// clip. A readout that shows bars alone never touches the map.
juce::StringArray TimelineTransportBar::linesFor(TimeDisplayMode mode,
                                                 const synth::TransportService::PositionSnapshot& snapshot) const {
    const auto bars = formatBarBeat(snapshot.ppq, snapshot.timeSigNumerator, snapshot.timeSigDenominator,
                                    snapshot.barStartPpq, snapshot.barIndex);
    double positionSeconds = 0.0;
    double lengthSeconds = 0.0;
    if (mode != TimeDisplayMode::Bars && transport_ != nullptr) {
        const auto& map = transport_->getTempoMap();
        positionSeconds = map.secondsFromBeat(std::max(0.0, snapshot.ppq));
        if (songEndBeat)
            lengthSeconds = map.secondsFromBeat(std::max(0.0, songEndBeat()));
    }
    return readoutLinesFor(mode, bars, positionSeconds, lengthSeconds);
}

void TimelineTransportBar::refreshReadout(const synth::TransportService::PositionSnapshot& snapshot) {
    if (readout_->setLines(linesFor(timeDisplayMode_, snapshot)))
        ++readoutRepaintCount_;
}

void TimelineTransportBar::setTimeDisplayMode(TimeDisplayMode mode) {
    if (mode == timeDisplayMode_)
        return;
    timeDisplayMode_ = mode;
    if (appProperties_ != nullptr && appProperties_->getUserSettings() != nullptr) {
        appProperties_->getUserSettings()->setValue(kTimeDisplayModeKey, timeDisplayModeToString(mode));
        appProperties_->saveIfNeeded();
    }
    readout_->switchLines(linesFor(mode, transport_ != nullptr ? transport_->getDisplaySnapshot()
                                                               : synth::TransportService::PositionSnapshot{}));
    ++readoutRepaintCount_;
    refreshReadoutTooltip();
    if (onTimeDisplayModeChanged)
        onTimeDisplayModeChanged(mode);
}

void TimelineTransportBar::setReadoutShortcut(const juce::String& key) {
    readoutKey_ = key;
    refreshReadoutTooltip();
}

void TimelineTransportBar::refreshReadoutTooltip() {
    readout_->setTitle("Position display: " + timeDisplayModeName(timeDisplayMode_));
    readout_->setTooltip(
        formatShortcutHint("Position: " + timeDisplayModeName(timeDisplayMode_).toLowerCase() + ". Click to show " +
                               timeDisplayModeName(nextTimeDisplayMode(timeDisplayMode_)).toLowerCase(),
                           readoutKey_));
}

//=======================================================================}

//==============================================================================
std::optional<double> TimelineTransportBar::tapTempo() {
    const double nowMs = tapClock_ ? tapClock_() : juce::Time::getMillisecondCounterHiRes();
    const auto estimate = tapEstimator_->tap(nowMs);
    if (tapEstimator_->tookTapAt(nowMs))
        flashTapButton(); // every tap that counts, the first of a series included
    if (!estimate.has_value() || transport_ == nullptr)
        return std::nullopt;
    const double bpm =
        std::round(juce::jlimit(synth::TransportService::kMinBpm, synth::TransportService::kMaxBpm, *estimate) * 10.0) /
        10.0;
    const auto before = transport_->getDocumentState();
    transport_->setBpmAt(transport_->getDisplaySnapshot().ppq, bpm);
    // Only a tap that changed something leaves a step to fold: an unclaimed id would catch a later edit.
    if (!(transport_->getDocumentState() == before))
        unclaimedTapSeries_ = tapEstimator_->seriesId();
    easeBpmTo(bpm);
    return bpm;
}

void TimelineTransportBar::cycleTimeDisplayMode() { setTimeDisplayMode(nextTimeDisplayMode(timeDisplayMode_)); }

juce::String TimelineTransportBar::getReadoutTextForTest() const { return readout_->getText(); }

// A held key auto-repeats, which would read as a tempo of its own: one tap per press.
std::optional<double> TimelineTransportBar::tapTempoFromKey(int keyCode) {
    const auto held = [this](int code) { return keyDownProbe_ ? keyDownProbe_(code) : synth::ui::isKeyDown(code); };
    if (keyCode != 0 && keyCode == heldTapKey_ && held(keyCode))
        return std::nullopt;
    heldTapKey_ = keyCode != 0 && held(keyCode) ? keyCode : 0;
    if (heldTapKey_ != 0)
        tapKeyRelease_.startTimer(kTapKeyPollMs);
    return tapTempo();
}

void TimelineTransportBar::pollHeldTapKey() {
    if (keyDownProbe_ ? keyDownProbe_(heldTapKey_) : synth::ui::isKeyDown(heldTapKey_))
        return;
    heldTapKey_ = 0;
    tapKeyRelease_.stopTimer();
}

bool TimelineTransportBar::isTapSeriesActive() const {
    return tapEstimator_->isSeriesActive(tapClock_ ? tapClock_() : juce::Time::getMillisecondCounterHiRes());
}

void TimelineTransportBar::setTapShortcut(const juce::String& key) {
    tapKey_ = key;
    refreshTapTooltip();
}

void TimelineTransportBar::refreshTapTooltip() {
    setGlyphTooltip(tapButton_, formatShortcutHint("Tap tempo: tap in time with the song", tapKey_));
}

// One short flash per tap: the button lights (its own eased on-state), and goes dark again kTapFlashMs later unless a
// later tap re-lit it, so a run of taps never leaves it stuck on.
void TimelineTransportBar::flashTapButton() {
    tapButton_.setToggleState(true, juce::dontSendNotification);
    const int generation = ++tapFlashGeneration_;
    juce::Timer::callAfterDelay(kTapFlashMs,
                                [safe = juce::Component::SafePointer<TimelineTransportBar>(this), generation] {
                                    if (safe != nullptr && safe->tapFlashGeneration_ == generation)
                                        safe->tapButton_.setToggleState(false, juce::dontSendNotification);
                                });
}

// The digits ease from what the label shows to the new tempo; the poll leaves the label alone until they land.
void TimelineTransportBar::easeBpmTo(double bpm) {
    bpmAnim_.stop();
    if (bpmLabel_.isBeingEdited())
        return;
    const double from = bpmLabel_.getText().getDoubleValue();
    if (!FadeVisibility::canAnimateIn(this) || std::abs(from - bpm) < 0.05) {
        bpmLabel_.setText(formatBpm(bpm), juce::dontSendNotification);
        return;
    }
    bpmAnim_.start(
        bpmUpdater_, motionMs(kBpmEaseMs, FadeVisibility::kReducedMs), easeOutCubic,
        [this, from, bpm](float t) {
            bpmLabel_.setText(formatBpm(from + (bpm - from) * (double)t), juce::dontSendNotification);
        },
        [this, bpm] { bpmLabel_.setText(formatBpm(bpm), juce::dontSendNotification); });
}

//==============================================================================
juce::String TimelineTransportBar::formatBpm(double bpm) { return juce::String(bpm, 1); }

juce::String TimelineTransportBar::formatTimeSig(int numerator, int denominator) {
    return juce::String(numerator) + "/" + juce::String(denominator);
}

juce::String TimelineTransportBar::formatBarBeat(double ppq, int tsNumerator, int tsDenominator, double barStartPpq,
                                                 juce::int64 barIndex) {
    const double beatsPerBar = beatsPerBarFrom(tsNumerator, tsDenominator);
    const double safePpq = std::isfinite(ppq) ? std::max(0.0, ppq - barStartPpq) : 0.0;

    juce::int64 bar = (juce::int64)std::floor(safePpq / beatsPerBar);
    double beatInBar = safePpq - (double)bar * beatsPerBar;
    // Guard float error landing exactly on (or a hair past) the next bar boundary.
    if (beatInBar >= beatsPerBar) {
        beatInBar -= beatsPerBar;
        ++bar;
    } else if (beatInBar < 0.0) {
        beatInBar = 0.0;
    }

    int beatNumber = (int)std::floor(beatInBar) + 1;
    const double fractionalBeat = beatInBar - std::floor(beatInBar);
    int ticks = (int)std::llround(fractionalBeat * 960.0);
    if (ticks >= 960) {
        ticks = 0;
        ++beatNumber;
    }

    const int beatsPerBarRounded = std::max(1, (int)std::llround(beatsPerBar));
    if (beatNumber > beatsPerBarRounded) {
        beatNumber = 1;
        ++bar;
    }

    const juce::String barStr = juce::String(barIndex + bar + 1).paddedLeft('0', 3);
    const juce::String ticksStr = juce::String(ticks).paddedLeft('0', 3);
    return barStr + "." + juce::String(beatNumber) + "." + ticksStr;
}

//==============================================================================
int TimelineTransportBar::getFixedWidth() const {
    const int cell = (int)neutralChipSpec(ToolbarButtonLayout::Inline).iconCell;
    return 2 * kEdgePaddingX + cell + kGroupGap + kBpmLabelWidth + kCaptionGap + kGap + kTimeSigLabelWidth;
}

int TimelineTransportBar::getFoldWidth(const juce::Component& control) const {
    if (&control == &songKeyField_)
        return kCaptionGap + kSongKeyFieldWidth;
    if (&control == readout_.get())
        return 2 * kGap + kReadoutWidth;
    if (&control == &tapButton_)
        return (int)neutralChipSpec(ToolbarButtonLayout::Inline).iconCell;
    return (int)neutralChipSpec(ToolbarButtonLayout::Inline).iconCell + kButtonGap;
}

std::vector<juce::Component*> TimelineTransportBar::getFoldableControls() const {
    auto* self = const_cast<TimelineTransportBar*>(this);
    std::vector<juce::Component*> controls{&self->returnToStartButton_, &self->recordButton_,    &self->loopButton_,
                                           &self->punchButton_,         &self->metronomeButton_, &self->tapButton_,
                                           &self->songKeyField_,        self->readout_.get()};
    if (followButton_ != nullptr)
        controls.push_back(followButton_.getComponent());
    return controls;
}

void TimelineTransportBar::resized() {
    auto bounds = getLocalBounds().reduced(kEdgePaddingX, kEdgePaddingY);

    // A control arriving or leaving takes only its present part of the room, gap included, and the others follow.
    const auto presence = [this](const juce::Component& c) { return foldPresence ? foldPresence(c) : 1.0f; };
    // Whole or not at all: a very narrow bar drops what no longer fits, last first, rather than cutting it.
    const auto take = [&bounds](int width) {
        if (bounds.getWidth() >= width)
            return bounds.removeFromLeft(width);
        bounds.removeFromLeft(bounds.getWidth());
        return bounds;
    };
    const auto centred = [](juce::Rectangle<int> slot, int height) {
        return slot.withSizeKeepingCentre(slot.getWidth(), height);
    };

    // The playback buttons: what the song does while it plays. The metronome's options and count-in are under its
    // corner menu; Follow is the panel's, borrowed.
    const auto spec = neutralChipSpec(ToolbarButtonLayout::Inline);
    const int buttonHeight = std::min((int)spec.height, getHeight());
    const int buttonY = (getHeight() - buttonHeight) / 2;
    for (juce::Component* button :
         std::initializer_list<juce::Component*>{&returnToStartButton_, &playStopButton_, &recordButton_, &loopButton_,
                                                 &punchButton_, &metronomeButton_, followButton_.getComponent()}) {
        if (button == nullptr)
            continue;
        const float p = presence(*button);
        const auto slot = take(foldPart((int)spec.iconCell, p)).withY(buttonY).withHeight(buttonHeight);
        placeInFoldSlot(*button, slot, (int)spec.iconCell, p);
        bounds.removeFromLeft(foldPart(kButtonGap, p));
    }
    bounds.removeFromLeft(kGroupGap - kButtonGap);

    const int labelHeight = std::max(0, bounds.getHeight() - kLabelHeightInset);
    bpmLabel_.setBounds(centred(take(kBpmLabelWidth), labelHeight));
    bounds.removeFromLeft(kCaptionGap);
    const float tap = presence(tapButton_);
    placeInFoldSlot(tapButton_, take(foldPart((int)spec.iconCell, tap)).withY(buttonY).withHeight(buttonHeight),
                    (int)spec.iconCell, tap);
    bounds.removeFromLeft(kGap);
    timeSigLabel_.setBounds(centred(take(kTimeSigLabelWidth), labelHeight));
    const float key = presence(songKeyField_);
    bounds.removeFromLeft(foldPart(kCaptionGap, key));
    placeInFoldSlot(songKeyField_, centred(take(foldPart(kSongKeyFieldWidth, key)), std::min(24, bounds.getHeight())),
                    kSongKeyFieldWidth, key);
    const float position = presence(*readout_);
    bounds.removeFromLeft(foldPart(kGap * 2, position));
    placeInFoldSlot(*readout_, take(foldPart(kReadoutWidth, position)), kReadoutWidth, position);
}

//==============================================================================
// The glyph buttons are children, so the badge/armed-outline overlay must paint OVER
// them -- paint() runs BEFORE children paint (ModuleComponent/MixerColumnComponent's own
// overlay is the same paintOverChildren() split, for the same reason).
void TimelineTransportBar::paintOverChildren(juce::Graphics& g) { paintMidiLearnOverlays(g); }

} // namespace synth::ui
