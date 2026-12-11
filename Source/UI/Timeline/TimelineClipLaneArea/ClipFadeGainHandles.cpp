// ClipFadeGainHandles.cpp
//
// The handles' geometry, hit test, drag maths, commit and keyboard nudges. Painting is in ClipFadeGainHandlesPaint.cpp.

#include "ClipFadeGainHandles.h"
#include "TimelineClipLaneArea.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kEdgeMargin = 3; // from the clip's edge to the handle
constexpr int kMinClipWidth = 3 * ClipFadeGainHandles::kHandleSize + 8;
constexpr int kMinClipHeight = 24;

juce::String beatsText(double beats) {
    return juce::String(beats, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") +
           (std::abs(beats - 1.0) < 1e-9 ? " beat" : " beats");
}
} // namespace

ClipFadeGainHandles::ClipFadeGainHandles(TimelineClipLaneArea& lane)
    : lane_(lane) {}
ClipFadeGainHandles::~ClipFadeGainHandles() = default;

ClipFadeGainHandles::Rects ClipFadeGainHandles::rectsFor(juce::Rectangle<int> clipRect, double pixelsPerBeat,
                                                         const Values& values) {
    Rects rects;
    if (clipRect.getWidth() < kMinClipWidth || clipRect.getHeight() < kMinClipHeight || !(pixelsPerBeat > 0.0))
        return rects;
    rects.shown = true;
    const int half = kHandleSize / 2;
    const int lo = clipRect.getX() + half + kEdgeMargin;
    const int hi = clipRect.getRight() - half - kEdgeMargin;
    const int top = clipRect.getY() + kEdgeMargin;
    const auto at = [&](int centreX) { return juce::Rectangle<int>(centreX - half, top, kHandleSize, kHandleSize); };
    rects.fadeIn = at(juce::jlimit(lo, hi, clipRect.getX() + (int)std::lround(values.fadeInBeats * pixelsPerBeat)));
    rects.fadeOut =
        at(juce::jlimit(lo, hi, clipRect.getRight() - (int)std::lround(values.fadeOutBeats * pixelsPerBeat)));
    rects.gain = at(clipRect.getCentreX());
    return rects;
}

ClipFadeGainHandles::Handle ClipFadeGainHandles::handleAt(const Rects& rects, juce::Point<int> pos) {
    if (!rects.shown)
        return Handle::None;
    // The gain handle wins where a fade handle has been dragged over it.
    if (rects.gain.contains(pos))
        return Handle::Gain;
    if (rects.fadeIn.contains(pos))
        return Handle::FadeIn;
    if (rects.fadeOut.contains(pos))
        return Handle::FadeOut;
    return Handle::None;
}

double ClipFadeGainHandles::clampGainDb(double db) {
    return juce::jlimit(kMinGainDb, kMaxGainDb, std::round(db / kGainStepDb) * kGainStepDb);
}

ClipFadeGainHandles::Values ClipFadeGainHandles::dragged(Handle handle, const Values& start, double clipStart,
                                                         double clipLength, double snappedBeat, double dy) {
    Values out = start;
    switch (handle) {
    case Handle::FadeIn:
        out.fadeInBeats = juce::jlimit(0.0, std::max(0.0, clipLength - start.fadeOutBeats), snappedBeat - clipStart);
        break;
    case Handle::FadeOut:
        out.fadeOutBeats =
            juce::jlimit(0.0, std::max(0.0, clipLength - start.fadeInBeats), clipStart + clipLength - snappedBeat);
        break;
    case Handle::Gain:
        out.gainDb = clampGainDb(start.gainDb - dy * kGainDbPerPixel);
        break;
    case Handle::None:
        break;
    }
    return out;
}

juce::String ClipFadeGainHandles::gainText(double db) {
    return (db > 0.0 ? "+" : juce::String()) + juce::String(db, 1) + " dB";
}

juce::String ClipFadeGainHandles::fadeText(const char* name, double beats) {
    return juce::String(name) + " " + beatsText(beats);
}

ClipFadeGainHandles::Rects ClipFadeGainHandles::rectsFor(const synth::Clip& clip, juce::Rectangle<int> rect) const {
    return rectsFor(rect, lane_.viewState_.pixelsPerBeat, valuesFor(clip));
}

ClipFadeGainHandles::Rects ClipFadeGainHandles::rectsForClipForTest(synth::ClipId id) const {
    const auto* clip = lane_.doc_ != nullptr ? lane_.doc_->getClip(id) : nullptr;
    return clip != nullptr && !clip->assetRef.isEmpty() ? rectsFor(*clip, lane_.getClipRect(id)) : Rects{};
}

ClipFadeGainHandles::Values ClipFadeGainHandles::valuesFor(const synth::Clip& clip) const {
    if (active_ != Handle::None && clip.id == clip_)
        return preview_;
    return {clip.fadeInBeats, clip.fadeOutBeats, clip.gainDb};
}

bool ClipFadeGainHandles::press(const juce::MouseEvent& e) {
    auto* doc = lane_.doc_;
    if (doc == nullptr || !e.mods.isLeftButtonDown() || e.mods.isShiftDown() || e.mods.isCommandDown() ||
        e.mods.isCtrlDown() || e.mods.isAltDown())
        return false;
    for (const auto id : lane_.selection_.getSelected()) {
        const auto* clip = doc->getClip(id);
        if (clip == nullptr || clip->assetRef.isEmpty())
            continue;
        const auto handle = handleAt(rectsFor(*clip, lane_.getClipRect(id)), e.getPosition());
        if (handle == Handle::None)
            continue;
        active_ = handle;
        clip_ = id;
        start_ = preview_ = {clip->fadeInBeats, clip->fadeOutBeats, clip->gainDb};
        pressY_ = e.getPosition().y;
        lane_.dragMode_ = TimelineClipLaneArea::DragMode::Handle;
        lane_.activeClip_ = id;
        lane_.mouseDownPos_ = e.getPosition();
        lane_.repaint();
        return true;
    }
    return false;
}

void ClipFadeGainHandles::drag(const juce::MouseEvent& e) {
    const auto* clip = lane_.doc_ != nullptr ? lane_.doc_->getClip(clip_) : nullptr;
    if (active_ == Handle::None || clip == nullptr)
        return;
    const double beat = lane_.snappedBeatAt(lane_.viewState_.xToBeat((double)e.getPosition().x));
    preview_ =
        dragged(active_, start_, clip->startBeat, clip->lengthBeats, beat, (double)(e.getPosition().y - pressY_));
    lane_.lastDragPointer_ = e.getPosition();
    lane_.repaint();
}

bool ClipFadeGainHandles::commit(synth::ClipId id, const Values& values) {
    auto* doc = lane_.doc_;
    const auto* clip = doc != nullptr ? doc->getClip(id) : nullptr;
    if (clip == nullptr || values == Values{clip->fadeInBeats, clip->fadeOutBeats, clip->gainDb})
        return false;
    auto mutate = [doc, id, values] {
        doc->setClipFades(id, values.fadeInBeats, values.fadeOutBeats);
        doc->setClipGainDb(id, values.gainDb);
    };
    if (lane_.undoManager_ != nullptr)
        lane_.undoManager_->recordTimelineChange(*doc, mutate);
    else
        mutate();
    return true;
}

void ClipFadeGainHandles::release() {
    const auto id = clip_;
    const auto values = preview_;
    active_ = Handle::None; // the doc now draws the clip
    clip_ = {};
    commit(id, values);
    lane_.repaint();
}

void ClipFadeGainHandles::cancel() {
    active_ = Handle::None;
    clip_ = {};
    lane_.repaint();
}

juce::String ClipFadeGainHandles::readout() const {
    switch (active_) {
    case Handle::FadeIn:
        return fadeText("Fade in", preview_.fadeInBeats);
    case Handle::FadeOut:
        return fadeText("Fade out", preview_.fadeOutBeats);
    case Handle::Gain:
        return gainText(preview_.gainDb);
    case Handle::None:
        break;
    }
    return {};
}

juce::String ClipFadeGainHandles::tooltipAt(juce::Point<int> pos) const {
    if (lane_.doc_ == nullptr)
        return {};
    for (const auto id : lane_.selection_.getSelected()) {
        const auto* clip = lane_.doc_->getClip(id);
        if (clip == nullptr || clip->assetRef.isEmpty())
            continue;
        switch (handleAt(rectsFor(*clip, lane_.getClipRect(id)), pos)) {
        case Handle::FadeIn:
            return "Fade in, " + beatsText(clip->fadeInBeats) + ": drag to set its length (Shift+Alt+Left / Right)";
        case Handle::FadeOut:
#if JUCE_MAC
            return "Fade out, " + beatsText(clip->fadeOutBeats) + ": drag to set its length (Ctrl+Alt+Left / Right)";
#else
            return "Fade out, " + beatsText(clip->fadeOutBeats) +
                   ": drag to set its length (Ctrl+Alt+Shift+Left / Right)";
#endif
        case Handle::Gain:
            return "Clip gain " + gainText(clip->gainDb) + ": drag up or down (Shift+Up / Down)";
        case Handle::None:
            break;
        }
    }
    return {};
}

bool ClipFadeGainHandles::setCursorAt(juce::Point<int> pos) {
    if (lane_.doc_ == nullptr)
        return false;
    for (const auto id : lane_.selection_.getSelected()) {
        const auto* clip = lane_.doc_->getClip(id);
        if (clip == nullptr || clip->assetRef.isEmpty())
            continue;
        switch (handleAt(rectsFor(*clip, lane_.getClipRect(id)), pos)) {
        case Handle::FadeIn:
        case Handle::FadeOut:
            lane_.setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            return true;
        case Handle::Gain:
            lane_.setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
            return true;
        case Handle::None:
            break;
        }
    }
    return false;
}

// The nudge keys: one grid step per press for the fades, half a dB for the gain; one undo step each. A key already at
// its limit is spent, not beeped.
bool ClipFadeGainHandles::handleKey(const juce::KeyPress& key) {
    const auto id = lane_.keyboardVerbTarget();
    const auto* clip = id.isValid() ? lane_.doc_->getClip(id) : nullptr;
    if (clip == nullptr || clip->assetRef.isEmpty())
        return false;
    const auto is = [&](const char* action, int code, int mods) {
        return lane_.matchesClipAction(key, action, juce::KeyPress(code, juce::ModifierKeys(mods), 0));
    };
    constexpr int kShift = juce::ModifierKeys::shiftModifier;
    constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    constexpr int kCtrlAlt = juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier;
    const double step = lane_.keyboardGridStepBeats();
    Values v{clip->fadeInBeats, clip->fadeOutBeats, clip->gainDb};
    if (is("timelineClipFadeInShorter", juce::KeyPress::leftKey, kShiftAlt))
        v.fadeInBeats = std::max(0.0, v.fadeInBeats - step);
    else if (is("timelineClipFadeInLonger", juce::KeyPress::rightKey, kShiftAlt))
        v.fadeInBeats = std::min(std::max(0.0, clip->lengthBeats - v.fadeOutBeats), v.fadeInBeats + step);
    else if (is("timelineClipFadeOutLonger", juce::KeyPress::leftKey, kCtrlAlt))
        v.fadeOutBeats = std::min(std::max(0.0, clip->lengthBeats - v.fadeInBeats), v.fadeOutBeats + step);
    else if (is("timelineClipFadeOutShorter", juce::KeyPress::rightKey, kCtrlAlt))
        v.fadeOutBeats = std::max(0.0, v.fadeOutBeats - step);
    else if (is("timelineClipGainUp", juce::KeyPress::upKey, kShift))
        v.gainDb = clampGainDb(v.gainDb + kKeyGainStepDb);
    else if (is("timelineClipGainDown", juce::KeyPress::downKey, kShift))
        v.gainDb = clampGainDb(v.gainDb - kKeyGainStepDb);
    else
        return false;
    commit(id, v);
    lane_.repaint();
    return true;
}

} // namespace synth::ui
