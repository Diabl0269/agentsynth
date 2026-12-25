#include "TimelineTransportBar.h"
#include "Transport/Metronome.h"
#include "Transport/MetronomeOptions.h"
#include "UI/Controls/FineDrag/FineDrag.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReadingFocusOrder.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Timeline/MetronomeOptionsPanel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Every button is a neutral chip (neutralChipSpec) with this much between two of a group; groups stand kGroupGap apart.
constexpr int kButtonGap = 4;
constexpr int kGroupGap = 12;
constexpr int kGap = 7; // between the readouts
// The bar's own padding inside its strip.
constexpr int kEdgePaddingX = 4;
constexpr int kEdgePaddingY = 2;
constexpr int kBpmLabelWidth = 52;
constexpr int kTimeSigLabelWidth = 40;
constexpr int kSongKeyFieldWidth = 132;
constexpr int kReadoutWidth = 92;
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
    : synth::ui::midilearn::RightClickSafeButton<SpaceClaimingButton<ToolbarButton>>(name)
    , glyph_(glyph) {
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
    const auto shape = [this, lit] {
        switch (glyph_) {
        case Glyph::PlayStop:
            return lit ? Shape::Stop : Shape::Play;
        case Glyph::Record:
            return lit ? Shape::RecordOn : Shape::RecordIdle;
        case Glyph::Loop:
            return Shape::Loop;
        case Glyph::Metronome:
            return Shape::Metronome;
        case Glyph::ReturnToStart:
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
    : metronomeOptions_(std::make_unique<MetronomeOptions>()) {
    addAndMakeVisible(returnToStartButton_);
    returnToStartButton_.setComponentID("timelineTransportReturnToStart");
    returnToStartButton_.setTitle("Return to Start");
    returnToStartButton_.setDescription("Move the playhead to the start of the timeline");
    returnToStartButton_.setTooltip("Return to Start");
    returnToStartButton_.onClick = [this] {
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
        if (transport_ == nullptr)
            return;
        if (transport_->getPositionSnapshot().playing) {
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
    recordButton_.setTooltip("Record (arms the first armed track; implies Play)");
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
        if (transport_ == nullptr)
            return;
        const auto snap = transport_->getPositionSnapshot();
        transport_->setLoop(snap.loopStartPpq, snap.loopEndPpq, !snap.looping);
    };

    // The bar's own mouseDown() is the right-click MIDI Learn menu (TimelineTransportBarMidiLearn.cpp): it only hears
    // a glyph button's click when it is registered on the button, or no menu opens.
    for (GlyphButton* button :
         std::initializer_list<GlyphButton*>{&playStopButton_, &recordButton_, &loopButton_, &metronomeButton_})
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
    bpmLabel_.setTooltip("Tempo at the playhead (double-click to type, drag to scrub - hold Shift for fine)");
    bpmLabel_.setEditable(false, true, false); // double-click to edit, same idiom as the track-name label
    bpmLabel_.setText(formatBpm(120.0), juce::dontSendNotification);
    bpmLabel_.onTextChange = [this] {
        if (transport_ != nullptr)
            transport_->setBpmAt(transport_->getPositionSnapshot().ppq, bpmLabel_.getText().getDoubleValue());
    };

    addAndMakeVisible(timeSigLabel_);
    timeSigLabel_.setComponentID("timelineTransportTimeSigLabel");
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
            applied = transport_->setTimeSignatureAt(transport_->getPositionSnapshot().ppq, numerator, denominator);
        }
        if (!applied) {
            // Revert to whatever the transport is CURRENTLY reporting (not a remembered value —
            // a rejected edit never posted anything, so the transport's own snapshot is still the
            // last known-good time signature).
            int numerator = 4, denominator = 4;
            if (transport_ != nullptr) {
                const auto snap = transport_->getPositionSnapshot();
                numerator = snap.timeSigNumerator;
                denominator = snap.timeSigDenominator;
            }
            timeSigLabel_.setText(formatTimeSig(numerator, denominator), juce::dontSendNotification);
        }
    };

    addAndMakeVisible(songKeyField_);

    // The labels and buttons are centred in the strip at different heights, which would sort them by top edge.
    synth::ui::setReadingFocusOrder({&returnToStartButton_, &playStopButton_, &recordButton_, &loopButton_,
                                     &metronomeButton_, &bpmLabel_, &timeSigLabel_, &songKeyField_});
    refreshMetronomeTooltip();
}

void TimelineTransportBar::setFollowButton(juce::Component& button) {
    followButton_ = &button;
    addAndMakeVisible(button);
    synth::ui::setReadingFocusOrder({&returnToStartButton_, &playStopButton_, &recordButton_, &loopButton_,
                                     &metronomeButton_, &button, &bpmLabel_, &timeSigLabel_, &songKeyField_});
    resized();
}

//==============================================================================
double TimelineTransportBar::currentBpmForDrag() const noexcept {
    return transport_ != nullptr ? transport_->getPositionSnapshot().bpm : bpmLabel_.getText().getDoubleValue();
}

void TimelineTransportBar::applyDraggedBpm(double anchorBpm, float deltaY) {
    if (transport_ == nullptr)
        return;
    const double newBpm = anchorBpm + (double)(deltaY / kBpmDragPixelsPerStep);
    transport_->setBpmAt(transport_->getPositionSnapshot().ppq, newBpm);
    const double clamped = juce::jlimit(synth::TransportService::kMinBpm, synth::TransportService::kMaxBpm, newBpm);
    bpmLabel_.setText(formatBpm(clamped), juce::dontSendNotification);
}

//==============================================================================
void TimelineTransportBar::setRecordingState(bool recording) noexcept {
    recordButton_.setToggleState(recording, juce::dontSendNotification);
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

    // Never stomp on an in-progress edit: juce::Label::setText() unconditionally discards any open
    // editor's contents (see Label::hideEditor's call site), so a poll landing mid-keystroke would
    // otherwise fight the user's own typing.
    if (!bpmLabel_.isBeingEdited())
        bpmLabel_.setText(formatBpm(snapshot.bpm), juce::dontSendNotification);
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

void TimelineTransportBar::refreshReadout(const synth::TransportService::PositionSnapshot& snapshot) {
    const juce::String text = formatBarBeat(snapshot.ppq, snapshot.timeSigNumerator, snapshot.timeSigDenominator,
                                            snapshot.barStartPpq, snapshot.barIndex);
    if (text == lastReadoutText_)
        return;
    lastReadoutText_ = text;
    ++readoutRepaintCount_;
    repaint(readoutBounds_);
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
// What the playback buttons, the tempo and the time signature need; the key field and the readout take what is left.
int TimelineTransportBar::getWidthToTimeSignature() const {
    return kEdgePaddingX + getButtonsWidth() + kGroupGap + kBpmLabelWidth + kGap + kTimeSigLabelWidth;
}

int TimelineTransportBar::getButtonsWidth() const {
    const int buttons = followButton_ != nullptr ? 6 : 5;
    return buttons * ((int)neutralChipSpec(ToolbarButtonLayout::Inline).iconCell + kButtonGap) - kButtonGap;
}

void TimelineTransportBar::resized() {
    auto bounds = getLocalBounds().reduced(kEdgePaddingX, kEdgePaddingY);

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
                                                 &metronomeButton_, followButton_.getComponent()}) {
        if (button == nullptr)
            continue;
        button->setBounds(take((int)spec.iconCell).withY(buttonY).withHeight(buttonHeight));
        bounds.removeFromLeft(kButtonGap);
    }
    bounds.removeFromLeft(kGroupGap - kButtonGap);

    const int labelHeight = std::max(0, bounds.getHeight() - kLabelHeightInset);
    bpmLabel_.setBounds(centred(take(kBpmLabelWidth), labelHeight));
    bounds.removeFromLeft(kGap);
    timeSigLabel_.setBounds(centred(take(kTimeSigLabelWidth), labelHeight));
    bounds.removeFromLeft(kCaptionGap);
    // The field takes what a short bar has left rather than overlapping the time signature.
    songKeyField_.setBounds(centred(bounds.removeFromLeft(kSongKeyFieldWidth), std::min(24, bounds.getHeight())));
    bounds.removeFromLeft(kGap * 2);

    readoutBounds_ = bounds.removeFromLeft(kReadoutWidth);
}

//==============================================================================
void TimelineTransportBar::paint(juce::Graphics& g) {
    using namespace synth::theme;

    juce::Colour textMuted;
    float monoSize = 11.0f;
    if (auto* lf = dynamic_cast<AppLookAndFeel*>(&getLookAndFeel())) {
        textMuted = lf->getTheme().colors.textMuted;
        monoSize = lf->getTheme().type.value + 1.0f;
    } else {
        textMuted = juce::Colours::lightgrey;
    }

    if (readoutBounds_.getWidth() > 0) {
        g.setColour(textMuted);
        g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), monoSize, juce::Font::plain));
        g.drawText(lastReadoutText_, readoutBounds_, juce::Justification::centredLeft, false);
    }
}

// The four glyph buttons are children, so the badge/armed-outline overlay must paint OVER
// them -- paint() above runs BEFORE children paint (ModuleComponent/MixerColumnComponent's own
// overlay is the same paintOverChildren() split, for the same reason).
void TimelineTransportBar::paintOverChildren(juce::Graphics& g) { paintMidiLearnOverlays(g); }

} // namespace synth::ui
