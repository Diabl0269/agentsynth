// DrumPadControlsFollow.cpp -- the picked pad's part in following the song key: its "Follow key" tick, the note it
// plays and the note it lands on (or why it has none), a file pad's Root note, and the Tune scale dimming while the
// song key decides the pitch.
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadControls.h"
#include "UI/Layout/FollowKeyField.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

using synth::drums::Pitched;

namespace {

constexpr float kReadoutFont = 11.0f;
constexpr float kDimmedRow = 0.45f;
constexpr int kDefaultRoot = 60; // where an unset Root starts stepping

} // namespace

void PadNoteReadout::set(const juce::String& from, const juce::String& to, bool moved) {
    if (from == from_ && to == to_ && moved == moved_)
        return;
    from_ = from;
    to_ = to;
    moved_ = moved;
    setTitle(text());
    repaint();
}

juce::String PadNoteReadout::text() const {
    return to_.isEmpty() ? from_ : from_ + juce::String::fromUTF8(" \xe2\x86\x92 ") + to_;
}

void PadNoteReadout::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto muted = c.textMuted.interpolatedWith(c.textPrimary, 0.2f);
    juce::AttributedString words;
    words.setJustification(juce::Justification::centredRight);
    words.setWordWrap(juce::AttributedString::none);
    const auto plain = synth::theme::AppLookAndFeel::uiFont(kReadoutFont);
    if (to_.isEmpty()) {
        words.append(from_, plain, muted);
    } else {
        words.append(from_ + juce::String::fromUTF8(" \xe2\x86\x92 "), plain, muted);
        words.append(to_, moved_ ? synth::theme::AppLookAndFeel::uiSemiBoldFont(kReadoutFont) : plain,
                     moved_ ? c.accent : muted);
    }
    words.draw(g, getLocalBounds().toFloat());
}

void DrumPadControls::setUpFollowControls() {
    followTick_.setButtonText("Follow key");
    followTick_.setComponentID("drumPadFollowKey");
    followTick_.setWantsKeyboardFocus(true);
    followTick_.onEscape = [this] {
        if (onEscape)
            onEscape();
    };
    followTick_.onClick = [this] {
        if (bound_ >= 0 && onFollowChanged)
            onFollowChanged(bound_, followTick_.getToggleState());
    };
    addChildComponent(followTick_);
    readout_.setComponentID("drumPadSounding");
    addAndMakeVisible(readout_);
    rootCaption_.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f));
    rootCaption_.setJustificationType(juce::Justification::centredRight);
    rootCaption_.setMinimumHorizontalScale(1.0f);
    addChildComponent(rootCaption_);
    root_.setComponentID("drumPadRoot");
    root_.setTypable(true);
    root_.setWidestValueText("C#-2");
    root_.setTooltip("The note this file sounds at. Set it so the pad can follow the song key. A note in the file's "
                     "name fills it in.");
    root_.onStep = [this](int delta) {
        if (onRootStep)
            onRootStep(delta);
    };
    root_.onTypedValue = [this](const juce::String& text) {
        if (onRootTyped)
            onRootTyped(text);
    };
    addChildComponent(root_);
}

void DrumPadControls::refreshRoot(const synth::drums::Pad& pad) {
    rootOn_ = pad.kind == synth::drums::PadKind::File;
    root_.setRange(0, 127, kDefaultRoot);
    root_.setValue(pad.root >= 0 ? pad.root : kDefaultRoot);
    root_.setValueText(pad.root >= 0 ? synth::drums::noteName(pad.root) : juce::String("Set"));
    root_.setTitle("Root note for " + pad.name + (pad.root >= 0 ? juce::String() : ", not set"));
    fadeRoot_.setShown(rootOn_);
}

void DrumPadControls::refreshFollow() {
    if (bound_ < 0)
        return;
    const auto& pad = kit_.pad(bound_);
    const auto key = songKey ? songKey() : std::nullopt;
    const auto pitch = kit_.padPitch(bound_);
    const bool kitFollows = kit_.followsSongKey();
    const bool canFollow = pitch.pitched == Pitched::Yes;
    juce::String from, to;
    bool moved = false;
    if (kitFollows && !canFollow) {
        from = pitch.pitched == Pitched::Recorded ? "Recorded"
               : pitch.pitched == Pitched::NoRoot ? "Set root"
                                                  : "No pitch";
    } else if (kitFollows && key.has_value()) {
        const int sounding = kit_.soundingNote(bound_, key);
        from = synth::drums::noteName(pitch.own);
        moved = sounding != pitch.own;
        if (moved)
            to = synth::drums::noteName(sounding);
    }
    readout_.set(from, to, moved);
    readout_.setTooltip(from == "No pitch"   ? pad.name + " has no clear pitch, so it stays put"
                        : from == "Recorded" ? pad.name + " plays a recorded kit sound, so it stays put"
                        : from == "Set root" ? "Set the Root note so " + pad.name + " can follow the song key"
                                             : juce::String());
    followTick_.setToggleState(pad.followsKey, juce::dontSendNotification);
    followTick_.setTitle("Follow key: " + pad.name);
    followTick_.setTooltip(pad.name + " plays the nearest note in the song key. Its own note is kept.");
    const bool tickOn = kitFollows && canFollow;
    const bool tickChanged = tickOn != tickOn_;
    tickOn_ = tickOn;
    fadeTick_.setShown(tickOn_);
    if (tickChanged)
        resized(); // the readout gives the tick its place
    dimTuneScale(kitFollows && canFollow && pad.followsKey && key.has_value());
}

// The song key decides the pitch then, so the Tune scale is a step back; it stays operable.
void DrumPadControls::dimTuneScale(bool dim) {
    const float target = dim ? kDimmedRow : 1.0f;
    if (juce::exactlyEqual(target, tuneRowTarget_))
        return;
    tuneRowTarget_ = target;
    dimDriver_.stop(updater_);
    const float from = tuneKey_->getAlpha();
    const auto apply = [this](float alpha) {
        tuneKey_->setAlpha(alpha);
        tuneKeyLabel_.setAlpha(alpha);
    };
    if (animationsOff() || !isShowing()) {
        apply(target);
        return;
    }
    dimDriver_.start(
        updater_, prefersReducedMotion() ? kReducedMs : kGlideMs, easeOutCubic,
        [apply, from, target](float t) { apply(from + (target - from) * t); }, [apply, target] { apply(target); });
}

} // namespace synth::ui
