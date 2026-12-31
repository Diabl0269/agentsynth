// SnapshotsPanelNotes.cpp -- the panel's last section, "Notes move the ring": the shape editor's per-note bar in rows,
// the height it gives the panel, and why it is greyed. Also the line above it,
// how many of a plugin's settings the ring leaves alone.
#include "Modules/FilterModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/HostedSnapshots.h"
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

void SnapshotsPanel::buildNotes() {
    adapter_->setPitchHooks(notePitchHooks(owner_.editor(), owner_.nodeId()));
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

namespace {
float shareShown(const FadeVisibility& fade) {
    return prefersReducedMotion() ? (fade.isShown() ? 1.0f : 0.0f) : easeInOutCubic(fade.progress());
}
} // namespace

int SnapshotsPanel::leftOutHeight() const { return juce::roundToInt(shareShown(leftOutFade_) * (float)kLeftOutHeight); }

int SnapshotsPanel::bodyHeight() const {
    if (notesFade_ == nullptr)
        return kBodyHeight;
    return kBodyHeight + leftOutHeight() +
           juce::roundToInt(shareShown(*notesFade_) * ((float)kNotesGap + notes_->getStackedHeight()));
}

/** One plain line while some of a plugin's settings found no room among those the ring moves. */
void SnapshotsPanel::syncLeftOut(bool animate) {
    const auto* hosted = owner_.snapshots().hosted();
    seenLeftOut_ = hosted != nullptr ? hosted->numLeftOut() : 0;
    const bool shown = seenLeftOut_ > 0 && owner_.snapshots().isBlending();
    if (shown) { // on its way out it keeps its words
        leftOut_.setText(juce::String(seenLeftOut_) + (seenLeftOut_ == 1 ? " setting does" : " settings do") +
                             " not move with the ring",
                         juce::dontSendNotification);
        leftOut_.setTooltip("The ring moves at most " + juce::String(HostedSnapshots::kMaxDriven) +
                            " of a plugin's settings. The rest stay where the plugin has them.");
    }
    if (animate)
        leftOutFade_.setShown(shown);
    else
        leftOutFade_.snapTo(shown);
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

} // namespace synth::ui
