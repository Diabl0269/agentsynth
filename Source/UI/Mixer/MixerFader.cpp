// Concern: MixerFader's slider wiring, undo bracket and dB readout. The file holds
// the taper-based NormalisableRange and the onDragStart/onDragEnd gesture wiring in bind() below.
#include "MixerFader.h"
#include "ShortcutManager/ShortcutManager.h"

#include "AppUndoManager.h"
#include "MixerDbAccessibilityText.h"
#include "MixerFaderSlider.h"
#include "MixerFaderTaper.h"
#include "MixerValueField.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include <cmath>

// Channel link (docs/mixer/channel-link.md): `linkedPeers` names the other members' gain parameters. At the start of a
// gesture the fader notes each one's level; while the gesture runs every change of its own level moves the others by
// the same dB (each clamped at its own ends, and put back exactly when the drag returns), and the whole gesture stays
// this fader's ONE undo bracket because the peers are moved without a bracket of their own (`followDepth_` above zero
// makes a peer's own fader skip its bracket). A nudge moves the peers by the asked step even when this fader sits at
// its end.

namespace synth::ui {

int MixerFader::liveUnbindCallCountForTest_ = 0;
int MixerFader::followDepth_ = 0;

MixerFader::MixerFader()
    : slider_(std::make_unique<MixerFaderSlider>()) {
    slider_->setSliderStyle(juce::Slider::LinearVertical);
    slider_->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    // The panel is the single focusable leaf (MixerPanelComponent::keyPressed) -- a
    // focused Slider would otherwise eat Up/Down before the panel ever saw them (the keyboard-focus trap
    // docs/control/shortcuts.md documents).
    slider_->setWantsKeyboardFocus(false);
    applyDbAccessibilityText(*slider_);
    addAndMakeVisible(*slider_);

    levelField_ = std::make_unique<MixerValueField>();
    addAndMakeVisible(*levelField_);
}

MixerFader::~MixerFader() { unbind(); }

juce::Slider& MixerFader::getSlider() const noexcept { return *slider_; }

MixerValueField& MixerFader::getLevelFieldForTest() noexcept { return *levelField_; }

void MixerFader::setLevelFieldId(const juce::String& id) { levelField_->setFieldTestId(id); }

void MixerFader::bind(juce::AudioProcessorGraph& graph, AppUndoManager& undoManager, juce::AudioParameterFloat& param) {
    unbind();
    graph_ = &graph;
    undoManager_ = &undoManager;
    param_ = &param;

    // juce::SliderParameterAttachment's OWN constructor calls slider.setNormalisableRange()
    // (built from the param's own linear mapping) and overwrites slider.textFromValueFunction --
    // so attachment_ must be constructed FIRST, and our own taper range/accessibility text
    // installed AFTER, or the attachment silently undoes both. setNormalisableRange() only ever
    // changes how a value maps to a 0..1 proportion, never the slider's CURRENT value itself
    // (juce::Slider::Pimpl::setNormalisableRange is exactly `normRange = newRange`), so swapping
    // the range here is safe even though attachment_'s constructor already pushed the param's
    // initial value into the slider under its own (temporary) range.
    attachment_ = std::make_unique<juce::SliderParameterAttachment>(param, *slider_);

    // The slider's VALUE stays the param's own dB range (start/end/interval copied field-for-field) -- only
    // convertTo0to1/convertFrom0to1 change, to faderDbToFraction/faderFractionToDb (MixerFaderTaper.h), so the
    // on-screen THUMB POSITION follows Cubase's taper while getValue()/setValue() (and therefore the bound parameter)
    // never leave linear dB. snapToLegalValue keeps the pre-existing 0.1 dB granularity, just re-expressed as a lambda
    // since the range's own `interval` field is ignored once a custom snapToLegalValueFunction is supplied
    // (juce::NormalisableRange::snapToLegalValue).
    const auto floatRange = param.getNormalisableRange();
    const double rangeStartDb = (double)floatRange.start;
    const double rangeEndDb = (double)floatRange.end;
    const double intervalDb = (double)floatRange.interval;
    slider_->setNormalisableRange(juce::NormalisableRange<double>(
        rangeStartDb, rangeEndDb,
        [](double, double, double proportion) { return (double)faderFractionToDb((float)proportion); },
        [](double, double, double valueDb) { return (double)faderDbToFraction((float)valueDb); },
        [intervalDb](double start, double end, double valueDb) {
            double snapped = valueDb;
            if (intervalDb > 0.0)
                snapped = start + std::round((valueDb - start) / intervalDb) * intervalDb;
            return juce::jlimit(start, end, snapped);
        }));
    applyDbAccessibilityText(*slider_);

    // Every gesture MixerFaderSlider starts (drag, Cmd-click/double-click reset, a wheel
    // step) calls these directly -- see MixerFaderSlider.h's class comment for why it can't rely on
    // juce::SliderParameterAttachment's own Slider::Listener gesture notifications the way a stock
    // Slider drag would.
    slider_->onDragStart = [this] {
        if (param_ != nullptr)
            param_->beginChangeGesture();
    };
    slider_->onDragEnd = [this] {
        if (param_ != nullptr)
            param_->endChangeGesture();
    };
    param_->addListener(this);
    glideOnRestore(*slider_, restoreGlideKey_, [this](double db) { showLevel((float)db); });
    showLevel(param_->get());
}

void MixerFader::unbind() {
    if (param_ != nullptr) {
        ++liveUnbindCallCountForTest_;
        param_->removeListener(this);
    }
    attachment_.reset();
    param_ = nullptr;
    graph_ = nullptr;
    undoManager_ = nullptr;
    gestureActive_ = false;
    undoGesture_.reset(); // its end can no longer arrive
    peers_.clear();       // raw pointers into a graph that is going away
}

void MixerFader::parameterValueChanged(int, float) {
    if (param_ == nullptr)
        return;
    if (gestureActive_ && !peers_.empty())
        followPeers(nudgeDeltaDb_.value_or(param_->get() - gestureStartDb_));
    // AudioProcessorParameter::Listener callbacks can land on any thread that writes the
    // parameter (a fader drag is message-thread, but stay safe generically); the label update is
    // message-thread-only UI work. SafePointer, not a raw `this` -- unbind()/destruction does not
    // cancel an already-queued callback (same pattern as every other callAsync call site in this
    // codebase, e.g. ModuleComponentInteraction.cpp), and this fader can be torn down (a graph
    // rebuild from undo/redo, or MixerPanelComponent::rebuild()) before the queued message runs.
    juce::Component::SafePointer<MixerFader> safeThis(this);
    juce::MessageManager::callAsync([safeThis, db = param_->get()] {
        // While the fader travels to a restored level the readout counts along with it.
        if (safeThis != nullptr && !isValueGliding(*safeThis->slider_))
            safeThis->showLevel(db);
    });
}

bool MixerFader::nudge(float deltaDb) {
    if (param_ == nullptr)
        return false;
    const auto range = param_->getNormalisableRange();
    const float target = juce::jlimit(range.start, range.end, param_->get() + deltaDb);
    // Same bracket a real slider drag produces (juce::SliderParameterAttachment calls these two
    // around every drag) -- parameterGestureChanged (already listening, see the class comment)
    // brackets exactly one undo gesture around them, so a
    // key nudge costs one undo step, same as a mouse drag.
    param_->beginChangeGesture();
    nudgeDeltaDb_ = deltaDb; // the peers take the asked step even when this fader is already at its end
    param_->setValueNotifyingHost(range.convertTo0to1(target));
    nudgeDeltaDb_.reset();
    param_->endChangeGesture();
    return true;
}

void MixerFader::setChannelName(const juce::String& name) {
    slider_->setTitle(name.isEmpty() ? juce::String("Fader") : name + " fader");
    setNudgeShortcutText(nudgeShortcutText_);
    levelField_->setTitle(name.isEmpty() ? juce::String("Fader level") : name + " fader level");
}

// The field paints the bare number; the unit rides in the accessible value, so a screen reader still says dB.
void MixerFader::showLevel(float db) {
    levelField_->setText(mixerLevelDbText(db));
    levelField_->setAccessibleValue(mixerLevelDbText(db) + " dB");
}

juce::String MixerFader::defaultNudgeShortcutText() {
    return ShortcutManager::keyPressToDisplayString(
               juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0)) +
           " / " +
           ShortcutManager::keyPressToDisplayString(
               juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0));
}

// The keys nudge the focused channel by 1 dB; the same chord with Alt added nudges 0.1 dB.
void MixerFader::setNudgeShortcutText(const juce::String& keys) {
    nudgeShortcutText_ = keys;
    refreshTooltip();
}

void MixerFader::setMidiMappingLabel(const juce::String& label) {
    if (label == midiMappingLabel_)
        return;
    midiMappingLabel_ = label;
    refreshTooltip();
}

void MixerFader::refreshTooltip() {
    slider_->setTooltip(synth::ui::midilearn::tooltipWithMidiMapping(
        formatShortcutHint("Channel level: drag to change (Shift for fine; Alt with the keys for 0.1 dB)",
                           nudgeShortcutText_),
        midiMappingLabel_));
}

void MixerFader::grabAccessibilityFocus() {
    if (auto* handler = slider_->getAccessibilityHandler())
        handler->grabFocus();
}

void MixerFader::parameterGestureChanged(int, bool gestureIsStarting) {
    if (graph_ == nullptr || undoManager_ == nullptr || followDepth_ > 0)
        return;
    if (gestureIsStarting) {
        gestureActive_ = true;
        undoGesture_ = undoManager_->beginGesture(*graph_);
        beginLinkedGesture();
    } else if (gestureActive_) {
        gestureActive_ = false;
        endLinkedGesture();
        undoManager_->endGesture(*graph_, undoGesture_);
    }
}

// Channel link: the peers are the other linked strips' gain parameters. Each is moved with the host's own begin and
// end of a gesture (so automation sees a touch) but with `followDepth_` raised, so no second undo bracket opens.
void MixerFader::beginLinkedGesture() {
    peers_.clear();
    gestureStartDb_ = param_ != nullptr ? param_->get() : 0.0f;
    if (!linkedPeers)
        return;
    for (auto* peer : linkedPeers())
        if (peer != nullptr && peer != param_)
            peers_.push_back({peer, peer->get()});
    ++followDepth_;
    for (const auto& peer : peers_)
        peer.param->beginChangeGesture();
    --followDepth_;
}

void MixerFader::endLinkedGesture() {
    ++followDepth_;
    for (const auto& peer : peers_)
        peer.param->endChangeGesture();
    --followDepth_;
    peers_.clear();
}

void MixerFader::followPeers(float deltaDb) {
    ++followDepth_;
    for (const auto& peer : peers_) {
        const auto range = peer.param->getNormalisableRange();
        const float target = juce::jlimit(range.start, range.end, peer.startDb + deltaDb);
        peer.param->setValueNotifyingHost(range.convertTo0to1(target));
    }
    --followDepth_;
}

void MixerFader::resized() {
    levelField_->setBounds(mixerLevelFieldBounds(getLocalBounds()));
    slider_->setBounds(sliderBoundsFor(getLocalBounds()));
}

} // namespace synth::ui
