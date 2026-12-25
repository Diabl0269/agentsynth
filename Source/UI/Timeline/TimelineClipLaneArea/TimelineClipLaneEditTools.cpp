// TimelineClipLaneEditTools.cpp
//
// Edit tools: the active tool, its cursor, its gestures (drag/glue/draw/split) and their
// previews, clip renaming, and the clip context menu. TimelineClipLaneArea is declared in
// TimelineClipLaneArea.h; sibling TimelineClipLane*.cpp files in this directory hold the
// rest of the class.

#include "ClipRenderDrop.h"
#include "Timeline/TimelineDoc/SectionVariationLetter.h"
#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneProcess.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Timeline/SectionLimitHint.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/ClipKey.h"
#include "Timeline/FitClipsToKey.h"
#include "Timeline/FitToKey.h"
#include "Transport/TransportService.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/ClipSplitAtPlayhead.h"
#include "UI/Timeline/EdgeScrollTimer.h"
#include "UI/Timeline/SectionCapMessages.h"
#include "UI/Timeline/ToolCursors.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Half-width of the Split tool's preview line's repaint region. The stroke itself is 1 px; the
// margin is what keeps an antialiased line from leaving a fringe outside the repainted column.
constexpr int kSplitPreviewMarginPx = 2;

// The icon each tool's cursor is rendered from — the SAME already-tinted Drawable the tool
// strip's button paints, which is what keeps cursor and button in sync across themes (see
// synth::ui::makeToolCursor).
synth::theme::Icon iconForTool(synth::ui::EditTool tool) noexcept {
    using synth::theme::Icon;
    switch (tool) {
    case synth::ui::EditTool::Select:
        return Icon::ToolSelect;
    case synth::ui::EditTool::Range:
        return Icon::ToolRange;
    case synth::ui::EditTool::Split:
        return Icon::ToolSplit;
    case synth::ui::EditTool::Glue:
        return Icon::ToolGlue;
    case synth::ui::EditTool::Erase:
        return Icon::ToolErase;
    case synth::ui::EditTool::Mute:
        return Icon::ToolMute;
    case synth::ui::EditTool::Draw:
        return Icon::ToolDraw;
    }
    return Icon::ToolSelect;
}
} // namespace

//==============================================================================
// Edit tools: the active tool, its cursor, its gestures and its previews.
//==============================================================================

// EditTool::Select is the tool this component grew up with and keeps ALL of its behaviour:
// click/shift-click select, drag-move (cross-track and Alt-copy capable), edge trims with their
// resize cursors, marquee, and both double-click authoring gestures. Range drags a time span (see
// TimelineClipLaneRange.cpp). The other five are
// deliberately click-only — a drag with Split/Glue/Erase/Mute held would be a second,
// undiscoverable gesture on a tool whose whole point is that one click does one thing — with Draw
// the single exception (its drag IS the clip's length).
void TimelineClipLaneArea::setActiveTool(EditTool tool) {
    if (activeTool_ == tool)
        return;
    activeTool_ = tool;

    // A gesture in flight has no meaning under the new tool — cancel it (nothing is committed,
    // because every commit happens on mouseUp) rather than letting the next release apply the old
    // tool's action.
    dragMode_ = DragMode::None;
    dragClips_.clear();
    previewDeltaBeats_ = 0.0;
    previewRowDelta_ = 0;
    copyDrag_ = false;
    copyGhostFade_->snapTo(false);
    renderDrop_->end();
    pendingEmptyClick_ = false;
    marqueeRect_ = {};
    clearToolPreviews();
    // A range belongs to the Range tool (see TimelineClipLaneRange.cpp): leaving the tool drops it,
    // so Copy/Cut/Delete under any other tool can only ever mean the clip selection.
    if (tool != EditTool::Range)
        clearRange();
    edgeScroll_->stop(); // the auto-scroll timer's drag just got cancelled too
    limitHint_->hide();

    applyToolCursor();
    repaint();
}

void TimelineClipLaneArea::rebuildToolCursors() {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    for (auto tool : kAllEditTools) {
        // getIcon returns nullptr in a headless build (no asset library linked in);
        // makeToolCursor is documented to fall back to a stock cursor for exactly that case.
        std::unique_ptr<juce::Drawable> icon = lf != nullptr ? lf->getIcon(iconForTool(tool)) : nullptr;
        toolCursors_[(std::size_t)tool] = makeToolCursor(tool, icon.get());
    }
    toolCursorsBuilt_ = true;
}

void TimelineClipLaneArea::applyToolCursor() {
    if (activeTool_ == EditTool::Select) {
        // The pointer's cursor is owned by mouseMove (edge zones show a resize cursor); resetting
        // it here just clears whatever tool cursor was showing.
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    if (!toolCursorsBuilt_)
        rebuildToolCursors();
    setMouseCursor(toolCursors_[(std::size_t)activeTool_]);
}

void TimelineClipLaneArea::updateMoveCursor() {
    if (dragMode_ != DragMode::Move)
        return;
    if (renderDrop_->active()) // a render adds a clip and keeps the dragged ones, so it reads as a copy
        showDragCursor(*this, renderDrop_->state() == ClipRenderDrop::State::Render);
    else if (std::abs(previewDeltaBeats_) > 1e-9 || previewRowDelta_ != 0 || getMouseCursor() == dragCopyCursor())
        showDragCursor(*this, copyDrag_);
}

// Split/Glue/Erase/Mute act immediately on press (a DAW's tool click is expected to land under
// the finger, not on release). They all route straight into applyClipContextChoice — the tool and
// the menu item are literally the same code path, which is what keeps "the tools are an
// accelerator for the menu, not a second set of capabilities" true rather than aspirational (and
// gives each one the same single recordTimelineChange, wrapped unconditionally: a refused
// mutation makes the lambda a no-op and AppUndoManager pushes nothing for one).
void TimelineClipLaneArea::handleToolMouseDown(const juce::MouseEvent& e) {
    if (activeTool_ == EditTool::Draw) {
        beginDrawGesture(e);
        return;
    }

    // The other four act on a clip and only on a clip: a click on empty lane space with Split or
    // Erase held does nothing at all (it must not fall through to selection either — that would
    // make an "erase" click look like it selected something).
    auto hit = hitTestClip(e.getPosition());
    if (!hit)
        return;

    const double pointerBeat = viewState_.xToBeat((double)e.getPosition().x);
    switch (activeTool_) {
    case EditTool::Split:
        applyClipContextChoice(hit->id, ClipContextChoice::SplitAtPointer, pointerBeat);
        break;
    case EditTool::Glue:
        applyClipContextChoice(hit->id, ClipContextChoice::GlueWithNext, 0.0);
        break;
    case EditTool::Erase:
        applyClipContextChoice(hit->id, ClipContextChoice::Delete, 0.0);
        break;
    case EditTool::Mute:
        applyClipContextChoice(hit->id, ClipContextChoice::ToggleMute, 0.0);
        break;
    case EditTool::Select:
    case EditTool::Range: // mouseDown routes Range to beginRangeGesture before reaching here
    case EditTool::Draw:
        break; // handled above / never reached
    }
}

// The clip on the SAME track with the smallest startBeat at or after `id`'s end.
// TimelineDoc::joinClips treats a gap as legal (it becomes silence) and rejects an overlap, so
// "the next clip that does not overlap" is exactly the set of legal targets — picking the abutting
// clip only would make the tool silently inert on the very arrangement (clips with gaps) where
// gluing is most useful.
synth::ClipId TimelineClipLaneArea::findGlueTarget(synth::ClipId id) const {
    if (doc_ == nullptr)
        return {};
    const auto* clip = doc_->getClip(id);
    const auto* track = doc_->getTrackForClip(id);
    if (clip == nullptr || track == nullptr)
        return {};

    const double end = clip->startBeat + clip->lengthBeats;
    synth::ClipId best;
    double bestStart = 0.0;
    for (const auto& candidate : track->clips) {
        if (candidate.id == id || candidate.startBeat < end - 1e-9)
            continue; // itself, anything before it, and anything overlapping it (joinClips refuses)
        if (!best.isValid() || candidate.startBeat < bestStart) {
            best = candidate.id;
            bestStart = candidate.startBeat;
        }
    }
    return best;
}

//---- Draw ---------------------------------------------------------------------

void TimelineClipLaneArea::beginDrawGesture(const juce::MouseEvent& e) {
    if (doc_ == nullptr)
        return;
    const auto row = trackIndexAt(e.getPosition());
    if (!row)
        return;

    const auto& track = doc_->getTracks()[(std::size_t)*row];
    if (TrackFreezeUi::refuseEdit(freezeUi_, *doc_, track.id))
        return;
    if (track.kind != synth::TrackKind::Midi)
        return; // an audio row's content is an imported asset and an automation row's is
                // breakpoints — neither is something a pencil can draw

    dragMode_ = DragMode::Draw;
    drawTrack_ = track.id;
    drawRow_ = *row;
    drawAnchorBeat_ = floorSnappedBeatAt(viewState_.xToBeat((double)e.getPosition().x));
    drawEndBeat_ = drawAnchorBeat_;
    drawDragged_ = false;
}

void TimelineClipLaneArea::updateDrawGesture(const juce::MouseEvent& e) {
    // The end is snapped UP so a drag that has entered a cell always includes the whole cell, and
    // floored at one division so the smallest possible drag still makes a usable clip.
    const double raw = viewState_.xToBeat((double)e.getPosition().x);
    const double end = std::max(ceilSnappedBeatAt(raw), drawAnchorBeat_ + minDrawLengthBeats());
    lastDragPointer_ = e.getPosition();
    if (drawDragged_ && std::abs(end - drawEndBeat_) < 1e-9) {
        refreshLimitHint(); // same cell: the ghost is already correct, only the hint follows the pointer
        return;
    }

    const auto before = getDrawGhostRectForTest();
    drawEndBeat_ = end;
    drawDragged_ = true;
    requestToolPreviewRepaint(before.getUnion(getDrawGhostRectForTest()));
    refreshLimitHint();
}

void TimelineClipLaneArea::cancelDrawGesture() {
    const auto ghost = getDrawGhostRectForTest();
    drawDragged_ = false;
    drawRow_ = -1;
    drawTrack_ = {};
    if (!ghost.isEmpty())
        requestToolPreviewRepaint(ghost);
}

void TimelineClipLaneArea::commitDrawGesture() {
    const auto ghost = getDrawGhostRectForTest();
    const bool dragged = drawDragged_ && drawEndBeat_ > drawAnchorBeat_ + 1e-9;
    const auto track = drawTrack_;
    const double anchor = drawAnchorBeat_;
    const double length =
        doc_ != nullptr ? doc_->capToPlacementEnd(anchor, drawEndBeat_) - anchor : drawEndBeat_ - drawAnchorBeat_;

    dragMode_ = DragMode::None;
    drawDragged_ = false;
    drawRow_ = -1;
    drawTrack_ = {};
    if (!ghost.isEmpty())
        requestToolPreviewRepaint(ghost);

    if (doc_ == nullptr || !track.isValid())
        return;

    if (!dragged) {
        // A pencil CLICK is the same authoring gesture the empty-lane double-click already
        // performs — one bar, selected, straight into the note editor.
        createMidiClipAt(track, anchor);
        return;
    }

    const auto* trackPtr = doc_->getTrack(track);
    if (trackPtr == nullptr)
        return;
    const juce::String name = "Clip " + juce::String((int)trackPtr->clips.size() + 1);

    synth::ClipId newId;
    auto mutate = [this, track, anchor, length, name, &newId] { newId = doc_->addClip(track, anchor, length, name); };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();

    if (!newId.isValid())
        return; // rejected (the track is at kMaxClipsPerTrack)
    selection_.setSelection({newId});
    repaint();
}

//---- Previews -----------------------------------------------------------------

// Mirrors PianoRollComponent::requestRepaintStrip / TimelinePlayheadOverlay::requestRepaintStrip
// exactly — a test subclasses this and counts. Every repaint a preview costs goes through it and
// nowhere else, and it is only ever reached when the previewed STATE changed (a new snapped beat,
// a new hovered clip, a new ghost rect): pointer movement inside one snap cell repaints nothing.
void TimelineClipLaneArea::requestToolPreviewRepaint(juce::Rectangle<int> region) { repaint(region); }

// A few pixels wide (kSplitPreviewMarginPx either side) so the repaint region covers the stroke
// rather than a zero-width column.
juce::Rectangle<int> TimelineClipLaneArea::splitPreviewBounds(synth::ClipId clip, double beat) const {
    const auto rect = getClipRect(clip);
    if (rect.isEmpty())
        return {};
    const int x = (int)std::llround(viewState_.beatToX(beat));
    return {x - kSplitPreviewMarginPx, rect.getY(), 2 * kSplitPreviewMarginPx + 1, rect.getHeight()};
}

void TimelineClipLaneArea::updateSplitPreview(juce::Point<int> pos) {
    synth::ClipId clip;
    double beat = 0.0;
    if (doc_ != nullptr) {
        if (auto hit = hitTestClip(pos)) {
            if (const auto* c = doc_->getClip(hit->id)) {
                const double snapped = snappedBeatAt(viewState_.xToBeat((double)pos.x));
                // Only a split point strictly inside the clip is previewed — the same test
                // applyClipContextChoice performs before it splits, so the line is never drawn
                // where a click would do nothing.
                if (snapped > c->startBeat && snapped < c->startBeat + c->lengthBeats) {
                    clip = hit->id;
                    beat = snapped;
                }
            }
        }
    }

    if (clip == splitPreviewClip_ && (!clip.isValid() || std::abs(beat - splitPreviewBeat_) < 1e-9))
        return; // THE gate: pointer movement inside one snap cell repaints nothing

    const auto before =
        splitPreviewClip_.isValid() ? splitPreviewBounds(splitPreviewClip_, splitPreviewBeat_) : juce::Rectangle<int>();
    splitPreviewClip_ = clip;
    splitPreviewBeat_ = beat;
    const auto after = clip.isValid() ? splitPreviewBounds(clip, beat) : juce::Rectangle<int>();
    // ONE repaint per change, over the union — so "moved to the next beat" costs exactly one.
    requestToolPreviewRepaint(before.isEmpty() ? after : (after.isEmpty() ? before : before.getUnion(after)));
}

void TimelineClipLaneArea::clearToolPreviews() {
    if (!splitPreviewClip_.isValid())
        return;
    const auto before = splitPreviewBounds(splitPreviewClip_, splitPreviewBeat_);
    splitPreviewClip_ = {};
    splitPreviewBeat_ = 0.0;
    if (!before.isEmpty())
        requestToolPreviewRepaint(before);
}

std::optional<TimelineClipLaneArea::SplitPreview> TimelineClipLaneArea::getSplitPreviewForTest() const {
    if (!splitPreviewClip_.isValid())
        return std::nullopt;
    return SplitPreview{splitPreviewClip_, splitPreviewBeat_};
}

juce::Rectangle<int> TimelineClipLaneArea::getDrawGhostRectForTest() const {
    if (dragMode_ != DragMode::Draw || !drawDragged_ || drawRow_ < 0)
        return {};
    return computeClipRect(viewState_, getRowLayout(), drawRow_, drawAnchorBeat_, drawEndBeat_ - drawAnchorBeat_);
}

//---- Inline rename ------------------------------------------------------------

// The headless seam for the inline rename editor's commit (a live juce::TextEditor is no more
// testable than a juce::PopupMenu). setClipName TRIMS as well as rejecting a blank name — that
// rejection is the whole reason this is a doc call rather than a local string assignment.
void TimelineClipLaneArea::renameClip(synth::ClipId id, const juce::String& newName) {
    if (doc_ == nullptr || TrackFreezeUi::refuseClipEdit(freezeUi_, *doc_, id))
        return;
    auto mutate = [this, id, newName] { doc_->setClipName(id, newName); };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    repaint();
}

void TimelineClipLaneArea::beginRenameClip(synth::ClipId id) {
    if (doc_ == nullptr || TrackFreezeUi::refuseClipEdit(freezeUi_, *doc_, id))
        return;

    // FIRST: any previous rename commits before a new one opens — and it may mutate the doc, so
    // nothing may hold a Clip pointer across it.
    finishRename(true);

    const auto* clip = doc_->getClip(id);
    if (clip == nullptr)
        return;
    const auto rect = getClipRect(id);
    if (rect.isEmpty())
        return;

    renamingClip_ = id;
    renameEditor_ = std::make_unique<juce::TextEditor>("clipRenameEditor");
    renameEditor_->setComponentID("timelineClipRenameEditor");
    renameEditor_->setMultiLine(false);
    renameEditor_->setReturnKeyStartsNewLine(false);
    renameEditor_->setText(clip->name, juce::dontSendNotification);
    renameEditor_->setBounds(rect.reduced(2).withHeight(std::min(20, std::max(12, rect.getHeight() - 4))));
    renameEditor_->onReturnKey = [this] { finishRename(true); };
    renameEditor_->onEscapeKey = [this] { finishRename(false); };
    // Clicking away is a commit, not a cancel — the same reading every in-place rename in this app
    // (and every DAW) has. Escape is the cancel.
    renameEditor_->onFocusLost = [this] { finishRename(true); };
    addAndMakeVisible(*renameEditor_);
    renameEditor_->selectAll();
    renameEditor_->grabKeyboardFocus();
}

void TimelineClipLaneArea::finishRename(bool commit) {
    if (renameEditor_ == nullptr)
        return;
    // Detach FIRST: deleting the editor takes focus away from it, which fires onFocusLost, which
    // re-enters here — and finds a null editor, so it stops.
    auto editor = std::move(renameEditor_);
    const auto id = renamingClip_;
    renamingClip_ = {};
    const juce::String text = editor->getText();
    editor.reset();

    if (commit)
        renameClip(id, text); // setClipName rejects a blank name, keeping the old one
}

//==============================================================================
// Protected virtual for the display-less-runner reason spelled out on
// TimelineRulerComponent::openMarkerContextMenu: a real menu window has no display to be
// positioned against on the Linux CI job, and JUCE dereferences the null it gets back. No test
// reaches this today — the one right-click in the suite lands on empty lane space, which returns
// before any menu is built, and every menu OUTCOME is driven through applyClipContextChoice
// instead — but a test that right-clicked an actual clip would SIGSEGV there while passing
// locally.
void TimelineClipLaneArea::showClipContextMenu(synth::ClipId id, juce::Point<int> localPos) {
    auto menu = buildClipContextMenu(id, localPos);
    if (menu.getNumItems() == 0)
        return;
    const auto options = synth::ui::contextMenuOptions(keyboardMenuAnchor_);
    menu.showMenuAsync(options);
}

std::vector<synth::ClipId> TimelineClipLaneArea::clipsForMenuAction(synth::ClipId clicked) const {
    auto ids = selection_.getSelected();
    if (ids.size() < 2 || std::find(ids.begin(), ids.end(), clicked) == ids.end())
        return {clicked};
    return ids;
}

std::optional<synth::MusicalScale> TimelineClipLaneArea::resolvedKeyFor(const synth::Clip& clip) const {
    const auto songKey = transport_ != nullptr ? transport_->getDocumentState().songKey : std::nullopt;
    return synth::resolveClipKey(clip, songKey).key;
}

// The menu itself, apart from showing it, so a test can walk the real items (and run their actions)
// without the display a shown menu needs.
juce::PopupMenu TimelineClipLaneArea::buildClipContextMenu(synth::ClipId id, juce::Point<int> localPos) {
    if (doc_ == nullptr)
        return {};
    const auto* clip = doc_->getClip(id);
    if (clip == nullptr)
        return {};
    if (TrackFreezeUi::isClipFrozenForUi(*doc_, id))
        return TrackFreezeUi::buildFrozenClipMenu(freezeUi_, *doc_, doc_->getTrackForClip(id)->id);

    const double pointerBeat = viewState_.xToBeat((double)localPos.x);
    const double snappedPointer = snappedBeatAt(pointerBeat);
    const bool strictlyInside =
        snappedPointer > clip->startBeat && snappedPointer < clip->startBeat + clip->lengthBeats;

    juce::PopupMenu menu;
    juce::PopupMenu::Item split("Split at pointer");
    split.setEnabled(strictlyInside);
    split.action = [this, id, pointerBeat] {
        applyClipContextChoice(id, ClipContextChoice::SplitAtPointer, pointerBeat);
    };
    menu.addItem(split);

    // The same cut at the playhead (Opt+X): the clicked clip, or the whole selection when it is one of several.
    // Greyed, not hidden, unless the playhead is strictly inside one of them.
    const auto playheadBeat = transport_ != nullptr ? transport_->getPositionSnapshot().ppq : -1.0;
    const auto playheadTargets = clipsForMenuAction(id);
    juce::PopupMenu::Item splitAtPlayhead("Split at playhead");
    splitAtPlayhead.setEnabled(!splitatplayhead::targetsAt(*doc_, playheadTargets, playheadBeat).empty());
    splitAtPlayhead.shortcutKeyDescription =
        shortcutHintFor(shortcuts_, "timelineSplitAtPlayhead", juce::KeyPress('x', juce::ModifierKeys::altModifier, 0));
    splitAtPlayhead.action = [this, playheadTargets, playheadBeat] {
        if (doc_ != nullptr)
            splitatplayhead::splitAt(*doc_, playheadTargets, playheadBeat, secondsPerBeat(), undoManager_, freezeUi_);
    };
    menu.addItem(splitAtPlayhead);

    // "Glue with next" is offered whenever a legal join target exists (see findGlueTarget) and
    // greyed out otherwise, rather than hidden — a menu whose items move around is harder to
    // learn than one whose items grey out.
    juce::PopupMenu::Item glue("Glue with next");
    const auto glueTarget = findGlueTarget(id);
    glue.setEnabled(glueTarget.isValid());
    glue.action = [this, id] { applyClipContextChoice(id, ClipContextChoice::GlueWithNext, 0.0); };
    menu.addItem(glue);

    menu.addItem("Duplicate", [this, id] { applyClipContextChoice(id, ClipContextChoice::Duplicate, 0.0); });
    // Greyed for an audio clip (only MIDI clips link). "Make unique" shows only on a linked clip.
    juce::PopupMenu::Item linkedDup("Duplicate linked");
    linkedDup.setEnabled(clip->assetRef.isEmpty());
    const juce::KeyPress linkedKey('d', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    const auto boundKey = shortcuts_ != nullptr ? shortcuts_->getBinding("timelineClipDuplicateLinked") : linkedKey;
    if (boundKey.isValid())
        linkedDup.shortcutKeyDescription = boundKey.getTextDescriptionWithIcons();
    linkedDup.action = [this, id] { applyClipContextChoice(id, ClipContextChoice::DuplicateLinked, 0.0); };
    menu.addItem(linkedDup);
    if (doc_->countLinkedClips(id) > 0)
        menu.addItem("Make unique", [this, id] { applyClipContextChoice(id, ClipContextChoice::MakeUnique, 0.0); });
    if (doc_->placementForClip(id) != nullptr)
        menu.addItem("New variation of this part",
                     [this, id] { applyClipContextChoice(id, ClipContextChoice::NewVariationOfPart, 0.0); });
    // Greyed, not hidden, unless the clip is a MIDI clip with notes and a key (its own or the song's) to fit to.
    juce::PopupMenu::Item fitToKey("Fit to key");
    fitToKey.setEnabled(clip->assetRef.isEmpty() && !clip->notes.empty() && resolvedKeyFor(*clip).has_value());
    fitToKey.action = [this, id] { applyClipContextChoice(id, ClipContextChoice::FitToKey, 0.0); };
    menu.addItem(fitToKey);
    // Beside it when the right-clicked clip is one of several selected: each clip fits to its own key. Greyed unless
    // one of them is a MIDI clip with notes and a key; audio clips and clips with no key are left alone.
    const auto selected = clipsForMenuAction(id);
    if (selected.size() > 1) {
        const bool anyFittable = std::any_of(selected.begin(), selected.end(), [this](synth::ClipId clipId) {
            const auto* c = doc_->getClip(clipId);
            return c != nullptr && c->assetRef.isEmpty() && !c->notes.empty() && resolvedKeyFor(*c).has_value();
        });
        juce::PopupMenu::Item fitAll("Fit all clips to key");
        fitAll.setEnabled(anyFittable);
        fitAll.action = [this, id] { applyClipContextChoice(id, ClipContextChoice::FitSelectionToKey, 0.0); };
        menu.addItem(fitAll);
    }
    // One toggling item rather than two, labelled for what the click will DO.
    menu.addItem(clip->muted ? "Unmute" : "Mute",
                 [this, id] { applyClipContextChoice(id, ClipContextChoice::ToggleMute, 0.0); });
    // Not a ClipContextChoice: renaming opens an editor rather than mutating, so the headless
    // seam is renameClip() and the enum case is inert (see ClipContextChoice's own comment).
    menu.addItem("Rename...", [this, id] { beginRenameClip(id); });
    menu.addItem("Delete", [this, id] { applyClipContextChoice(id, ClipContextChoice::Delete, 0.0); });

    // Offered for any audio clip (non-empty assetRef) regardless of whether the asset
    // currently resolves — relinking a PRESENT asset (pointing it at a different file) is just as
    // legitimate as fixing a missing one. A callback rather than a ClipContextChoice: relinking
    // needs a host FileChooser + AssetManager import, neither of which this class has, so unlike
    // Split/Duplicate/Delete this is a callback: the production path is MainComponent opening an
    // async FileChooser and then calling its own relinkClipAsset(); the headless path is
    // MainComponent::relinkClipAssetForTest(), which never goes through this callback (or a menu)
    // at all.
    if (clip->assetRef.isNotEmpty() && onRelinkAudioRequested) {
        menu.addSeparator();
        menu.addItem("Relink audio...", [this, id] { onRelinkAudioRequested(id); });
    }
    if (clip->assetRef.isNotEmpty() && onConvertToMelodyRequested) {
        menu.addItem("Convert to melody (as sung)", [this, id] { onConvertToMelodyRequested(id, false); });
        menu.addItem("Convert to melody (snap to key and grid)", [this, id] { onConvertToMelodyRequested(id, true); });
    }
    if (clip->assetRef.isNotEmpty())
        process_->addMenuItems(menu, id);
    if (clip->assetRef.isNotEmpty() && onMakeSoundRequested) {
        juce::PopupMenu::Item makeSound("Make a sound");
        const auto bound = shortcuts_ != nullptr ? shortcuts_->getBinding("timelineMakeSound") : juce::KeyPress();
        if (bound.isValid())
            makeSound.shortcutKeyDescription = bound.getTextDescriptionWithIcons();
        makeSound.action = [this, id] { onMakeSoundRequested(id, localAreaToGlobal(getClipRect(id))); };
        menu.addItem(makeSound);
    }
    addRenderToAudioItem(menu, renderSpansForClips(id));
    synth::ui::asksynthy::appendItem(menu, synth::selectionctx::Kind::clips, [this, id] {
        if (!selection_.contains(id)) // a clip that is one of several selected keeps the whole selection
            selection_.setSelection({id});
    });
    return menu;
}

bool TimelineClipLaneArea::showContextMenuForKeyboardFocus() {
    if (selection_.isEmpty())
        return false;
    const auto id = selection_.getSelected().front();
    const auto rect = getClipRect(id);
    if (rect.isEmpty())
        return false;
    // The pointer position is the clip's middle, so "Split at pointer" is offered the way a click there would.
    keyboardMenuAnchor_ = localAreaToGlobal(rect);
    showClipContextMenu(id, rect.getCentre());
    keyboardMenuAnchor_.reset();
    return true;
}

void TimelineClipLaneArea::applyClipContextChoice(synth::ClipId id, ClipContextChoice choice, double pointerBeat) {
    if (doc_ == nullptr || TrackFreezeUi::refuseClipEdit(freezeUi_, *doc_, id))
        return; // the tools and the menu share this: a frozen track's clips take none of them

    switch (choice) {
    // The split case snaps `pointerBeat` internally against the current view-state snap +
    // beatsPerBar, exactly like showClipContextMenu()'s own enablement check, so a test driving
    // this directly observes the same snapping the real right-click menu would.
    case ClipContextChoice::SplitAtPointer: {
        const auto* clip = doc_->getClip(id);
        if (clip == nullptr)
            return;
        const double snappedPointer = snappedBeatAt(pointerBeat);
        const double atBeat = snappedPointer - clip->startBeat; // clip-relative, per splitClip's contract
        if (!(atBeat > 0.0 && atBeat < clip->lengthBeats))
            return; // must land strictly inside

        auto mutate = [this, id, atBeat] { doc_->splitClipAtTempo(id, atBeat, secondsPerBeat()); };
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        break;
    }
    case ClipContextChoice::Duplicate: {
        synth::ClipId newId;
        bool trimmed = false;
        auto mutate = [this, id, &newId, &trimmed] {
            newId = doc_->duplicateClip(id);
            trimmed = newId.isValid() && doc_->capClipToPlacement(newId);
        };
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        if (trimmed && onClipCappedBySection)
            onClipCappedBySection(kClipEndTrimmedBySectionToast);
        if (newId.isValid())
            selection_.setSelection({newId});
        break;
    }
    case ClipContextChoice::DuplicateLinked: {
        synth::ClipId newId;
        auto mutate = [this, id, &newId] { newId = doc_->duplicateClipLinked(id); };
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        if (newId.isValid())
            selection_.setSelection({newId});
        break;
    }
    case ClipContextChoice::MakeUnique: {
        auto mutate = [this, id] { doc_->makeClipUnique(id); };
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        break;
    }
    case ClipContextChoice::NewVariationOfPart:
        addVariationOfPart(id);
        break;
    case ClipContextChoice::Delete: {
        auto mutate = [this, id] { doc_->removeClip(id); };
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        // The id cannot stay selected: a later batched move or Delete would name a freed clip.
        // (TimelinePanelComponent's refreshFromDoc prunes it too; this keeps a lane area driven
        // without a panel — every test, and the Erase tool — equally correct.)
        selection_.remove(id);
        break;
    }
    case ClipContextChoice::ToggleMute: {
        const auto* clip = doc_->getClip(id);
        if (clip == nullptr)
            return;
        const bool muted = !clip->muted;
        auto mutate = [this, id, muted] { doc_->setClipMuted(id, muted); };
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        break;
    }
    case ClipContextChoice::GlueWithNext: {
        const auto target = findGlueTarget(id);
        if (!target.isValid())
            return; // nothing after this clip: no mutation, and therefore no undo entry

        auto mutate = [this, id, target] { doc_->joinClips(id, target); };
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        // `target` was absorbed into `id` — the survivor keeps its own id, so only the swallowed
        // one has to leave the selection.
        selection_.remove(target);
        break;
    }
    case ClipContextChoice::FitToKey: {
        const auto* clip = doc_->getClip(id);
        if (clip == nullptr || clip->assetRef.isNotEmpty())
            return;
        const auto key = resolvedKeyFor(*clip);
        if (!key.has_value())
            return;
        // The key is copied and the ids taken before the mutation: both would otherwise point into the clip being
        // edited.
        const auto ids = synth::fitToKeyTargets(*clip, {});
        auto mutate = [this, ids, scale = *key] { synth::fitNotesToKey(*doc_, ids, scale); };
        // recordTimelineChange pushes no undo step when nothing moved.
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        break;
    }
    case ClipContextChoice::FitSelectionToKey: {
        const auto ids = clipsForMenuAction(id);
        const auto songKey = transport_ != nullptr ? transport_->getDocumentState().songKey : std::nullopt;
        auto mutate = [this, ids, songKey] { synth::fitClipsToTheirKeys(*doc_, ids, songKey); };
        // One step for the whole selection; recordTimelineChange pushes none when nothing moved.
        if (undoManager_)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        break;
    }
    case ClipContextChoice::Rename:
        // Deliberately inert: the rename UI has no headless meaning, and its commit path is
        // renameClip() (see ClipContextChoice). The case exists so the menu's whole vocabulary is
        // enumerable — a test can assert this choice mutates nothing.
        break;
    }

    repaint();
}

// The clip's track becomes its own in a new variation of the section, which this placement now plays. One undo step.
// The host is told which placement and what to say, so the strip can outline it and a toast can name the new letter.
void TimelineClipLaneArea::addVariationOfPart(synth::ClipId id) {
    const auto* placement = doc_->placementForClip(id);
    const auto* track = doc_->getTrackForClip(id);
    const auto* section = placement != nullptr ? doc_->getSection(placement->section) : nullptr;
    if (section == nullptr || track == nullptr)
        return;
    const auto placementId = placement->id;
    const auto sectionName = section->name;
    const auto trackName = track->name;
    int letter = -1;
    auto mutate = [this, id, &letter] { letter = doc_->addVariationForTrack(id); };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    if (letter < 0 || !onVariationAdded)
        return;
    const auto name = synth::variationLetter(letter);
    onVariationAdded(placementId, sectionName + " " + name + ": " + trackName +
                                      " has its own part now. Switch with the " + name + " chip.");
}

} // namespace synth::ui
