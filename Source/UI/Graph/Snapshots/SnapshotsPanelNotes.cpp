// SnapshotsPanelNotes.cpp -- the panel's last section, "Notes move the ring": the shape editor's per-note bar in rows,
// the height it gives the panel, why it is greyed, and which voices are held for the notes' dots on the map.
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "Mixer/ChannelFlows/UpstreamPitchSource.h"
#include "Modules/FilterModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "SnapshotListAdapter.h"
#include "SnapshotsCard.h"
#include "SnapshotsPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/PortPanel/NotePitchHooks.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"

namespace synth::ui {

namespace {
bool hasCableInto(const ConnectionIndex& cables, juce::AudioProcessorGraph::NodeID node, int channel) {
    for (const auto& cable : cables.into(node))
        if (cable.destination.channelIndex == channel)
            return true;
    return false;
}
} // namespace

void SnapshotsPanel::buildNotes() {
    adapter_->setPitchHooks(notePitchHooks(owner_.editor(), owner_.nodeId()));
    adapter_->heldVoices = [this] { return heldVoices_; };
    PerNoteBar::Look look;
    look.stacked = true;
    look.stackedWidth = kBodyWidth - 2 * kPad;
    look.mover = "ring";
    look.thing = "snapshot";
    look.module = owner_.title();
    look.glideKey = restoreGlideKey(owner_.module(), *params_[0]) + "/perNote";
    notes_ = std::make_unique<PerNoteBar>(*adapter_, std::move(look));
    notes_->setComponentID("snapshotsNotes");
    addChildComponent(*notes_);
    notesFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{notes_.get()});
    notesFade_->snapTo(false);
    notesFade_->onFrame = [this] { owner_.panelHeightMoved(); };
    notes_->onHeightChanged = [this] { owner_.panelHeightMoved(); };
}

int SnapshotsPanel::bodyHeight() const {
    if (notesFade_ == nullptr)
        return kBodyHeight;
    const float shown =
        prefersReducedMotion() ? (notesFade_->isShown() ? 1.0f : 0.0f) : easeInOutCubic(notesFade_->progress());
    return kBodyHeight + juce::roundToInt(shown * ((float)kNotesGap + notes_->getStackedHeight()));
}

/** One plain line, or empty when each note can have its own snapshot. */
juce::String SnapshotsPanel::whyNotesShareTheRing() const {
    if (!adapter_->hasPerNote())
        return "This module plays all notes together.";
    if (const auto* filter = dynamic_cast<const FilterModule*>(&owner_.module());
        filter != nullptr && filter->getCurrentFilterType() == FilterModule::kCustomTypeIndex)
        return "The Custom type has its own per-note settings, in its shape editor.";
    if (!owner_.snapshots().canPlayPerNote())
        return "Turn Poly on so each note can have its own snapshot.";
    return {};
}

void SnapshotsPanel::syncNotes(bool animate) {
    const bool blending = owner_.snapshots().isBlending();
    const bool opening = !notesFade_->isShown();
    if (blending) {
        notesBlocked_ = whyNotesShareTheRing();
        notes_->setBlocked(notesBlocked_);
        notes_->refresh(adapter_->getShapes(), notesWatch_.take(adapter_->isRestoring(), adapter_->restoreSerial()));
        if (opening)
            notes_->landRows();
    }
    if (animate)
        notesFade_->setShown(blending);
    else
        notesFade_->snapTo(blending);
    owner_.panelHeightMoved();
}

/** A module with no Gate and no audio to hear (a Noise) keeps a note's pitch after the note, so its dots ask the
    keyboard at the other end of the Pitch cable which voices are still held. */
void SnapshotsPanel::syncHeldVoices() {
    heldVoices_.reset();
    const auto ports = snapshotVoicePortsFor(owner_.module().getModuleType());
    if (!owner_.snapshots().isBlending() || !ports || ports->audio >= 0 ||
        owner_.snapshots().perNote().mode == MorphPerNote::Mode::Off)
        return;
    const auto& graph = owner_.editor().getAudioEngine().getGraph();
    const ConnectionIndex cables(graph);
    if (ports->gate < 0 || !hasCableInto(cables, owner_.nodeId(), ports->gate))
        heldVoices_ = heldVoicesAt(cables, graph, owner_.nodeId());
}

} // namespace synth::ui
