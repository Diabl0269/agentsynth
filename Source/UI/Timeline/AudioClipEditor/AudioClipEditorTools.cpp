// AudioClipEditorComponent: the timeline's edit tools inside the editor, the piece keys and menu, and the cross-fade a
// cut plays. The edits are the lane's own, so each is one undo step and a frozen track refuses them.

#include "AudioClipEditorComponent.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include "UI/Timeline/TimelineClipLaneArea/LiveTakeColours.h"

#include "AudioClipEditorCutFade.h"
#include "AudioClipEditorSelection.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/PointerState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/ClipSplitAtPlayhead.h"
#include "UI/Timeline/SplitPreviewLine.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/ToolCursors.h"
#include "UI/Timeline/ToolIcons.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
using Choice = TimelineClipLaneArea::ClipContextChoice;

// The tools that act on a piece when it is clicked. Select and Range select; Draw has nothing to do here.
bool actsOnClick(EditTool tool) noexcept {
    return tool == EditTool::Split || tool == EditTool::Glue || tool == EditTool::Erase || tool == EditTool::Mute;
}
} // namespace

void AudioClipEditorComponent::setActiveTool(EditTool tool) {
    if (tool == tool_)
        return;
    handles_->cancel();
    setSplitPreview(std::nullopt);
    if (actsOnClick(tool))
        selection_->clear(); // a cutting tool works on whole pieces
    tool_ = tool;
    setMouseCursor(juce::MouseCursor::NormalCursor);
    if (isShowing() && isMouseOver())
        updateCursor(pointerIn(*this));
}

void AudioClipEditorComponent::updateCursor(juce::Point<int> pos) {
    if (tool_ == EditTool::Select) {
        if (!handles_->setCursorAt(pos))
            setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    if (tool_ == EditTool::Range ? pos.y < canvasTop() : !actsOnClick(tool_) || !pieceAt(pos).isValid()) {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    const auto icon = lf != nullptr ? lf->getIcon(iconForTool(tool_)) : nullptr;
    setMouseCursor(makeToolCursor(tool_, icon.get()));
}

void AudioClipEditorComponent::lookAndFeelChanged() {
    if (tool_ != EditTool::Select)
        setMouseCursor(juce::MouseCursor::NormalCursor); // rebuilt, re-tinted, at the next move
}

synth::ClipId AudioClipEditorComponent::pieceAt(juce::Point<int> pos) const {
    if (pos.y < canvasTop())
        return {};
    for (const auto id : pieces())
        if (pieceBounds(id).contains(pos))
            return id;
    return {};
}

void AudioClipEditorComponent::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    const auto id = pieceAt(e.getPosition());
    if (e.mods.isPopupMenu()) {
        if (const auto fade = handles_->fadeAt(e.getPosition())) {
            selectPiece(fade->clip);
            handles_->showShapeMenu(fade->clip, fade->fadeIn);
            return;
        }
        if (e.y >= canvasTop() && selection_->contains(view_.xToBeat((double)(e.x - kGutter))))
            buildSelectionMenu().showMenuAsync(contextMenuOptionsAtPointer());
        else if (id.isValid()) {
            selectPiece(id);
            buildPieceMenu(id, view_.xToBeat((double)(e.x - kGutter))).showMenuAsync(contextMenuOptionsAtPointer());
        }
        return;
    }
    if (tool_ != EditTool::Select && tool_ != EditTool::Range) {
        if (actsOnClick(tool_) && id.isValid())
            useToolAt(id, e.getPosition());
        return;
    }
    // Asked before the piece becomes the current one, whose volume line has the wider grab band: a press just off the
    // thin line of a hovered piece selects a part of it.
    const bool onHandle = tool_ == EditTool::Select && handles_->isOnHandle(e.getPosition());
    if (id.isValid())
        selectPiece(id); // before the press: a change of piece drops any handle drag
    if (!onHandle || !handles_->press(e))
        beginSelection(e);
}

void AudioClipEditorComponent::selectPiece(synth::ClipId id) {
    const auto* d = doc();
    const auto* c = d != nullptr ? d->getClip(id) : nullptr;
    if (c == nullptr || id == clipId_)
        return;
    handles_->cancel();
    clipId_ = id;
    currentStart_ = c->startBeat;
    syncPitchBox();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

void AudioClipEditorComponent::useToolAt(synth::ClipId id, juce::Point<int> pos) {
    const double beat = view_.xToBeat((double)(pos.x - kGutter));
    selectPiece(id);
    switch (tool_) {
    case EditTool::Split:
        lane_.applyClipContextChoice(id, Choice::SplitAtPointer, beat);
        break;
    case EditTool::Glue:
        gluePiece(id);
        break;
    case EditTool::Erase:
        lane_.applyClipContextChoice(id, Choice::Delete, 0.0);
        break;
    case EditTool::Mute:
        lane_.applyClipContextChoice(id, Choice::ToggleMute, 0.0);
        break;
    case EditTool::Select:
    case EditTool::Range:
    case EditTool::Draw:
        break;
    }
}

// Gluing keeps only the first piece's settings, so it is refused unless the two would play exactly as one clip.
void AudioClipEditorComponent::gluePiece(synth::ClipId id) {
    const auto all = pieces();
    const auto at = std::find(all.begin(), all.end(), id);
    const auto* d = doc();
    if (d == nullptr || at == all.end())
        return;
    const auto refusal = at + 1 == all.end() ? juce::String("Nothing to glue: this is the last piece")
                                             : audiospan::glueRefusal(*d, id, *(at + 1), lane_.songTempo());
    if (refusal.isEmpty())
        lane_.glueClips(id, *(at + 1)); // the piece checked, not whichever clip of the track comes next
    else if (onShowMessage)
        onShowMessage(refusal);
}

void AudioClipEditorComponent::stepPiece(int direction) {
    const auto all = pieces();
    const auto at = std::find(all.begin(), all.end(), clipId_);
    if (at == all.end())
        return;
    const auto index = std::clamp((int)(at - all.begin()) + direction, 0, (int)all.size() - 1);
    selectPiece(all[(std::size_t)index]);
}

// The lane's previous and next clip keys move the current piece; Delete removes it. Both are used up here, so a key
// with nothing left to do never reaches the hidden lanes or the canvas.
bool AudioClipEditorComponent::handlePieceKey(const juce::KeyPress& key) {
    if (keyMatches(key, "timelineClipPrevious", juce::KeyPress(juce::KeyPress::leftKey))) {
        stepPiece(-1);
        return true;
    }
    if (keyMatches(key, "timelineClipNext", juce::KeyPress(juce::KeyPress::rightKey))) {
        stepPiece(1);
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) {
        lane_.applyClipContextChoice(clipId_, Choice::Delete, 0.0);
        return true;
    }
    return false;
}

juce::PopupMenu AudioClipEditorComponent::buildPieceMenu(synth::ClipId id, double pointerBeat) {
    juce::PopupMenu menu;
    const auto* d = doc();
    const auto* c = d != nullptr ? d->getClip(id) : nullptr;
    if (c == nullptr)
        return menu;
    const double snapped = timelineView_.snapBeat(pointerBeat, beatsPerBarFor(transport_));
    menu.addItem("Split at pointer", snapped > c->startBeat && snapped < c->startBeat + c->lengthBeats, false,
                 [this, id, pointerBeat] { lane_.applyClipContextChoice(id, Choice::SplitAtPointer, pointerBeat); });
    juce::PopupMenu::Item atPlayhead("Split at playhead");
    atPlayhead.setEnabled(hasPlayhead_ && !splitatplayhead::targetsAt(*d, pieces(), playheadBeat_).empty());
    if (const auto* shortcuts = lane_.getShortcutManager())
        atPlayhead.shortcutKeyDescription =
            ShortcutManager::keyPressToDisplayString(shortcuts->getBinding("timelineSplitAtPlayhead"));
    atPlayhead.action = [this] {
        if (onSplitAtPlayhead)
            onSplitAtPlayhead();
    };
    menu.addItem(atPlayhead);
    const auto all = pieces();
    menu.addItem("Glue with next", !all.empty() && all.back() != id, false, [this, id] { gluePiece(id); });
    menu.addSeparator();
    menu.addItem(c->muted ? "Unmute" : "Mute",
                 [this, id] { lane_.applyClipContextChoice(id, Choice::ToggleMute, 0.0); });
    synth::ui::addDestructiveItem(menu, "Delete",
                                  [this, id] { lane_.applyClipContextChoice(id, Choice::Delete, 0.0); });
    handles_->addShapeMenus(menu, id);
    return menu;
}

// ---- The Split tool's line: where a click would cut, at the snapped beat ----
// A cut must land strictly inside the piece, and a frozen track's clips take none.
bool AudioClipEditorComponent::wouldCut(synth::ClipId id, double beat) const {
    const auto* d = doc();
    const auto* c = d != nullptr && id.isValid() ? d->getClip(id) : nullptr;
    const auto* track = c != nullptr ? d->getTrackForClip(id) : nullptr;
    return track != nullptr && !track->freeze.active() && beat > c->startBeat && beat < c->startBeat + c->lengthBeats;
}

juce::Rectangle<int> AudioClipEditorComponent::splitPreviewStrip() const {
    if (!splitPreviewBeat_.has_value())
        return {};
    const int top = canvasTop() + kBodyPad;
    return splitpreview::strip(splitPreviewX_, top, std::max(0, getHeight() - kBodyPad - top));
}

void AudioClipEditorComponent::setSplitPreview(std::optional<double> beat) {
    const int x = beat.has_value() ? (int)std::llround(beatToX(*beat)) : 0;
    if (beat == splitPreviewBeat_ && x == splitPreviewX_)
        return; // movement inside one snap cell repaints nothing
    const auto before = splitPreviewStrip();
    splitPreviewBeat_ = beat;
    splitPreviewX_ = x;
    for (const auto& strip : {before, splitPreviewStrip()})
        if (!strip.isEmpty())
            repaint(strip);
}

void AudioClipEditorComponent::updateSplitPreview(juce::Point<int> pos) {
    std::optional<double> beat;
    if (tool_ == EditTool::Split) {
        const double snapped =
            timelineView_.snapBeat(view_.xToBeat((double)(pos.x - kGutter)), beatsPerBarFor(transport_));
        if (wouldCut(pieceAt(pos), snapped))
            beat = snapped;
    }
    setSplitPreview(beat);
}

// After a scroll, a zoom or an edit: the line goes once it would sit somewhere else or cut nothing.
void AudioClipEditorComponent::dropStaleSplitPreview() {
    if (!splitPreviewBeat_.has_value())
        return;
    bool cuts = false;
    for (const auto id : pieces())
        cuts = cuts || wouldCut(id, *splitPreviewBeat_);
    if (!cuts || (int)std::llround(beatToX(*splitPreviewBeat_)) != splitPreviewX_)
        setSplitPreview(std::nullopt);
}

void AudioClipEditorComponent::paintSplitPreview(juce::Graphics& g) {
    const auto strip = splitPreviewStrip();
    const auto* d = doc();
    if (strip.isEmpty() || d == nullptr)
        return;
    // The lane's line: a shade of the colour of the piece the click would cut, as paintPiece fills it.
    const auto& tracks = d->getTracks();
    for (const auto id : pieces()) {
        const auto* c = d->getClip(id);
        const auto* track = d->getTrackForClip(id);
        if (c == nullptr || track == nullptr || !wouldCut(id, *splitPreviewBeat_))
            continue;
        int index = 0;
        while (index < (int)tracks.size() && tracks[(std::size_t)index].id.value != track->id.value)
            ++index;
        const bool current = id == clipId_;
        const auto base = lane_.drawnClipColour(*track, index, *c);
        const auto fill = base.brighter(current ? 0.15f : 0.0f).withAlpha(current ? 0.85f : 0.65f);
        splitpreview::paint(g, strip,
                            splitLineInkFor(base, synth::theme::themeOf(*this).colors.bg1.overlaidWith(fill)));
        return;
    }
}

void AudioClipEditorComponent::mouseExit(const juce::MouseEvent&) {
    handles_->clearHover();
    setSplitPreview(std::nullopt);
}

// Called once the document changed: a change in the pieces, their audio or their gain cross-fades from a picture of how
// they were. Not a fade, and not a gain drag's commit, which was already on screen.
void AudioClipEditorComponent::syncCutFade(bool animate) {
    const auto* d = doc();
    if (d == nullptr)
        return;
    const auto& tracks = d->getTracks();
    const auto track =
        std::find_if(tracks.begin(), tracks.end(), [this](const auto& t) { return t.id.value == span_.track.value; });
    if (track == tracks.end())
        return;
    const auto ids = pieces();
    // A gain that an undo's glide is easing moves the wave by itself: a cross-fade over it would thin the wave.
    for (const auto id : ids)
        if (const auto* c = audiospan::clipIn(*track, id);
            c != nullptr && std::abs(handles_->valuesFor(*c).gainDb - c->gainDb) > 1.0e-4)
            cutFade_->notePaintedGain(id, c->gainDb);
    if (animate && !getLocalBounds().isEmpty() && cutFade_->differs(*track, ids)) {
        constexpr float kScale = 2.0f; // sharp on a high-density screen for the fade's few frames
        juce::Image before(juce::Image::ARGB, getWidth() * 2, getHeight() * 2, true);
        {
            juce::Graphics g(before);
            g.addTransform(juce::AffineTransform::scale(kScale));
            g.setColour(synth::theme::themeOf(*this).colors.bg1);
            g.fillRect(getLocalBounds().withTrimmedTop(canvasTop()));
            const auto& old = cutFade_->rememberedTrack();
            for (const auto id : cutFade_->rememberedPieces())
                if (const auto* clip = audiospan::clipIn(old, id))
                    paintPiece(g, *clip, old, id == cutFade_->paintedCurrent());
        }
        cutFade_->start(std::move(before));
    }
    cutFade_->remember(*track, ids);
}

bool AudioClipEditorComponent::isCutFadingForTest() const noexcept { return cutFade_->isRunning(); }

float AudioClipEditorComponent::cutFadeAlphaForTest() const noexcept { return cutFade_->alpha(); }

void AudioClipEditorComponent::stepCutFadeForTest(double ms) { cutFade_->stepForTest(ms); }

void AudioClipEditorComponent::completeCutFadeForTest() { cutFade_->completeForTest(); }

bool AudioClipEditorComponent::showContextMenuForKeyboardFocus() {
    const auto rect = clipBodyBounds().getIntersection(getLocalBounds());
    if (rect.isEmpty())
        return false;
    auto menu = selectedPart().has_value()
                    ? buildSelectionMenu()
                    : buildPieceMenu(clipId_, view_.xToBeat((double)(rect.getCentreX() - kGutter)));
    menu.showMenuAsync(contextMenuOptions(localAreaToGlobal(rect)));
    return true;
}

} // namespace synth::ui
