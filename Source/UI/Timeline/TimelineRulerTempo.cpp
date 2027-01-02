// TimelineRulerComponent's tempo and time signature flags: the chip at each place where one changes, its menu, and the
// editor popover. The class is declared in TimelineRulerComponent.h.

#include "TimelineRulerComponent.h"

#include "Transport/BarSpan.h"
#include "Transport/TransportService.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Timeline/TempoChangeEditor.h"
#include "UI/Timeline/TimelineRulerChipKeys.h"
#include "UI/Timeline/TransportReadout.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// +1 when a ramp speeds up into `change`, -1 when it slows down, 0 for a jump or a meter-only change.
int rampSlope(const synth::TransportService& transport, const synth::TempoChange& change) {
    if (!change.ramp || change.bpm <= 0.0)
        return 0;
    const auto& map = transport.getTempoMap();
    const double from = map.segmentAtBeat(std::max(0.0, map.beatOf(change.position()) - 1e-6)).bpm;
    return change.bpm > from ? 1 : (change.bpm < from ? -1 : 0);
}
} // namespace

std::vector<TimelineRulerComponent::TempoChip> TimelineRulerComponent::buildTempoChips() const {
    return layoutFlagRow(false).tempo;
}

std::vector<TimelineRulerComponent::TempoChip> TimelineRulerComponent::drawnTempoChips() const {
    return layoutFlagRow(true).tempo;
}

std::optional<synth::TempoPosition> TimelineRulerComponent::tempoChipAt(juce::Point<float> pos) const {
    if (transport_ == nullptr)
        return std::nullopt;
    const auto& changes = transport_->getDocumentState().changes;
    const auto chips = drawnTempoChips();
    for (auto it = chips.rbegin(); it != chips.rend(); ++it)
        if (it->bounds.contains(pos) && changes.at(it->position) != nullptr) // a flag fading out takes no click
            return it->position;
    return std::nullopt;
}

std::map<synth::TempoPosition, juce::String> TimelineRulerComponent::currentChipTexts() const {
    std::map<synth::TempoPosition, juce::String> now;
    if (transport_ != nullptr) {
        const auto& changes = transport_->getDocumentState().changes;
        for (int i = 0; i < changes.count; ++i)
            now[changes.items[(size_t)i].position()] = tempoFlagText(changes.items[(size_t)i]);
    }
    return now;
}

std::map<synth::TempoPosition, int> TimelineRulerComponent::currentRampSlopes() const {
    std::map<synth::TempoPosition, int> ramps;
    if (transport_ != nullptr) {
        const auto& changes = transport_->getDocumentState().changes;
        for (int i = 0; i < changes.count; ++i)
            if (const int slope = rampSlope(*transport_, changes.items[(size_t)i]); slope != 0)
                ramps[changes.items[(size_t)i].position()] = slope;
    }
    return ramps;
}

void TimelineRulerComponent::adoptTempoChips() {
    chipsKnown_ = true;
    knownChips_ = currentChipTexts();
    rampSlopes_ = currentRampSlopes();
    leavingChips_.clear();
    fadingSlopes_.clear();
    flagTween_->clear(); // a loaded song's flags land where they rest
    flagResting_.clear();
    settleFlags();
    repaint();
}

// Fades in a chip that appeared and fades out one that went, so an edit or an undo never pops one.
void TimelineRulerComponent::syncTempoChips() {
    chipsKnown_ = true;
    auto now = currentChipTexts();
    for (const auto& [position, text] : now) {
        leavingChips_.erase(position);
        if (knownChips_.find(position) == knownChips_.end())
            chipFade_->retarget(position.packed(), chipFade_->drawnAt(position.packed(), kFlagGone), kFlagShown);
    }
    if (!chipFade_->isAnimating())
        leavingChips_.clear();
    for (const auto& [position, text] : knownChips_)
        if (now.find(position) == now.end()) {
            leavingChips_[position] = text;
            chipFade_->retarget(position.packed(), chipFade_->drawnAt(position.packed(), kFlagShown), kFlagGone);
        }
    knownChips_ = std::move(now);
    syncRampGlyphs();
    settleFlags();
    repaint();
}

// A ramp's dashed stem fades in when a change starts to ramp and out when it stops.
void TimelineRulerComponent::syncRampGlyphs() {
    auto ramps = currentRampSlopes();
    if (!chipFade_->isAnimating())
        fadingSlopes_.clear();
    for (const auto& [position, slope] : ramps)
        if (rampSlopes_.count(position) == 0) {
            const auto key = kRampStemKey + position.packed();
            fadingSlopes_.erase(position);
            chipFade_->retarget(key, chipFade_->drawnAt(key, kFlagGone), kFlagShown);
        }
    for (const auto& [position, slope] : rampSlopes_)
        if (ramps.count(position) == 0) {
            const auto key = kRampStemKey + position.packed();
            fadingSlopes_[position] = slope;
            chipFade_->retarget(key, chipFade_->drawnAt(key, kFlagShown), kFlagGone);
        }
    rampSlopes_ = std::move(ramps);
}

void TimelineRulerComponent::stepTempoChipFadesForTest(double ms) {
    chipFade_->forceAnimateForTest(true);
    chipFade_->stepForTest(ms);
}

void TimelineRulerComponent::setHoveredTempoChip(std::optional<synth::TempoPosition> position) {
    if (position == hoveredTempo_)
        return;
    const auto wash = [this](const std::optional<synth::TempoPosition>& flag, const TweenColour& to) {
        if (!flag)
            return;
        const auto key = kHoverKey + flag->packed();
        const auto& from = to.a > 0.0f ? kFlagGone : kFlagShown;
        chipFade_->retarget(key, chipFade_->drawnAt(key, from), to);
    };
    wash(hoveredTempo_, kFlagGone);
    wash(position, kFlagShown);
    hoveredTempo_ = position;
    applyHoverCursor();
    repaint();
}

bool TimelineRulerComponent::handleTempoMouseDown(const juce::MouseEvent& e) {
    pressedTempo_.reset();
    if (transport_ == nullptr || (e.mods.isCommandDown() && !e.mods.isPopupMenu()))
        return false;
    const auto chip = tempoChipAt(e.position);
    if (e.mods.isPopupMenu()) {
        const double beat = std::max(0.0, mapXToBeat((double)e.position.x));
        openTempoMenu(chip.value_or((int)transport_->getTempoMap().barAtBeat(beat)));
        return true;
    }
    pressedTempo_ = chip; // opens on release, so the popover never receives the rest of this click
    return chip.has_value();
}

void TimelineRulerComponent::openTempoMenu(synth::TempoPosition position) {
    // A menu needs a strip on screen: without one there is nowhere to put it, and it would hold the app modal.
    if (isShowing())
        buildRulerMenu(position).showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
}

juce::PopupMenu TimelineRulerComponent::buildRulerMenu(synth::TempoPosition position) {
    juce::Component::SafePointer<TimelineRulerComponent> safeThis(this);
    const bool exists = transport_->getDocumentState().changes.at(position) != nullptr;
    const auto& map = transport_->getTempoMap();
    const auto at = " at bar " + synth::bars::positionText(map, map.beatOf(position), true);
    juce::PopupMenu menu;
    menu.addItem((exists ? "Edit tempo change" : "Tempo or time signature change") + at + "...", [safeThis, position] {
        if (safeThis != nullptr)
            safeThis->openTempoEditor(position);
    });
    if (exists)
        synth::ui::addDestructiveItem(menu, "Delete tempo change" + at, [safeThis, position] {
            if (safeThis != nullptr)
                safeThis->removeTempoChange(position);
        });
    menu.addSectionHeader("Ruler shows");
    for (const auto mode : {TimeDisplayMode::Bars, TimeDisplayMode::Time, TimeDisplayMode::Both})
        menu.addItem(timeDisplayModeName(mode), true, mode == displayMode_, [safeThis, mode] {
            if (safeThis != nullptr && safeThis->onTimeDisplayModeChosen)
                safeThis->onTimeDisplayModeChosen(mode);
        });
    return menu;
}

void TimelineRulerComponent::removeTempoChange(synth::TempoPosition position) {
    if (transport_ == nullptr)
        return;
    auto changes = transport_->getDocumentState().changes;
    changes.remove(position);
    transport_->setTempoChanges(changes);
    syncTempoChips();
}

void TimelineRulerComponent::openTempoEditor(synth::TempoPosition position) {
    if (transport_ == nullptr)
        return;
    auto editor = std::make_unique<TempoChangeEditor>(*transport_, position);
    editor->onDone = [safeThis = juce::Component::SafePointer<TimelineRulerComponent>(this),
                      safeEditor = juce::Component::SafePointer<juce::Component>(editor.get())] {
        if (safeThis != nullptr)
            safeThis->syncTempoChips();
        if (safeEditor != nullptr)
            if (auto* box = safeEditor->findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
    };
    // Anchored on the change's own spot in the strip; one scrolled out of view points at the nearer edge.
    const int x = juce::jlimit(0, juce::jmax(0, getWidth() - 8),
                               (int)std::llround(mapBeatToX(transport_->getTempoMap().beatOf(position))));
    launchPopover(std::move(editor), localAreaToGlobal(juce::Rectangle<int>(x, 0, 8, getHeight())), this);
}

void TimelineRulerComponent::openTempoEditorAtPlayhead() {
    if (transport_ != nullptr)
        openTempoEditor((int)transport_->getTempoMap().barAtBeat(transport_->getDisplaySnapshot().ppq));
}

} // namespace synth::ui
