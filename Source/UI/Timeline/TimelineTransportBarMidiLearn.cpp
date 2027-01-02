// Right-click MIDI Learn on the transport bar's learnable buttons
// (docs/control/midi-remote-ui.md#right-click-midi-learn--coverage). Unlike the module card
// and the mixer column, every target here is an
// ACTION target (docs/control/midi-remote.md#action-targets), not a graph parameter -- the bar
// stays graph-free (Source/UI/CLAUDE.md's track-header precedent: "never sees the graph"), and it
// knows only the fixed ShortcutManager action ids its own glyphs invoke. That is also why
// there is no per-instance registry here the way ModuleComponent/MixerColumnComponent need one:
// the (component -> target) mapping is fixed at construction (one glyph, one action id) rather
// than built up by a registerMidiLearnable() call per control, so actionIdForGlyph()/
// glyphButtonForAction() are a plain switch instead of a std::vector<Entry>.
//
// Learn/forget/query route through NEW callbacks (onMidiLearnRequested(actionId) etc.) rather than
// GraphEditor's node-keyed ones, wired by MainComponent straight to
// MidiLearnController::armAction()/forgetAction()/queryActionMappings() -- see
// MidiLearnController.h's own comment on why an action assignment is a GLOBAL profile edit, not a
// project-doc one.

#include "TimelineTransportBar.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

// ============================================================================
// Glyph <-> action id
// ============================================================================

juce::String TimelineTransportBar::actionIdForGlyph(GlyphButton::Glyph glyph) {
    switch (glyph) {
    case GlyphButton::Glyph::PlayStop:
        return "transportTogglePlayStop";
    case GlyphButton::Glyph::Record:
        return "transportRecord";
    case GlyphButton::Glyph::Loop:
        return "transportToggleLoop";
    case GlyphButton::Glyph::Punch:
        return "transportTogglePunch";
    case GlyphButton::Glyph::Metronome:
        return "transportToggleMetronome";
    case GlyphButton::Glyph::Tap:
        return "transportTapTempo";
    case GlyphButton::Glyph::ReturnToStart:
        return {}; // not a MIDI Learn target
    }
    return {};
}

TimelineTransportBar::GlyphButton* TimelineTransportBar::glyphButtonForAction(const juce::String& actionId) {
    if (actionId == actionIdForGlyph(GlyphButton::Glyph::PlayStop))
        return &playStopButton_;
    if (actionId == actionIdForGlyph(GlyphButton::Glyph::Record))
        return &recordButton_;
    if (actionId == actionIdForGlyph(GlyphButton::Glyph::Loop))
        return &loopButton_;
    if (actionId == actionIdForGlyph(GlyphButton::Glyph::Punch))
        return &punchButton_;
    if (actionId == actionIdForGlyph(GlyphButton::Glyph::Metronome))
        return &metronomeButton_;
    if (actionId == actionIdForGlyph(GlyphButton::Glyph::Tap))
        return &tapButton_;
    return nullptr;
}

juce::String TimelineTransportBar::displayNameForGlyph(GlyphButton::Glyph glyph) {
    switch (glyph) {
    case GlyphButton::Glyph::PlayStop:
        return "Play/Stop";
    case GlyphButton::Glyph::Record:
        return "Record";
    case GlyphButton::Glyph::Loop:
        return "Loop";
    case GlyphButton::Glyph::Punch:
        return "Punch";
    case GlyphButton::Glyph::Metronome:
        return "Metronome";
    case GlyphButton::Glyph::Tap:
        return "Tap Tempo";
    case GlyphButton::Glyph::ReturnToStart:
        return "Return to Start";
    }
    return {};
}

// ============================================================================
// Right-click dispatch
// ============================================================================

void TimelineTransportBar::mouseDown(const juce::MouseEvent& e) {
    auto* button = dynamic_cast<GlyphButton*>(e.eventComponent);
    if (button == nullptr)
        return;
    if (!e.mods.isPopupMenu()) {
        // The metronome's corner press has already opened its options here, which keep the keys.
        if (onPressedByMouse && getOpenMetronomeOptions() == nullptr)
            onPressedByMouse();
        return;
    }
    showActionMenu(actionIdForGlyph(button->getGlyph()), *button);
}

void TimelineTransportBar::showActionMenu(const juce::String& actionId, juce::Component& anchor) {
    auto* button = glyphButtonForAction(actionId);
    if (button == nullptr)
        return; // not a MIDI Learn target

    // The metronome's menu also opens its options, so it shows without the MIDI Remote host (headless build).
    const bool isMetronome = button->getGlyph() == GlyphButton::Glyph::Metronome;
    if (!onMidiLearnRequested && !isMetronome)
        return; // headless build, or the MIDI Remote host isn't wired

    refreshMidiLearnBadges(); // a menu names the mapping as it is now, not as of the last poll
    const juce::String label = getMidiLearnState(actionId).label;
    // Another surface's button (the status bar's) anchors the options popover itself; ours resolves its own fold.
    const juce::Component::SafePointer<juce::Component> otherAnchor(&anchor != button ? &anchor : nullptr);
    const bool usesOtherAnchor = otherAnchor != nullptr;

    juce::Component::SafePointer<TimelineTransportBar> safeThis(this);

    synth::ui::midilearn::MenuContent content;
    content.targetName = displayNameForGlyph(button->getGlyph());
    content.mappingLabel = label;
    content.learn = [safeThis, actionId] {
        if (safeThis != nullptr && safeThis->onMidiLearnRequested)
            safeThis->onMidiLearnRequested(actionId);
    };
    content.forget = [safeThis, actionId] {
        if (safeThis != nullptr && safeThis->onMidiForgetRequested)
            safeThis->onMidiForgetRequested(actionId);
    };
    if (onEditMidiAssignmentRequested) {
        content.editAssignment = [safeThis, actionId] {
            if (safeThis != nullptr && safeThis->onEditMidiAssignmentRequested)
                safeThis->onEditMidiAssignmentRequested(actionId);
        };
    }

    juce::PopupMenu menu;
    if (isMetronome) {
        menu.addItem("Metronome Options...", [safeThis, otherAnchor, usesOtherAnchor] {
            if (safeThis != nullptr && (!usesOtherAnchor || otherAnchor != nullptr))
                safeThis->openMetronomeOptions(otherAnchor);
        });
        if (onMidiLearnRequested)
            menu.addSeparator();
    }
    if (onMidiLearnRequested)
        synth::ui::midilearn::appendMidiLearnMenuItems(menu, content);
    synth::ui::asksynthy::appendControlItem(menu, content.targetName, "Transport");
    if (menu.getNumItems() == 0)
        return;
    showContextMenuHook_(menu);
}

TimelineTransportBar::MidiLearnState TimelineTransportBar::getMidiLearnState(const juce::String& actionId) const {
    MidiLearnState state;
    state.armed = actionId.isNotEmpty() && actionId == midiLearnArmedActionId_;
    state.armedSinceMs = midiLearnArmedSinceMs_;
    // The label as refreshMidiLearnBadges() last cached it: paint and the polls ask often, and the query builds a map.
    for (const auto& [glyph, badge] : midiLearnMappedBadges_)
        if (badge.mapped && actionIdForGlyph(glyph) == actionId)
            state.label = badge.label;
    return state;
}

// ============================================================================
// Armed state (the breathing outline)
// ============================================================================

void TimelineTransportBar::setMidiLearnArmedAction(const juce::String& actionId) {
    if (midiLearnArmedActionId_ == actionId)
        return;
    if (auto* was = glyphButtonForAction(midiLearnArmedActionId_))
        repaint(was->getBounds().expanded(2));
    midiLearnArmedActionId_ = actionId;
    midiLearnArmedSinceMs_ = juce::Time::getMillisecondCounterHiRes();
    if (auto* now = glyphButtonForAction(midiLearnArmedActionId_))
        repaint(now->getBounds().expanded(2));
}

// ============================================================================
// Test/inspection
// ============================================================================

void TimelineTransportBar::collectPickCandidates(std::vector<PickCandidate>& out) const {
    for (const GlyphButton* button : std::initializer_list<const GlyphButton*>{
             &playStopButton_, &recordButton_, &loopButton_, &punchButton_, &metronomeButton_, &tapButton_})
        if (button->isVisible()) // a folded button is not on screen to be picked
            out.push_back({const_cast<GlyphButton*>(button),
                           synth::midi::PickTarget::action(actionIdForGlyph(button->getGlyph()))});
}

juce::String TimelineTransportBar::findMidiLearnableActionForTest(const juce::Component* component) const {
    if (auto* button = dynamic_cast<const GlyphButton*>(component))
        return actionIdForGlyph(button->getGlyph());
    return {};
}

bool TimelineTransportBar::isMidiLearnBadgeMappedForTest(const juce::Component* component) const {
    auto* button = dynamic_cast<const GlyphButton*>(component);
    if (button == nullptr)
        return false;
    const auto found = midiLearnMappedBadges_.find(button->getGlyph());
    return found != midiLearnMappedBadges_.end() && found->second.mapped;
}

// ============================================================================
// Badges + armed outline (paint)
// ============================================================================

void TimelineTransportBar::setGlyphTooltip(juce::Button& button, const juce::String& baseTooltip) {
    auto* glyphButton = dynamic_cast<GlyphButton*>(&button);
    if (glyphButton == nullptr) {
        button.setTooltip(baseTooltip);
        return;
    }
    auto& state = midiLearnMappedBadges_[glyphButton->getGlyph()];
    state.baseTooltip = baseTooltip;
    button.setTooltip(synth::ui::midilearn::tooltipWithMidiMapping(baseTooltip, state.label));
}

void TimelineTransportBar::refreshMidiLearnBadges() {
    if (!onQueryMidiMappingsForActions)
        return;
    const auto mappings = onQueryMidiMappingsForActions();
    bool changed = false;
    for (auto glyph : {GlyphButton::Glyph::PlayStop, GlyphButton::Glyph::Record, GlyphButton::Glyph::Loop,
                       GlyphButton::Glyph::Punch, GlyphButton::Glyph::Metronome, GlyphButton::Glyph::Tap}) {
        const auto found = mappings.find(actionIdForGlyph(glyph));
        const bool mapped = found != mappings.end();
        const juce::String label = mapped ? found->second : juce::String();
        auto& cached = midiLearnMappedBadges_[glyph];
        if (cached.mapped == mapped && cached.label == label)
            continue;
        auto* button = glyphButtonForAction(actionIdForGlyph(glyph));
        if (!cached.mapped && mapped && button != nullptr && cached.baseTooltip.isEmpty())
            cached.baseTooltip = button->getTooltip(); // the text to go back to on Forget
        cached.mapped = mapped;
        cached.label = label;
        if (button != nullptr)
            button->setTooltip(synth::ui::midilearn::tooltipWithMidiMapping(cached.baseTooltip, label));
        changed = true;
    }
    if (changed)
        repaint();
}

// Called from updateFromTransport()'s existing 10 Hz poll -- see
// MixerColumnComponent::repaintArmedMidiLearnOutline's own comment for why this needs to exist at
// all (paintMidiLearnArmedOutline() recomputes alpha from wall time on every paint(), so nothing
// visibly breathes unless something keeps asking for a repaint while armed).
void TimelineTransportBar::repaintArmedMidiLearnOutline() {
    if (midiLearnArmedActionId_.isEmpty())
        return;
    if (auto* button = glyphButtonForAction(midiLearnArmedActionId_)) {
        repaint(button->getBounds().expanded(2));
        ++midiLearnArmedRepaintCount_;
    }
}

void TimelineTransportBar::paintMidiLearnOverlays(juce::Graphics& g) {
    const juce::Colour badgeColour = synth::theme::themeOf(*this).colors.midiMapped;
    const juce::Colour armedColour = synth::theme::themeOf(*this).colors.accent;

    for (const auto& [glyph, state] : midiLearnMappedBadges_) {
        if (!state.mapped)
            continue;
        if (auto* button = glyphButtonForAction(actionIdForGlyph(glyph)); button != nullptr && button->isVisible())
            synth::ui::midilearn::paintMidiMappedBadge(g, button->getBounds(), badgeColour);
    }

    if (midiLearnArmedActionId_.isEmpty())
        return;
    if (auto* button = glyphButtonForAction(midiLearnArmedActionId_); button != nullptr && button->isVisible())
        synth::ui::midilearn::paintMidiLearnArmedOutline(g, button->getBounds(), armedColour, midiLearnArmedSinceMs_);
}

} // namespace synth::ui
