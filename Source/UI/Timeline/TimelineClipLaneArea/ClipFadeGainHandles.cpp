// ClipFadeGainHandles.cpp
//
// The handles' geometry, hit test, drag maths, commit and keyboard nudges, and the lane's Host adapter. Painting is in
// ClipFadeGainHandlesPaint.cpp.

#include "ClipFadeGainHandles.h"
#include "Timeline/AudioClipEdgeDeclick.h"
#include "TimelineClipLaneArea.h"
#include "UI/Timeline/TrackFreezeUi.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kEdgeMargin = 3; // from the clip's edge to the handle
constexpr int kMinClipHeightOverHandle = 14;

juce::String beatsText(double beats) {
    return juce::String(beats, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") +
           (std::abs(beats - 1.0) < 1e-9 ? " beat" : " beats");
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
    std::vector<synth::ClipId> clipsWithHandles() const override {
        auto ids = lane_.selection_.getSelected();
        if (lane_.doc_ != nullptr) // a frozen track's clips show no handles
            std::erase_if(ids, [this](synth::ClipId id) { return TrackFreezeUi::isClipFrozenForUi(*lane_.doc_, id); });
        return ids;
    }
    bool editRefused(synth::ClipId id) override {
        return lane_.doc_ != nullptr && TrackFreezeUi::refuseClipEdit(lane_.freezeUi_, *lane_.doc_, id);
    }
    juce::Rectangle<int> clipRect(synth::ClipId id) const override { return lane_.getClipRect(id); }
    juce::Rectangle<int> drawnClipRect(synth::ClipId id) const override {
        return lane_.drawnClipRect(id, lane_.getClipRect(id));
    }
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
    , anchorIds_{"clipHandleFadeIn", "clipHandleFadeOut", "clipHandleGain"} {}
ClipFadeGainHandles::ClipFadeGainHandles(Host& host, int handleSize, std::array<const char*, 3> anchorIds)
    : host_(host)
    , size_(std::max(6, handleSize))
    , anchorIds_(anchorIds) {}
ClipFadeGainHandles::~ClipFadeGainHandles() = default;

ClipFadeGainHandles::Rects ClipFadeGainHandles::rectsFor(juce::Rectangle<int> clipRect, double pixelsPerBeat,
                                                         const Values& values, int handleSize) {
    Rects rects;
    const int minWidth = 3 * handleSize + 8;
    const int minHeight = handleSize + kMinClipHeightOverHandle;
    if (clipRect.getWidth() < minWidth || clipRect.getHeight() < minHeight || !(pixelsPerBeat > 0.0))
        return rects;
    rects.shown = true;
    const int half = handleSize / 2;
    const int lo = clipRect.getX() + half + kEdgeMargin;
    const int hi = clipRect.getRight() - half - kEdgeMargin;
    const int top = clipRect.getY() + kEdgeMargin;
    const auto at = [&](int centreX) { return juce::Rectangle<int>(centreX - half, top, handleSize, handleSize); };
    const int fadeInX = clipRect.getX() + (int)std::lround(values.fadeInBeats * pixelsPerBeat);
    const int fadeOutX = clipRect.getRight() - (int)std::lround(values.fadeOutBeats * pixelsPerBeat);
    rects.fadeIn = at(juce::jlimit(lo, hi, fadeInX));
    rects.fadeOut = at(juce::jlimit(lo, hi, fadeOutX));
    // The gain handle sits in the middle of the flat, full-level part between the two fades, so it moves aside as a
    // fade grows. Where that part is too narrow for it to clear a fade handle, it drops below the top row instead.
    rects.gain = at(juce::jlimit(lo, hi, (fadeInX + fadeOutX) / 2));
    if (rects.gain.intersects(rects.fadeIn) || rects.gain.intersects(rects.fadeOut))
        rects.gain.setY(std::min(top + handleSize + 2, clipRect.getBottom() - handleSize - kEdgeMargin));
    return rects;
}

juce::Rectangle<int> ClipFadeGainHandles::pitchTagBounds(juce::Rectangle<int> clipRect, int tagWidth) {
    constexpr int kTagHeight = 12;
    constexpr int kInsetX = 4;
    constexpr int kInsetY = 2;
    // The lower handle row ends at kEdgeMargin + 2 * kHandleSize + 2.
    const int minHeight = kEdgeMargin + 2 * kHandleSize + 2 + kTagHeight + kInsetY;
    if (clipRect.getHeight() < minHeight || clipRect.getWidth() < tagWidth + 2 * kInsetX)
        return {};
    return {clipRect.getRight() - kInsetX - tagWidth, clipRect.getBottom() - kInsetY - kTagHeight, tagWidth,
            kTagHeight};
}

ClipFadeGainHandles::Handle ClipFadeGainHandles::handleAt(const Rects& rects, juce::Point<int> pos) {
    if (!rects.shown)
        return Handle::None;
    // Where handles share a point (a fade dragged over another), the one whose centre is nearest the pointer wins; a
    // tie goes to the gain handle.
    Handle best = Handle::None;
    int bestDist = 0;
    const auto consider = [&](Handle h, const juce::Rectangle<int>& r) {
        if (!r.contains(pos))
            return;
        const int d = (int)pos.getDistanceSquaredFrom(r.getCentre());
        if (best == Handle::None || d < bestDist) {
            best = h;
            bestDist = d;
        }
    };
    consider(Handle::Gain, rects.gain);
    consider(Handle::FadeIn, rects.fadeIn);
    consider(Handle::FadeOut, rects.fadeOut);
    return best;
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
    return rectsFor(rect, host_.pixelsPerBeat(), valuesFor(clip), size_);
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

ClipFadeGainHandles::Values ClipFadeGainHandles::valuesFor(const synth::Clip& clip) const {
    if (active_ != Handle::None && clip.id == clip_)
        return preview_;
    return {clip.fadeInBeats, clip.fadeOutBeats, clip.gainDb};
}

bool ClipFadeGainHandles::press(const juce::MouseEvent& e) {
    if (host_.doc() == nullptr || !e.mods.isLeftButtonDown() || e.mods.isShiftDown() || e.mods.isCommandDown() ||
        e.mods.isCtrlDown() || e.mods.isAltDown())
        return false;
    for (const auto id : host_.clipsWithHandles()) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        const auto handle = handleAt(rectsFor(*clip, host_.clipRect(id)), e.getPosition());
        if (handle == Handle::None)
            continue;
        active_ = handle;
        clip_ = id;
        start_ = preview_ = {clip->fadeInBeats, clip->fadeOutBeats, clip->gainDb};
        pressY_ = e.getPosition().y;
        // A fade handle at fade 0 sits a few px inside the clip's edge, so the pointer is not on the fade's end: keep
        // that gap and the first move shifts the fade by the move, not by the gap.
        grabDx_ = 0;
        if (handle == Handle::FadeIn)
            grabDx_ = e.getPosition().x -
                      (host_.clipRect(id).getX() + (int)std::lround(clip->fadeInBeats * host_.pixelsPerBeat()));
        else if (handle == Handle::FadeOut)
            grabDx_ = e.getPosition().x -
                      (host_.clipRect(id).getRight() - (int)std::lround(clip->fadeOutBeats * host_.pixelsPerBeat()));
        host_.dragStarted(id, e.getPosition());
        host_.surface().repaint();
        return true;
    }
    return false;
}

void ClipFadeGainHandles::drag(const juce::MouseEvent& e) { dragTo(e.getPosition()); }

void ClipFadeGainHandles::dragTo(juce::Point<int> pos) {
    const auto* clip = clipWithHandles(clip_);
    if (active_ == Handle::None || clip == nullptr)
        return;
    const double beat = host_.snappedBeatAtX(pos.x - grabDx_);
    preview_ = dragged(active_, start_, clip->startBeat, clip->lengthBeats, beat, (double)(pos.y - pressY_));
    host_.dragMoved(pos);
    host_.surface().repaint();
}

bool ClipFadeGainHandles::commit(synth::ClipId id, const Values& values) {
    auto* doc = host_.doc();
    const auto* clip = doc != nullptr ? doc->getClip(id) : nullptr;
    if (clip == nullptr || values == Values{clip->fadeInBeats, clip->fadeOutBeats, clip->gainDb})
        return false;
    auto mutate = [doc, id, values] {
        doc->setClipFades(id, values.fadeInBeats, values.fadeOutBeats);
        doc->setClipGainDb(id, values.gainDb);
    };
    if (auto* undo = host_.undoManager(); undo != nullptr)
        undo->recordTimelineChange(*doc, mutate);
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
    host_.surface().repaint();
}

void ClipFadeGainHandles::cancel() {
    active_ = Handle::None;
    clip_ = {};
    host_.surface().repaint();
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
    for (const auto id : host_.clipsWithHandles()) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        switch (handleAt(rectsFor(*clip, host_.clipRect(id)), pos)) {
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
    for (const auto id : host_.clipsWithHandles()) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        switch (handleAt(rectsFor(*clip, host_.clipRect(id)), pos)) {
        case Handle::FadeIn:
        case Handle::FadeOut:
            host_.surface().setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            return true;
        case Handle::Gain:
            host_.surface().setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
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
    const auto id = host_.keyTarget();
    const auto* clip = id.isValid() ? clipWithHandles(id) : nullptr;
    if (clip == nullptr)
        return false;
    const auto is = [&](const char* action, int code, int mods) {
        return host_.keyMatches(key, action, juce::KeyPress(code, juce::ModifierKeys(mods), 0));
    };
    constexpr int kShift = juce::ModifierKeys::shiftModifier;
    constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    constexpr int kCtrlAlt = juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier;
    const double step = host_.keyStepBeats();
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
    if (host_.editRefused(id))
        return true; // the key is spent: a frozen track's clip keeps its fades and gain
    commit(id, v);
    host_.surface().repaint();
    return true;
}

} // namespace synth::ui
