// ClipRenderDrop.cpp
//
// Dragging MIDI clips onto an audio track renders them there, through the same host request as "Render to audio
// track": the source keeps its clips (split at the span's edges, muted inside) and the render lands as one clip on the
// track under the pointer, at the dragged position. The preview draws exactly that: the originals stay home and the
// ghost covers the clip the release will add.

#include "ClipRenderDrop.h"
#include "ClipColourGlide.h"
#include "LiveTakeColours.h"

#include "TimelineClipLaneArea.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr const char* kGhostLabel = "Render to audio";
constexpr const char* kManyTracksHint = "Drag one track's clips to render them";
constexpr const char* kNoChannelHint = "No mixer channel to render from";
constexpr float kGhostFillAlpha = 0.22f;
} // namespace

ClipRenderDrop::ClipRenderDrop(TimelineClipLaneArea& owner)
    : owner_(owner)
    , fade_(std::make_unique<FadeAmount>(owner)) {}

ClipRenderDrop::~ClipRenderDrop() = default;

void ClipRenderDrop::press() {
    pending_ = 0;
    end();
    targetRow_ = -1;
    fade_->snapTo(false);
    const auto* doc = owner_.doc_;
    if (doc == nullptr || !owner_.onRenderToAudioRequested || !owner_.renderableTracks || owner_.dragClips_.empty())
        return;

    double start = 0.0, stop = 0.0;
    synth::TrackId track;
    bool manyTracks = false;
    for (const auto& origin : owner_.dragClips_) {
        const auto* clip = doc->getClip(origin.id);
        const auto* owning = doc->getTrackForClip(origin.id);
        if (clip == nullptr || owning == nullptr || clip->assetRef.isNotEmpty() ||
            owning->kind != synth::TrackKind::Midi)
            return; // audio in the drag: an ordinary move
        const double clipEnd = clip->startBeat + clip->lengthBeats;
        if (!track.isValid()) {
            track = owning->id;
            start = clip->startBeat;
            stop = clipEnd;
        } else {
            manyTracks = manyTracks || owning->id != track;
            start = std::min(start, clip->startBeat);
            stop = std::max(stop, clipEnd);
        }
    }
    span_ = {track, start, stop};
    if (manyTracks)
        source_ = Source::ManyTracks;
    else
        source_ = Source::Unchecked; // asked on the first audio row: the answer walks the whole graph
}

void ClipRenderDrop::update(juce::Point<int> pointer, double deltaBeats) {
    if (source_ == Source::None || owner_.doc_ == nullptr)
        return;
    deltaBeats_ = deltaBeats;
    const auto layout = owner_.getRowLayout();
    const auto hit = layout.hitAtY(pointer.y + (int)std::llround(owner_.viewState_.trackScrollY));
    const int row = hit.lane < 0 ? hit.trackIndex : -1; // a render lands on a track, never in a take lane
    const auto& tracks = owner_.doc_->getTracks();
    const bool overAudio = juce::isPositiveAndBelow(row, (int)tracks.size()) &&
                           tracks[(std::size_t)row].kind == synth::TrackKind::Audio &&
                           !tracks[(std::size_t)row].freeze.active();
    if (overAudio && source_ == Source::Unchecked)
        source_ = owner_.renderableTracksIn({span_}).empty() ? Source::NoChannel : Source::Ready;
    if (!overAudio)
        setState(State::Off, -1);
    else
        setState(source_ == Source::Ready ? State::Render : State::Blocked, row);
}

void ClipRenderDrop::setState(State state, int targetRow) {
    state_ = state;
    if (state == State::Render) {
        targetRow_ = targetRow; // a ghost fading out keeps the row it was on
        fade_->setShown(true);
    } else {
        fade_->setShown(false);
    }
}

void ClipRenderDrop::end() {
    source_ = Source::None;
    state_ = State::Off;
    if (pending_ == 0)
        fade_->setShown(false);
}

std::shared_ptr<void> ClipRenderDrop::holdGhost() {
    pending_ = ++lastRender_;
    const juce::Component::SafePointer<TimelineClipLaneArea> lane(&owner_);
    return {static_cast<void*>(this), [this, lane, render = pending_](void*) {
                if (lane == nullptr || pending_ != render) // the lane owns this class
                    return;
                pending_ = 0;
                fade_->setShown(false);
            }};
}

const char* ClipRenderDrop::hint() const noexcept {
    if (state_ != State::Blocked)
        return nullptr;
    return source_ == Source::ManyTracks ? kManyTracksHint : kNoChannelHint;
}

double ClipRenderDrop::dropStartBeat() const noexcept { return std::max(0.0, span_.startBeat + deltaBeats_); }

juce::Rectangle<int> ClipRenderDrop::ghostRect(const TimelineRowLayout& layout) const {
    if (targetRow_ < 0)
        return {};
    return TimelineClipLaneArea::computeClipRect(owner_.viewState_, layout, targetRow_, dropStartBeat(),
                                                 span_.endBeat - span_.startBeat);
}

void ClipRenderDrop::paint(juce::Graphics& g, const TimelineRowLayout& layout) const {
    const float fade = fade_->value();
    if (fade <= 0.0f)
        return;
    const auto rect = ghostRect(layout);
    if (rect.isEmpty() || !rect.intersects(g.getClipBounds()))
        return;
    const auto& colors = synth::theme::themeOf(owner_).colors;
    const auto body = paintableRect(rect, g.getClipBounds()).toFloat().reduced(1.0f);
    // The clip the render makes lands on this row, so the ghost wears the row's colour.
    const auto* doc = owner_.doc_;
    const auto colour = doc != nullptr && targetRow_ < (int)doc->getTracks().size()
                            ? owner_.clipColours_->trackColour(*doc, doc->getTracks()[(std::size_t)targetRow_].id)
                            : colors.accent;
    g.setColour(colour.withMultipliedAlpha(kGhostFillAlpha * fade));
    g.fillRoundedRectangle(body, 3.0f);
    g.setColour(liveTakeColoursFor(colour, colors.bg1).ink.withAlpha(fade));
    g.drawRoundedRectangle(body, 3.0f, 2.0f);
    g.setColour(colors.textPrimary.withAlpha(fade));
    g.setFont(juce::FontOptions(12.0f));
    // The label starts at the part of the ghost on screen, and may run past a ghost too narrow for it.
    const int left = std::max(rect.getX(), 0) + 6;
    g.drawText(kGhostLabel, left, rect.getY(), 120, rect.getHeight(), juce::Justification::centredLeft, false);
}

bool ClipRenderDrop::release() {
    if (state_ == State::Off)
        return false;
    if (state_ == State::Render && owner_.doc_ != nullptr &&
        !TrackFreezeUi::refuseEdit(owner_.freezeUi_, *owner_.doc_, span_.track)) {
        auto span = span_;
        span.dropTrack = owner_.doc_->getTracks()[(std::size_t)targetRow_].id;
        span.dropStartBeat = dropStartBeat();
        span.hold = holdGhost();
        owner_.onRenderToAudioRequested({span});
    }
    return true;
}

} // namespace synth::ui
