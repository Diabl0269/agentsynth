// ClipFadeGainHandles.cpp
//
// The handles' geometry, hit test, drag maths, commit and keyboard nudges, and the lane's Host adapter. Painting is in
// ClipFadeGainHandlesPaint.cpp, the curve dots' maths and keys in ClipFadeGainHandlesCurve.cpp, the live sound of a
// drag in ClipFadeGainHandlesPreview.cpp, which clips show them in ClipFadeGainHandlesHover.cpp.

#include "ClipFadeGainHandles.h"
#include "ClipFadeGainHandlesGlideState.h"
#include "Timeline/AudioClipEdgeDeclick.h"
#include "TimelineClipLaneArea.h"
#include "UI/Timeline/TrackFreezeUi.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kMinClipHeightOverHandle = 14;

juce::String beatsNumber(double beats) {
    return juce::String(beats, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
}

juce::String beatsText(double beats) {
    return beatsNumber(beats) + (std::abs(beats - 1.0) < 1e-9 ? " beat" : " beats");
}
} // namespace

// The lane as a Host: its selection, its mapping and snap, its clip rects and its keyboard clip. A nested class of a
// friend of the lane, so it reads the lane's private members the way the handles did before there were two surfaces.
class ClipFadeGainHandles::LaneHost final : public ClipFadeGainHandles::Host {
public:
    explicit LaneHost(TimelineClipLaneArea& lane)
        : lane_(lane) {}
    juce::Component& surface() override { return lane_; }
    synth::TimelineDoc* doc() const override { return lane_.doc_; }
    AppUndoManager* undoManager() const override { return lane_.undoManager_; }
    double pixelsPerBeat() const override { return lane_.viewState_.pixelsPerBeat; }
    double snappedBeatAtX(int x) const override { return lane_.snappedBeatAt(lane_.viewState_.xToBeat((double)x)); }
    double beatAtX(double x) const override { return lane_.viewState_.xToBeat(x); }
    std::vector<synth::ClipId> clipsWithHandles() const override {
        auto ids = lane_.selection_.getSelected();
        if (lane_.doc_ != nullptr) // a frozen track's clips show no handles
            std::erase_if(ids, [this](synth::ClipId id) { return TrackFreezeUi::isClipFrozenForUi(*lane_.doc_, id); });
        return ids;
    }
    synth::ClipId clipUnder(juce::Point<int> pos) const override {
        if (lane_.activeTool_ != EditTool::Select || lane_.doc_ == nullptr)
            return {};
        const auto hit = lane_.hitTestClip(pos);
        return hit && !TrackFreezeUi::isClipFrozenForUi(*lane_.doc_, hit->id) ? hit->id : synth::ClipId{};
    }
    bool isSelected(synth::ClipId id) const override { return lane_.selection_.contains(id); }
    void clicked(synth::ClipId id) override { lane_.selection_.setSelection({id}); }
    bool editRefused(synth::ClipId id) override {
        return lane_.doc_ != nullptr && TrackFreezeUi::refuseClipEdit(lane_.freezeUi_, *lane_.doc_, id);
    }
    juce::Rectangle<int> clipRect(synth::ClipId id) const override { return lane_.getClipRect(id); }
    juce::Rectangle<int> drawnClipRect(synth::ClipId id) const override {
        return lane_.drawnClipRect(id, lane_.getClipRect(id));
    }
    int handleTop() const override { return kNameStripHeight; }
    synth::ClipId keyTarget() const override { return lane_.keyboardVerbTarget(); }
    synth::ClipEdgeRamps edgeRamps(const synth::Track& track, const synth::Clip& clip) override {
        return lane_.clipEdgeRamps(track, clip);
    }
    bool keyMatches(const juce::KeyPress& key, const char* action, const juce::KeyPress& fallback) const override {
        return lane_.matchesClipAction(key, action, fallback);
    }
    double keyStepBeats() const override { return lane_.keyboardGridStepBeats(); }
    void dragStarted(synth::ClipId id, juce::Point<int> pos) override {
        lane_.dragMode_ = TimelineClipLaneArea::DragMode::Handle;
        lane_.activeClip_ = id;
        lane_.mouseDownPos_ = pos;
    }
    void dragMoved(juce::Point<int> pos) override { lane_.lastDragPointer_ = pos; }

private:
    TimelineClipLaneArea& lane_;
};

ClipFadeGainHandles::ClipFadeGainHandles(TimelineClipLaneArea& lane)
    : ownedHost_(std::make_unique<LaneHost>(lane))
    , host_(*ownedHost_)
    , anchorIds_{"clipHandleFadeIn", "clipHandleFadeOut", "clipHandleGain", "clipHandleCurveIn", "clipHandleCurveOut"} {
}
ClipFadeGainHandles::ClipFadeGainHandles(Host& host, int handleSize, std::array<const char*, 5> anchorIds)
    : host_(host)
    , size_(std::max(6, handleSize))
    , anchorIds_(anchorIds) {}

ClipFadeGainHandles::Rects ClipFadeGainHandles::rectsFor(juce::Rectangle<int> clipRect, double pixelsPerBeat,
                                                         const Values& values, int handleSize, int handleTop,
                                                         std::optional<double> dotIn, std::optional<double> dotOut) {
    Rects rects;
    const int minWidth = 3 * handleSize + 8;
    const int minHeight = handleSize + kMinClipHeightOverHandle;
    if (clipRect.getWidth() < minWidth || clipRect.getHeight() < minHeight || !(pixelsPerBeat > 0.0))
        return rects;
    rects.shown = true;
    const int half = handleSize / 2;
    const int lo = clipRect.getX() + half + kHandleMargin;
    const int hi = clipRect.getRight() - half - kHandleMargin;
    const int top = clipRect.getY() + handleTop;
    const auto at = [&](int centreX) { return juce::Rectangle<int>(centreX - half, top, handleSize, handleSize); };
    const int fadeInX = clipRect.getX() + (int)std::lround(values.fadeInBeats * pixelsPerBeat);
    const int fadeOutX = clipRect.getRight() - (int)std::lround(values.fadeOutBeats * pixelsPerBeat);
    int inX = juce::jlimit(lo, hi, fadeInX);
    int outX = juce::jlimit(lo, hi, fadeOutX);
    // Where the two fade ends meet, the squares sit side by side about that point, never on top of each other, fade in
    // on the left: each stays grabbable at every split of the clip.
    if (std::abs(outX - inX) < handleSize) {
        inX = juce::jlimit(lo, hi - handleSize, (inX + outX - handleSize) / 2);
        outX = inX + handleSize;
    }
    rects.fadeIn = at(inX);
    rects.fadeOut = at(outX);
    // The volume line runs the clip's whole width, so its band can be grabbed anywhere along it.
    rects.gainLineY = gainLineY(clipRect, values.gainDb);
    rects.gain = juce::Rectangle<int>(clipRect.getX() + 1, rects.gainLineY - kGainHitHeight / 2,
                                      std::max(0, clipRect.getWidth() - 2), kGainHitHeight);
    // A curve dot on each fade wide enough to hold it clear of its corner handle.
    const int minDotY = top + half;
    const auto body = clipRect.reduced(1);
    const int minFade = std::max(kMinCurveDotFadePx, 3 * handleSize);
    const auto dot = [&](double silentX, double fullX, double curve, std::optional<double> at) {
        const auto square = [&](double t) {
            return juce::Rectangle<int>(handleSize, handleSize)
                .withCentre(curveDotCentre(body, silentX, fullX, curve, t));
        };
        const auto covered = [&](juce::Rectangle<int> r) {
            return r.intersects(rects.fadeIn) || r.intersects(rects.fadeOut);
        };
        double t = at ? juce::jlimit(kDotMinT, kDotMaxT, *at) : restingDotT(body, curve, minDotY);
        // Under the pointer it stops short of a corner handle; at rest a handle pushed aside takes the space.
        while (at && covered(square(t)) && t > kDotMinT)
            t -= 0.01;
        return covered(square(t)) ? juce::Rectangle<int>() : square(t);
    };
    const double inWidth = std::min(values.fadeInBeats * pixelsPerBeat, (double)body.getWidth());
    const double outWidth = std::min(values.fadeOutBeats * pixelsPerBeat, (double)body.getWidth());
    if (inWidth >= minFade)
        rects.curveIn = dot((double)body.getX(), (double)body.getX() + inWidth, values.fadeInCurve, dotIn);
    if (outWidth >= minFade)
        rects.curveOut = dot((double)body.getRight(), (double)body.getRight() - outWidth, values.fadeOutCurve, dotOut);
    return rects;
}

juce::Rectangle<int> ClipFadeGainHandles::nameBounds(juce::Rectangle<int> clipRect, juce::Rectangle<int> linkMark) {
    auto area = clipRect.reduced(4, 2);
    if (!linkMark.isEmpty())
        area.setRight(linkMark.getX() - 2); // the name never runs under the link mark
    return area;
}

int ClipFadeGainHandles::gainLineY(juce::Rectangle<int> clipRect, double gainDb) {
    const int top = clipRect.getY() + kGainHitHeight / 2;
    const int bottom = clipRect.getBottom() - kGainHitHeight / 2;
    const double fraction = (juce::jlimit(kMinGainDb, kMaxGainDb, gainDb) - kMinGainDb) / (kMaxGainDb - kMinGainDb);
    return (int)std::lround((double)bottom - fraction * (double)(bottom - top));
}

double ClipFadeGainHandles::gainDragStepPx(double dyPx, bool fine) noexcept {
    return fine ? dyPx * kFineDragFactor : dyPx;
}

juce::Rectangle<int> ClipFadeGainHandles::pitchTagBounds(juce::Rectangle<int> clipRect, int tagWidth) {
    constexpr int kTagHeight = 12;
    constexpr int kInsetX = 4;
    constexpr int kInsetY = 2;
    // Clear of the fade handles' row under the name strip, so the tag never crowds them while they show.
    const int minHeight = kNameStripHeight + kHandleSize + 2 + kTagHeight + kInsetY;
    if (clipRect.getHeight() < minHeight || clipRect.getWidth() < tagWidth + 2 * kInsetX)
        return {};
    return {clipRect.getRight() - kInsetX - tagWidth, clipRect.getBottom() - kInsetY - kTagHeight, tagWidth,
            kTagHeight};
}

ClipFadeGainHandles::Handle ClipFadeGainHandles::handleAt(const Rects& rects, juce::Point<int> pos) {
    if (!rects.shown)
        return Handle::None;
    // rectsFor keeps the two fade squares apart; should a caller's overlap, the nearest centre wins. Both sit on top of
    // the volume line's band.
    const bool inIn = rects.fadeIn.contains(pos);
    const bool inOut = rects.fadeOut.contains(pos);
    if (inIn && inOut)
        return pos.getDistanceSquaredFrom(rects.fadeIn.getCentre()) <
                       pos.getDistanceSquaredFrom(rects.fadeOut.getCentre())
                   ? Handle::FadeIn
                   : Handle::FadeOut;
    if (inIn)
        return Handle::FadeIn;
    if (inOut)
        return Handle::FadeOut;
    // The curve dots sit over the volume line's band too, so a press on one bends the fade.
    if (rects.curveIn.contains(pos))
        return Handle::CurveIn;
    if (rects.curveOut.contains(pos))
        return Handle::CurveOut;
    return rects.gain.contains(pos) ? Handle::Gain : Handle::None;
}

double ClipFadeGainHandles::clampGainDb(double db) {
    return juce::jlimit(kMinGainDb, kMaxGainDb, std::round(db / kGainStepDb) * kGainStepDb);
}

// Always from the values the gesture started with, so dragging a fade back gives the other one its length again.
ClipFadeGainHandles::Values ClipFadeGainHandles::withFade(const Values& start, bool fadeIn, double beats,
                                                          double clipLength) {
    Values out = start;
    auto& set = fadeIn ? out.fadeInBeats : out.fadeOutBeats;
    auto& other = fadeIn ? out.fadeOutBeats : out.fadeInBeats;
    set = juce::jlimit(0.0, std::max(0.0, clipLength), beats);
    other = std::min(other, std::max(0.0, clipLength - set));
    return out;
}

ClipFadeGainHandles::Values ClipFadeGainHandles::dragged(Handle handle, const Values& start, double clipStart,
                                                         double clipLength, double snappedBeat, double dy) {
    Values out = start;
    switch (handle) {
    case Handle::FadeIn:
        return withFade(start, true, snappedBeat - clipStart, clipLength);
    case Handle::FadeOut:
        return withFade(start, false, clipStart + clipLength - snappedBeat, clipLength);
    case Handle::Gain:
        out.gainDb = clampGainDb(start.gainDb - dy * kGainDbPerPixel);
        break;
    case Handle::CurveIn:
    case Handle::CurveOut: // bent from the clip's drawn size: dragCurve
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

ClipFadeGainHandles::Rects ClipFadeGainHandles::placed(const synth::Clip& clip, juce::Rectangle<int> rect,
                                                       std::optional<double> dotIn,
                                                       std::optional<double> dotOut) const {
    auto rects = rectsFor(rect, host_.pixelsPerBeat(), valuesFor(clip), size_, host_.handleTop(), dotIn, dotOut);
    // The thin band leaves the clip's body to select and move it by, so a short clip keeps it when selected too.
    if (rects.shown && (!host_.isSelected(clip.id) || rect.getHeight() < kMinWideBandClipHeight))
        rects.gain = rects.gain.withSizeKeepingCentre(rects.gain.getWidth(), kGainHoverHitHeight);
    return rects;
}

// The clip `id` when it is an audio clip in the document, else null: only audio clips have handles.
const synth::Clip* ClipFadeGainHandles::clipWithHandles(synth::ClipId id) const {
    const auto* doc = host_.doc();
    const auto* clip = doc != nullptr ? doc->getClip(id) : nullptr;
    return clip != nullptr && !clip->assetRef.isEmpty() ? clip : nullptr;
}

ClipFadeGainHandles::Rects ClipFadeGainHandles::rectsForClipForTest(synth::ClipId id) const {
    const auto* clip = clipWithHandles(id);
    return clip != nullptr ? rectsFor(*clip, host_.clipRect(id)) : Rects{};
}

bool ClipFadeGainHandles::press(const juce::MouseEvent& e) {
    if (host_.doc() == nullptr || !e.mods.isLeftButtonDown() || e.mods.isCommandDown() || e.mods.isCtrlDown() ||
        e.mods.isAltDown())
        return false;
    for (const auto id : shownClips()) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        const auto handle = handleAt(rectsAt(*clip, host_.clipRect(id), e.getPosition()), e.getPosition());
        if (handle == Handle::None)
            continue; // Shift only means a fine drag, which every handle has
        if (e.mods.isShiftDown() && !host_.isSelected(id))
            return false; // on a clip that is not selected, Shift+click adds it to the selection
        active_ = handle;
        clip_ = id;
        start_ = preview_ = Values::of(*clip);
        pressX_ = e.getPosition().x;
        moved_ = false;
        effectivePx_ = effectiveXPx_ = 0.0;
        lastPublishMs_ = -1.0e9; // the first movement is heard at once
        pointer_ = e.getPosition();
        // A fade handle at fade 0 sits a few px inside the clip's edge, so the pointer is not on the fade's end: keep
        // that gap and the first move shifts the fade by the move, not by the gap.
        grabDx_ = 0;
        if (handle == Handle::FadeIn)
            grabDx_ = e.getPosition().x -
                      (host_.clipRect(id).getX() + (int)std::lround(clip->fadeInBeats * host_.pixelsPerBeat()));
        else if (handle == Handle::FadeOut)
            grabDx_ = e.getPosition().x -
                      (host_.clipRect(id).getRight() - (int)std::lround(clip->fadeOutBeats * host_.pixelsPerBeat()));
        if (isCurve(handle))
            beginCurveDrag(*clip, e.getPosition());
        host_.dragStarted(id, e.getPosition());
        host_.surface().repaint();
        return true;
    }
    return false;
}

void ClipFadeGainHandles::drag(const juce::MouseEvent& e) {
    fineDrag_ = e.mods.isShiftDown();
    dragTo(e.getPosition());
}

void ClipFadeGainHandles::dragTo(juce::Point<int> pos) {
    const auto* clip = clipWithHandles(clip_);
    if (active_ == Handle::None || clip == nullptr)
        return;
    // Every drag counts each movement as it comes, a tenth of it while Shift is held, so pressing or letting go of
    // Shift mid-drag never makes the value jump. A fade dragged with Shift is also off the grid: a fine drag lands
    // between the grid lines; without Shift it snaps as it always did.
    effectivePx_ += gainDragStepPx((double)(pos.y - pointer_.y), fineDrag_);
    effectiveXPx_ += gainDragStepPx((double)(pos.x - pointer_.x), fineDrag_);
    moved_ = moved_ || pos != pointer_;
    pointer_ = pos;
    const double fadeX = (double)(pressX_ - grabDx_) + effectiveXPx_;
    const double beat = fineDrag_ ? host_.beatAtX(fadeX) : host_.snappedBeatAtX((int)std::lround(fadeX));
    if (isCurve(active_))
        dragCurve(*clip);
    else
        preview_ = dragged(active_, start_, clip->startBeat, clip->lengthBeats, beat, effectivePx_);
    publishPreview();
    host_.dragMoved(pos);
    host_.surface().repaint();
}

bool ClipFadeGainHandles::commit(synth::ClipId id, const Values& values) {
    auto* doc = host_.doc();
    const auto* clip = doc != nullptr ? doc->getClip(id) : nullptr;
    if (clip == nullptr || values == Values::of(*clip))
        return false;
    auto mutate = [doc, id, values] {
        doc->setClipFades(id, values.fadeInBeats, values.fadeOutBeats);
        doc->setClipFadeCurves(id, values.fadeInCurve, values.fadeOutCurve);
        doc->setClipGainDb(id, values.gainDb);
    };
    if (auto* undo = host_.undoManager(); undo != nullptr)
        undo->recordTimelineChange(*doc, mutate);
    else
        mutate();
    return true;
}

// The commit lands while the preview still plays the same values, and only then does the preview end, so the sound
// never steps back to the old values between the two publishes. A release with no change commits nothing and the
// preview's end republishes the stored values (which the drag never left).
void ClipFadeGainHandles::release() {
    const auto id = clip_;
    const auto values = preview_;
    const bool wasClick = isDragging() && !moved_ && !host_.isSelected(id);
    active_ = Handle::None; // the doc now draws the clip
    clip_ = {};
    commit(id, values);
    if (wasClick)
        host_.clicked(id);
    endPreview();
    host_.surface().repaint();
}

void ClipFadeGainHandles::cancel() {
    active_ = Handle::None;
    clip_ = {};
    endPreview(); // the old sound comes back with the old picture
    host_.surface().repaint();
}

juce::String ClipFadeGainHandles::readout() const {
    if ((active_ == Handle::FadeIn || active_ == Handle::FadeOut) && preview_.fadeInBeats != start_.fadeInBeats &&
        preview_.fadeOutBeats != start_.fadeOutBeats) // one fade is pushing the other: both are changing
        return "Fade in " + beatsNumber(preview_.fadeInBeats) + juce::String::fromUTF8(" \xc2\xb7 out ") +
               beatsNumber(preview_.fadeOutBeats);
    switch (active_) {
    case Handle::FadeIn:
        return fadeText("Fade in", preview_.fadeInBeats);
    case Handle::FadeOut:
        return fadeText("Fade out", preview_.fadeOutBeats);
    case Handle::Gain:
        return gainText(preview_.gainDb);
    case Handle::CurveIn:
        return curveText(preview_.fadeInCurve);
    case Handle::CurveOut:
        return curveText(preview_.fadeOutCurve);
    case Handle::None:
        break;
    }
    return {};
}

juce::String ClipFadeGainHandles::tooltipAt(juce::Point<int> pos) const {
    for (const auto id : shownClips()) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        switch (handleAt(rectsAt(*clip, host_.clipRect(id), pos), pos)) {
        case Handle::FadeIn:
            return "Fade in, " + beatsText(clip->fadeInBeats) +
                   ": drag to set its length, hold Shift to fine tune off the grid, right-click for shapes "
                   "(Shift+Alt+Left / Right)";
        case Handle::FadeOut:
#if JUCE_MAC
            return "Fade out, " + beatsText(clip->fadeOutBeats) +
                   ": drag to set its length, hold Shift to fine tune off the grid, right-click for shapes "
                   "(Ctrl+Alt+Left / Right)";
#else
            return "Fade out, " + beatsText(clip->fadeOutBeats) +
                   ": drag to set its length, hold Shift to fine tune off the grid, right-click for shapes "
                   "(Ctrl+Alt+Shift+Left / Right)";
#endif
        case Handle::CurveIn:
            return "Fade in curve, " + curveText(clip->fadeInCurve) +
                   ": drag to bend it through the pointer, hold Shift to fine tune, double-click to straighten, "
                   "right-click for "
                   "shapes "
                   "(Shift+Alt+Up / Down)";
        case Handle::CurveOut:
#if JUCE_MAC
            return "Fade out curve, " + curveText(clip->fadeOutCurve) +
                   ": drag to bend it through the pointer, hold Shift to fine tune, double-click to straighten, "
                   "right-click for "
                   "shapes "
                   "(Ctrl+Alt+Up / Down)";
#else
            return "Fade out curve, " + curveText(clip->fadeOutCurve) +
                   ": drag to bend it through the pointer, hold Shift to fine tune, double-click to straighten, "
                   "right-click for "
                   "shapes "
                   "(Ctrl+Alt+Shift+Up / Down)";
#endif
        case Handle::Gain:
            return "Clip volume " + gainText(clip->gainDb) +
                   ": drag the line up or down, hold Shift to fine tune (Shift+Up / Down)";
        case Handle::None:
            break;
        }
    }
    return {};
}

bool ClipFadeGainHandles::isOnHandle(juce::Point<int> pos) const {
    const auto shown = shownClips();
    return std::any_of(shown.begin(), shown.end(), [&](synth::ClipId id) {
        return handleAt(rectsAt(*clipWithHandles(id), host_.clipRect(id), pos), pos) != Handle::None;
    });
}

bool ClipFadeGainHandles::setCursorAt(juce::Point<int> pos) {
    for (const auto id : shownClips()) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        switch (handleAt(rectsAt(*clip, host_.clipRect(id), pos), pos)) {
        case Handle::FadeIn:
        case Handle::FadeOut:
            host_.surface().setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            return true;
        case Handle::Gain:
        case Handle::CurveIn:
        case Handle::CurveOut:
            host_.surface().setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
            return true;
        case Handle::None:
            break;
        }
    }
    return false;
}

// The nudge keys: one grid step per press for the fades, half a dB for the gain, a tenth of the range for a curve
// (handleCurveKey); one undo step each. A key already at its limit is spent, not beeped.
bool ClipFadeGainHandles::handleKey(const juce::KeyPress& key) {
    const auto id = host_.keyTarget();
    const auto* clip = id.isValid() ? clipWithHandles(id) : nullptr;
    if (clip == nullptr)
        return false;
    const auto is = [&](const char* action, int code, int mods) {
        return host_.keyMatches(key, action, juce::KeyPress(code, juce::ModifierKeys(mods), 0));
    };
    constexpr int kShift = juce::ModifierKeys::shiftModifier;
    constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    constexpr int kCtrlAlt = kFadeOutKeyMods; // the fade out's chord on this platform
    const double step = host_.keyStepBeats();
    Values v = Values::of(*clip);
    if (!handleCurveKey(key, *clip, v)) {
        if (is("timelineClipFadeInShorter", juce::KeyPress::leftKey, kShiftAlt))
            v.fadeInBeats = std::max(0.0, v.fadeInBeats - step);
        else if (is("timelineClipFadeInLonger", juce::KeyPress::rightKey, kShiftAlt))
            v = withFade(v, true, v.fadeInBeats + step, clip->lengthBeats);
        else if (is("timelineClipFadeOutLonger", juce::KeyPress::leftKey, kCtrlAlt))
            v = withFade(v, false, v.fadeOutBeats + step, clip->lengthBeats);
        else if (is("timelineClipFadeOutShorter", juce::KeyPress::rightKey, kCtrlAlt))
            v.fadeOutBeats = std::max(0.0, v.fadeOutBeats - step);
        else if (is("timelineClipGainUp", juce::KeyPress::upKey, kShift))
            v.gainDb = clampGainDb(v.gainDb + kKeyGainStepDb);
        else if (is("timelineClipGainDown", juce::KeyPress::downKey, kShift))
            v.gainDb = clampGainDb(v.gainDb - kKeyGainStepDb);
        else
            return false;
    }
    if (host_.editRefused(id))
        return true; // the key is spent: a frozen track's clip keeps its fades and gain
    commit(id, v);
    host_.surface().repaint();
    return true;
}

} // namespace synth::ui
