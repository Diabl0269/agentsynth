// TimelineClipLaneArea.cpp
//
// TimelineClipLaneArea's construction, TimelineDoc wiring, row/rect geometry and hit-testing,
// and the core paint() (clip bodies, empty-row hints, file-drop highlight, marquee).
// TimelineClipLaneArea is declared in TimelineClipLaneArea.h; sibling TimelineClipLane*.cpp
// files in this directory hold the rest of the class (tool-affordance/waveform painting,
// mouse handling, selection/marquee, edit tools).

#include "TimelineClipLaneArea.h"
#include "ClipFadeGainHandles.h"
#include "ClipRenderDrop.h"
#include "Timeline/ClipPitch.h"
#include "Timeline/TakeComp.h"
#include "Timeline/TrackFolders.h"
#include "TimelineClipLaneInternal.h"
#include "UI/Timeline/FrozenTrackLook.h"
#include "UI/Timeline/SectionLimitHint.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include "UI/Timeline/TrackFreezeUi.h"

#include "Transport/TransportService.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/PointerState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/EdgeScrollTimer.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipColourGlide.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackColour.h"
#include "WaveformSampleCache.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kMinWidthForNotePreview = 24;

// The empty-row hint (see TimelineClipLaneArea::emptyRowHintFor). ASCII only: these end up in a
// juce::String, whose `const char*` constructor decodes bytes as LATIN-1, so the "\xE2\x80\x94" em
// dash that used to sit here painted as three mojibake characters. An escape is no safer than a
// typed glyph — it is the same bytes. See the string-literal invariant in CLAUDE.md.
constexpr const char* kMidiEmptyRowHint = "Double-click to add a clip - or arm (R) and record";
constexpr const char* kAudioEmptyRowHint = "Drop an audio file - or arm (R) and record";

// The hint is dropped rather than clipped or shrunk below these: a row shorter than this has no
// room for an 11 px line, and one narrower than the text plus its padding would truncate mid-word.
constexpr int kMinRowHeightForHint = 24;
constexpr int kHintPaddingPx = 8;
constexpr float kHintFontHeight = 11.0f;

// A muted clip keeps its shape, its selection border and its waveform/notes, and loses only
// brightness — mute is reversible, so it must not look like damage. The name label dims further
// than the body (it is the one part a glance reads as "this clip is fine").
constexpr float kMutedClipLabelAlpha = 0.35f;
} // namespace

using namespace detail;

//==============================================================================
TimelineClipLaneArea::~TimelineClipLaneArea() = default;

TimelineClipLaneArea::TimelineClipLaneArea(TimelineViewState& viewState, ClipSelectionModel& selection)
    : viewState_(viewState)
    , selection_(selection)
    , clipGlide_(std::make_unique<KeyedRectTween>(*this))
    , enterExit_(std::make_unique<ClipLaneEnterExit>(*this))
    , clipColours_(std::make_unique<ClipColourGlide>(*this))
    , process_(std::make_unique<ClipProcess>(*this))
    , sampleCache_(std::make_unique<WaveformSampleCache>())
    , edgeScroll_(std::make_unique<EdgeScrollTimer>(*this)) {
    limitHint_ = std::make_unique<SectionLimitHint>(*this);
    edgeScroll_->onTick = [this] { autoScrollTick(); };
    // Option flips a held drag on every display frame from the live key state: macOS does not always deliver the
    // modifier change to the lane while the pointer is still, and modifierKeysChanged() alone left a still drag stuck.
    edgeScroll_->onDragFrame = [this] {
        if (dragMode_ != DragMode::Move && dragMode_ != DragMode::ResizeLeft && dragMode_ != DragMode::ResizeRight) {
            edgeScroll_->stop();
            return;
        }
        const bool optionDown = currentModifiers().isAltDown();
        if (dragMode_ == DragMode::Move)
            setCopyDrag(optionDown);
        else if (stretchOnce_ != optionDown) {
            stretchOnce_ = optionDown;
            repaint();
        }
    };
    copyGhostFade_ = std::make_unique<FadeAmount>(*this);
    renderDrop_ = std::make_unique<ClipRenderDrop>(*this);
    handles_ = std::make_unique<ClipFadeGainHandles>(*this);
    handles_->addAnchors();
    setComponentID("timelineClipLaneArea");
    addTestModeProbe();
    setInterceptsMouseClicks(true, false);
    // Load-bearing, and invisible to every headless test: juce::grabKeyboardFocus() is a NO-OP on
    // a component that does not want focus, so without this the mouseDown() call below never moves
    // focus here — MainComponent::resolveEditSurface() then finds whatever had focus before,
    // falls through to EditSurface::Graph, and every per-surface verb (Cmd+X/C/V/D) plus this
    // class's own Delete/Escape/P go to the patch canvas instead of the clips the user just
    // clicked. GraphEditor and PianoRollComponent set the same flag for the same reason. The
    // focus-override tests (MainComponent::editSurfaceOverrideForTest_) bypass real focus
    // entirely, which is exactly why this hole survived until a user hit it — see
    // ClipLaneAcceptsKeyboardFocusSoSurfaceVerbsCanRoute for the guard that now pins it.
    setWantsKeyboardFocus(true);
    setTitle("Clips");
    setDescription("Timeline clips. Arrow keys step between clips.");
    audioFormats_.registerBasicFormats();
    // The production chooser, installed as the DEFAULT rather than called directly, so a test can
    // replace it wholesale (see setAudioFileChooser).
    audioFileChooser_ = [this](std::function<void(const juce::File&)> onChosen) {
        launchAudioFileChooser(std::move(onChosen));
    };
}

//==============================================================================
void TimelineClipLaneArea::setTimelineDoc(synth::TimelineDoc* doc) {
    doc_ = doc;
    enterExit_->clear(); // a new document: its clips are simply there
    refreshFromDoc();
}

// Re-derives the doc-backed truth via synth::ui::ClipSelectionModel::retainOnly. No timer anywhere
// in this class drives it — every call site above is an explicit doc-mutation notification.
void TimelineClipLaneArea::refreshFromDoc() {
    refreshKitRows();
    std::vector<synth::ClipId> alive;
    if (doc_ != nullptr) {
        for (const auto& track : doc_->getTracks())
            for (const auto& clip : track.clips)
                alive.push_back(clip.id);
    }
    selection_.retainOnly(alive);
    refreshKeyboardClip();
    // A range whose corner track was removed has no rows left to cover — drop it rather than keep
    // a selection nothing can paint or act on.
    if (range_.isActive() && (doc_ == nullptr || !range_.coveredRows(*doc_)))
        range_.clear();
    // A rename in flight over a clip this mutation removed has nothing left to commit to — drop
    // the editor rather than let a later Return call setClipName on a dead id.
    if (renameEditor_ != nullptr && (doc_ == nullptr || doc_->getClip(renamingClip_) == nullptr))
        finishRename(false);
    // The Split tool's hover line is doc geometry too: forget it rather than draw it against a
    // clip that may have moved or gone.
    clearToolPreviews();
    // Simplest-correct cache policy (see the class comment) — ANY doc change clears every
    // cached synth::PeaksFile::Data rather than diffing which assetRefs actually moved. Peaks
    // files are small, so the next paint's re-resolve+re-read is cheap; the alternative (per-ref
    // dirty tracking against a mutation we don't otherwise inspect) is not worth building yet.
    peaksCache_.clear();
    // Same policy, same reasoning, for the asset-existence cache and the raw-sample blocks (a re-recorded or
    // replaced file must show its new wave).
    assetExistsCache_.clear();
    assetSecondsCache_.clear();
    sampleCache_->clear();
    process_->forgetSampleRate();
    glideRestoredClips();
    if (doc_ != nullptr)
        process_->sync();
    repaint();
}

// MainComponent supplies this from the SAME resolution AudioClipStreamer::resolveAssetRef uses,
// re-pointed at the Peaks/ sidecar — see that method's comment and the class comment above.
void TimelineClipLaneArea::setPeaksResolver(std::function<juce::File(const juce::String&)> resolver) {
    peaksResolver_ = std::move(resolver);
    invalidatePeaksCache(); // a different resolver may resolve an already-cached ref differently
}

// MainComponent wires this to the audio file's header rate. Peaks buckets count FILE samples, so the
// rate that turns seconds into buckets is the file's, not the engine's.
void TimelineClipLaneArea::setAssetSampleRateResolver(std::function<double(const juce::String&)> resolver) {
    assetSampleRateResolver_ = std::move(resolver);
    invalidatePeaksCache(); // a different resolver may answer an already-cached ref differently
}

// MainComponent wires this to the same file resolution playback uses. See paintWaveformFromSamples.
void TimelineClipLaneArea::setAssetSamplesResolver(
    std::function<bool(const juce::String&, std::int64_t, int, juce::AudioBuffer<float>&)> resolver) {
    sampleCache_->setResolver(std::move(resolver));
    invalidatePeaksCache();
}

void TimelineClipLaneArea::invalidatePeaksCache() {
    peaksCache_.clear();
    sampleCache_->clear();
    process_->forgetSampleRate();
    // Cleared alongside — see setAssetExistsResolver's comment for why the two caches share
    // every clear point.
    assetExistsCache_.clear();
    assetSecondsCache_.clear();
    repaint();
}

// MainComponent wires this to `AudioClipStreamer::resolveAssetRef(assetRef) != juce::File()` — the
// SAME resolution playback and the peaks resolver (setPeaksResolver) use, just answering "does it
// exist" instead of handing back a File. The answer is cached per assetRef right alongside
// peaksCache_ so a repeated paint of the same (still missing) clip never re-stats the filesystem.
void TimelineClipLaneArea::setAssetExistsResolver(std::function<bool(const juce::String&)> resolver) {
    assetExistsResolver_ = std::move(resolver);
    invalidatePeaksCache(); // a different resolver may answer an already-cached ref differently
}

// Themed Metrics::timelineTrackRowHeight with TimelineTrackHeaderComponent::kRowHeight as the
// headless fallback (see that constant's comment) — the same dynamic_cast<AppLookAndFeel*> pattern
// every other timeline component uses.
int TimelineClipLaneArea::getRowHeight() const {
    int base = TimelineTrackHeaderComponent::kRowHeight;
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        base = lf->getTheme().metrics.timelineTrackRowHeight;
    // Vertical zoom: the shared scale keeps this in lock-step with the header column's rows
    // (TimelinePanelComponent::layoutTrackHeaders applies the same factor).
    return std::max(8, (int)std::llround((double)base * viewState_.rowHeightScale));
}

// A track's own height (Track::heightScale, or the drag preview) rides on top of the shared zoom, so
// it enters the one layout as that track's row-height override. A fixed override (the Unassigned
// section row) wins: that row is not a clip row to resize.
TimelineRowLayout TimelineClipLaneArea::getRowLayout() const {
    if (doc_ == nullptr)
        return TimelineRowLayout(0, getRowHeight(), trackExtraHeights_, trackRowHeightOverrides_);
    const auto& tracks = doc_->getTracks();
    const int rowHeight = getRowHeight();
    std::vector<int> overrides(tracks.size(), 0);
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (i < trackRowHeightOverrides_.size() && trackRowHeightOverrides_[i] != 0) {
            overrides[i] = trackRowHeightOverrides_[i];
            continue;
        }
        const double scale = tracks[i].id == heightPreviewTrack_ ? heightPreviewScale_ : tracks[i].heightScale;
        if (scale != 1.0)
            overrides[i] = std::max(8, (int)std::llround((double)rowHeight * scale));
    }
    std::vector<int> extras = trackExtraHeights_;
    for (size_t i = 0; i < tracks.size() && i < trackFoldFactors_.size(); ++i) {
        const float factor = trackFoldFactors_[i]; // a folder opening or closing over this member
        if (factor >= 1.0f)
            continue;
        const int base = overrides[i] > 0 ? overrides[i] : rowHeight;
        overrides[i] = factor <= 0.0f ? -1 : std::max(1, (int)std::lround((double)base * (double)factor));
        if (i < extras.size())
            extras[i] = (int)std::lround((double)extras[i] * (double)std::max(0.0f, factor));
    }
    return TimelineRowLayout((int)tracks.size(), rowHeight, extras, overrides);
}

void TimelineClipLaneArea::setTrackHeightPreview(synth::TrackId track, double scale) {
    heightPreviewTrack_ = track;
    heightPreviewScale_ = std::clamp(scale, synth::Track::kMinHeightScale, synth::Track::kMaxHeightScale);
    repaint();
}

void TimelineClipLaneArea::clearTrackHeightPreview() {
    heightPreviewTrack_ = {};
    repaint();
}

void TimelineClipLaneArea::setTrackExtraHeights(std::vector<int> extraHeights) {
    if (extraHeights == trackExtraHeights_)
        return;
    trackExtraHeights_ = std::move(extraHeights);
    repaint();
}

void TimelineClipLaneArea::setTrackFoldFactors(std::vector<float> factors) {
    if (factors == trackFoldFactors_)
        return;
    trackFoldFactors_ = std::move(factors);
    repaint();
}

void TimelineClipLaneArea::setTrackRowHeightOverrides(std::vector<int> rowHeights) {
    if (rowHeights == trackRowHeightOverrides_)
        return;
    trackRowHeightOverrides_ = std::move(rowHeights);
    repaint();
}

// The automation lane editors sit over the extra areas, and the Automation track's section row
// holds no clips: neither is this component's to answer. Returning false lets a click there reach
// whatever is on top (an editor) or the panel behind it, instead of starting a marquee or a draw.
bool TimelineClipLaneArea::hitTest(int x, int y) {
    if (!juce::Component::hitTest(x, y))
        return false;
    if (doc_ == nullptr)
        return true;
    const auto hit = getRowLayout().hitAtY(y + (int)std::llround(viewState_.trackScrollY));
    if (hit.trackIndex < 0)
        return true; // below the last track: empty lane space stays clickable (deselect, marquee)
    if (!hit.inClipRow)
        return false;
    const auto kind = doc_->getTracks()[(size_t)hit.trackIndex].kind;
    return kind != synth::TrackKind::Automation && kind != synth::TrackKind::Folder;
}

double TimelineClipLaneArea::currentBeatsPerBar() const { return synth::ui::beatsPerBarFor(transport_); }

double TimelineClipLaneArea::snappedBeatAt(double rawBeat) const {
    return viewState_.snapBeat(rawBeat, currentBeatsPerBar());
}

// What a created clip starts on, so a double-click always lands inside the bar/beat cell it was
// aimed at rather than the next one. Same grid every drag uses (TimelineViewState::divisionBeats).
double TimelineClipLaneArea::floorSnappedBeatAt(double rawBeat) const {
    return std::max(0.0, viewState_.floorToGrid(rawBeat, currentBeatsPerBar())); // Snap::Off passes through
}

// What the Draw tool's drag end uses so a drag that has crossed into a cell always includes that
// whole cell.
double TimelineClipLaneArea::ceilSnappedBeatAt(double rawBeat) const {
    return std::max(0.0, viewState_.ceilToGrid(rawBeat, currentBeatsPerBar())); // Snap::Off passes through
}

// When the grid is off there is no cell to fill, so this falls back to the same floor
// (kMinClipLengthBeats) every trim already uses.
double TimelineClipLaneArea::minDrawLengthBeats() const {
    const double division = viewState_.divisionBeats(currentBeatsPerBar());
    return division > 0.0 ? division : kMinClipLengthBeats;
}

std::optional<int> TimelineClipLaneArea::trackIndexAt(juce::Point<int> pos) const {
    if (doc_ == nullptr || pos.y < 0)
        return std::nullopt;
    // Same vertical-scroll offset rowBounds() subtracts — a hit test and a painted row must never
    // disagree about which track a y lands in.
    const int contentY = pos.y + (int)std::llround(viewState_.trackScrollY);
    // Only the clip row counts: a y in a track's extra (sub-lane) area belongs to no clip row.
    const auto hit = getRowLayout().hitAtY(contentY);
    if (hit.trackIndex < 0 || !hit.inClipRow)
        return std::nullopt; // below the last row: empty panel space, not a row
    return hit.trackIndex;
}

juce::Rectangle<int> TimelineClipLaneArea::rowBounds(const TimelineRowLayout& layout, int trackIndex) const {
    return {0, layout.trackTop(trackIndex) - (int)std::llround(viewState_.trackScrollY), getWidth(),
            layout.trackRowHeight(trackIndex)};
}

//==============================================================================
juce::Rectangle<int> TimelineClipLaneArea::computeClipRect(const TimelineViewState& viewState,
                                                           const TimelineRowLayout& layout, int trackIndex,
                                                           double startBeat, double lengthBeats) {
    const double x0 = viewState.beatToX(startBeat);
    const double x1 = viewState.beatToX(startBeat + lengthBeats);
    // Far off screen at full zoom a beat maps past what an int (and the sum of two) holds.
    constexpr double kFarPx = 1 << 29;
    const int left = (int)TimelineViewState::pixelOf(juce::jlimit(-kFarPx, kFarPx, x0));
    const int right = (int)TimelineViewState::pixelOf(juce::jlimit(-kFarPx, kFarPx, x1));
    return {left, layout.trackTop(trackIndex) - (int)std::llround(viewState.trackScrollY), std::max(right - left, 1),
            layout.trackRowHeight(trackIndex)};
}

juce::Rectangle<int> TimelineClipLaneArea::computeClipRect(const TimelineViewState& viewState, int trackIndex,
                                                           double startBeat, double lengthBeats, int rowHeight) {
    return computeClipRect(viewState, TimelineRowLayout(trackIndex + 1, rowHeight), trackIndex, startBeat, lengthBeats);
}

// Buckets count FILE samples, so the rate is the audio file's own: `peaks.sampleRate` when the
// caller filled it (findPeaksData does), else `sampleRate`, the transport rate a caller passes as the
// fallback (exactly like currentBeatsPerBar() does for the snap grid).
TimelineClipLaneArea::BucketRange TimelineClipLaneArea::bucketRangeForClip(const synth::PeaksFile::Data& peaks,
                                                                           double lengthBeats,
                                                                           double sourceStartSeconds, double bpm,
                                                                           double sampleRate) {
    BucketRange range;
    const double fileRate = peaks.sampleRate > 0.0 ? peaks.sampleRate : sampleRate;
    if (peaks.numChannels <= 0 || peaks.bucketSize <= 0 || fileRate <= 0.0)
        return range;

    const int totalBuckets = (int)(peaks.buckets.size() / (std::size_t)peaks.numChannels);
    if (totalBuckets <= 0)
        return range;

    const double secondsPerBeat = bpm > 0.0 ? 60.0 / bpm : 60.0 / kFallbackBpm;
    const double startSeconds = std::max(0.0, sourceStartSeconds);
    const double endSeconds = startSeconds + std::max(0.0, lengthBeats) * secondsPerBeat;

    const double startSample = startSeconds * fileRate;
    const double endSample = endSeconds * fileRate;

    int firstBucket = (int)std::floor(startSample / (double)peaks.bucketSize);
    int lastBucketExclusive = (int)std::ceil(endSample / (double)peaks.bucketSize);

    firstBucket = juce::jlimit(0, totalBuckets, firstBucket);
    lastBucketExclusive = juce::jlimit(firstBucket, totalBuckets, lastBucketExclusive);

    range.firstBucket = firstBucket;
    range.bucketCount = lastBucketExclusive - firstBucket;
    return range;
}

juce::Rectangle<int> TimelineClipLaneArea::getClipRect(synth::ClipId id) const {
    if (doc_ == nullptr)
        return {};
    const auto layout = getRowLayout();
    const auto& tracks = doc_->getTracks();
    for (int trackIndex = 0; trackIndex < (int)tracks.size(); ++trackIndex)
        for (const auto& clip : tracks[(size_t)trackIndex].clips)
            if (clip.id == id)
                return computeClipRect(viewState_, layout, trackIndex, clip.startBeat, clip.lengthBeats);
    return {};
}

std::vector<std::pair<synth::ClipId, juce::Rectangle<int>>> TimelineClipLaneArea::collectClipRects() const {
    std::vector<std::pair<synth::ClipId, juce::Rectangle<int>>> rects;
    if (doc_ == nullptr)
        return rects;
    const auto layout = getRowLayout();
    const auto& tracks = doc_->getTracks();
    for (int trackIndex = 0; trackIndex < (int)tracks.size(); ++trackIndex)
        for (const auto& clip : tracks[(size_t)trackIndex].clips)
            rects.emplace_back(clip.id,
                               computeClipRect(viewState_, layout, trackIndex, clip.startBeat, clip.lengthBeats));
    return rects;
}

std::optional<TimelineClipLaneArea::ClipHit> TimelineClipLaneArea::hitTestClip(juce::Point<int> pos) const {
    if (doc_ == nullptr)
        return std::nullopt;

    const auto layout = getRowLayout();
    const auto& tracks = doc_->getTracks();
    for (int trackIndex = 0; trackIndex < (int)tracks.size(); ++trackIndex) {
        for (const auto& clip : tracks[(size_t)trackIndex].clips) {
            const auto rect = computeClipRect(viewState_, layout, trackIndex, clip.startBeat, clip.lengthBeats);
            if (!rect.contains(pos))
                continue;

            ClipHit hit{clip.id, rect, ClipHit::Zone::Body};
            if (pos.x <= rect.getX() + kResizeEdgeZonePx)
                hit.zone = ClipHit::Zone::LeftEdge;
            else if (pos.x >= rect.getRight() - kResizeEdgeZonePx)
                hit.zone = ClipHit::Zone::RightEdge;
            return hit;
        }
    }
    return std::nullopt;
}

TimelineClipLaneArea::Geometry TimelineClipLaneArea::effectiveGeometryFor(const synth::Clip& clip) const {
    // The copy-drag guard has to match effectiveRowFor's EXACTLY: the two together decide where a
    // clip paints, and a copy-drag's promise is that the original does not move on ANY axis while
    // the ghosts do. Guarding only the row (as this did before) slid every original sideways under
    // the pointer, which reads as a move that also happens to be drawing outlines — the opposite
    // of what Alt means.
    if (dragMode_ == DragMode::Move && !copyDrag_ && !renderDrop_->active()) {
        for (const auto& origin : dragClips_)
            if (origin.id == clip.id) {
                // The length the drop commits: cut back to the end of the section placement the new start lands in.
                const double start = origin.originalStart + previewDeltaBeats_;
                return {start, doc_ != nullptr ? doc_->capToPlacementEnd(start, start + origin.lengthBeats) - start
                                               : origin.lengthBeats};
            }
    } else if (dragMode_ == DragMode::ResizeRight && activeClip_ == clip.id) {
        return {resizeOriginalStart_, previewLength_};
    } else if (const auto preview = resizePreviewFor(clip)) {
        return {preview->startBeat, preview->lengthBeats}; // a copy linked to the clip being resized
    }
    return {clip.startBeat, clip.lengthBeats};
}

// Except while a plain (non-copy) move drag is previewing a cross-track drop, in which case the
// whole dragged set previews one row delta down/up. A copy-drag deliberately does NOT move the
// original — its destination is drawn as a separate ghost (see paintDragGhosts).
int TimelineClipLaneArea::effectiveRowFor(synth::ClipId id, int trackIndex) const {
    // Same copyDrag_ guard as effectiveGeometryFor above, and it must stay the same — see there.
    if (dragMode_ != DragMode::Move || copyDrag_ || previewRowDelta_ == 0 || renderDrop_->active())
        return trackIndex;
    for (const auto& origin : dragClips_)
        if (origin.id == id)
            return trackIndex + previewRowDelta_;
    return trackIndex;
}

//==============================================================================
void TimelineClipLaneArea::paint(juce::Graphics& g) {
    if (doc_ == nullptr)
        return;

    const auto layout = getRowLayout();
    paintAutomationRows(g, layout);
    handles_->beginPaint();
    const auto& tracks = doc_->getTracks();
    // Group sizes once per paint, so a clip's link mark is a map lookup rather than a doc scan.
    linkGroupSizes_.clear();
    for (const auto& track : tracks)
        for (const auto& clip : track.clips)
            if (clip.linkGroup != 0)
                ++linkGroupSizes_[clip.linkGroup];
    for (int trackIndex = 0; trackIndex < (int)tracks.size(); ++trackIndex) {
        const auto& track = tracks[(size_t)trackIndex];
        if (layout.trackRowHeight(trackIndex) <= 0 || track.kind == synth::TrackKind::Folder)
            continue; // a folded-away member has no row, and a folder row holds no clips (its band is painted below)
        const auto bounds = rowBounds(layout, trackIndex);
        // Both of these paint UNDER the row's clips (a drop highlight is a backdrop, and a hint
        // only ever shows on a row that has none).
        if (trackIndex == fileDropRow_ ||
            std::find(fileDropOtherRows_.begin(), fileDropOtherRows_.end(), trackIndex) != fileDropOtherRows_.end())
            paintFileDropHighlight(g, bounds);
        else if (isShowingSoundOutline() && track.kind == synth::TrackKind::Audio)
            paintSoundDropOutline(g, bounds);
        if (track.clips.empty())
            paintEmptyRowHint(g, track, bounds);
        for (const auto& clip : track.clips) {
            const float fade = clipGlide_->alphaFor(clip.id.value); // Reduce Motion: a restored clip fades in
            if (fade < 1.0f)
                g.beginTransparencyLayer(fade);
            paintClip(g, clip, track, trackIndex, layout);
            if (fade < 1.0f)
                g.endTransparencyLayer();
        }
    }

    paintClipGhosts(g, layout);

    if (belowTracksHint_ || isShowingSoundOutline())
        paintBelowTracksStrip(g);

    paintKeyboardClipRing(g);

    for (const auto& strip : liveStrips_)
        paintLiveRecordingStrip(g, strip);

    // Tool affordances paint LAST, over the clips they describe.
    paintDragGhosts(g);
    renderDrop_->paint(g, layout);
    paintDrawGhost(g);
    paintSplitPreview(g);
    paintRange(g);

    if (dragMode_ == DragMode::Marquee)
        paintMarquee(g);
    limitHint_->paint(g);
    handles_->syncAnchors();
}

void TimelineClipLaneArea::paintClip(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track,
                                     int trackIndex, const TimelineRowLayout& layout) {
    const auto geometry = effectiveGeometryFor(clip);
    auto rect =
        computeClipRect(viewState_, layout, effectiveRowFor(clip.id, trackIndex), geometry.start, geometry.length);
    const auto restingRect = rect; // the notes glide relative to it (glidedNoteX)
    rect = drawnClipRect(clip.id, rect);
    const int rowHeight = rect.getHeight(); // the row it is drawn in (a dragged clip's target row)
    // Cull against the area being painted, in both directions: rows scrolled above or below the panel are laid out at
    // negative or far y, and drawing every note of every track made a scroll frame cost in proportion to the project.
    // The margin covers the selection outline drawn on the clip's edge.
    if (!rect.expanded(2).intersects(g.getClipBounds()))
        return;
    ++clipsPainted_;

    // Shapes are drawn through `shown`; `rect` keeps the clip's true extent for what maps time to pixels.
    const auto shown = paintableRect(rect, g.getClipBounds());

    const bool selected = selection_.contains(clip.id);
    // A clip is dimmed when EITHER its track or the clip itself is muted — the two flags are
    // independent in the model (see synth::Clip::muted) and OR together here for the same reason
    // they OR by omission at flatten time: both mean "you will not hear this". Read from the DOC,
    // never from a TimelineSnapshot, which no longer contains a muted clip at all.
    // A frozen track's clips drain toward the theme's accent and carry a hatch and a snowflake, as far in as its fade
    // is.
    const float frozen = TrackFreezeUi::amountOf(freezeUi_, track);
    const auto& themeColours = synth::theme::themeOf(*this).colors;
    const juce::Colour base = frozenClipColour(drawnClipColour(track, trackIndex, clip), themeColours.accent, frozen);
    const juce::Colour fill = selected ? base.brighter(0.15f) : base; // "slight fill lift" when selected

    const auto bodyBounds = shown.toFloat().reduced(1.0f);
    const juce::Colour bodyFill = fill.withAlpha(selected ? 0.85f : 0.65f);
    g.setColour(bodyFill);
    g.fillRoundedRectangle(bodyBounds, 3.0f);

    g.setColour(selected ? base.brighter(0.6f) : base.darker(0.3f));
    g.drawRoundedRectangle(bodyBounds, 3.0f, selected ? 2.0f : 1.0f);
    paintFrozenClipOverlay(g, bodyBounds, 3.0f, themeColours.textPrimary, frozen);

    // assetRef is the MIDI-vs-audio discriminator (see synth::Clip's own comment) — an
    // audio clip gets a waveform instead of the note preview below (its notes vector is empty in
    // every case this build produces, but the branch is on assetRef, not on emptiness, so intent
    // stays explicit even if that ever changes). An audio clip whose asset does not
    // currently resolve gets the missing-asset placeholder instead of an (impossible) waveform.
    if (!clip.assetRef.isEmpty()) {
        if (assetExists(clip.assetRef)) {
            process_->paintWaveform(g, clip, rect, restingRect,
                                    synth::theme::themeOf(*this).colors.bg1.overlaidWith(bodyFill));
        } else
            paintMissingAssetPlaceholder(g, clip, shown);
    } else if (rect.getWidth() > kMinWidthForNotePreview) {
        // Fixed white, not a theme token: these lines sit on `fill`, which is resolveTrackColour's
        // arbitrary per-track/per-user hue, not a theme colour — the contrast they need to read
        // against is unrelated to which app theme is active, only to that one clip's colour.
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        // During an edge drag the notes are the ones the drop will leave (the sizing rule), never the stored ones.
        const auto preview = resizePreviewFor(clip);
        const auto kitRows = noteRowsFor(track, clip); // a Drum Kit track draws its shown pads, not the pitch scale
        for (const auto& note : preview ? preview->notes : enterExit_->notesToDraw(clip, clipGlide_->isAnimating())) {
            const double noteStartBeat = geometry.start + note.startBeat; // notes are clip-relative
            const double x0 = glidedNoteX(clip.id, viewState_.beatToX(noteStartBeat), restingRect);
            const double x1 = glidedNoteX(clip.id, viewState_.beatToX(noteStartBeat + note.lengthBeats), restingRect);
            const auto nx0 = (float)juce::jlimit((double)shown.getX(), (double)shown.getRight(), x0);
            const auto nx1 = (float)juce::jlimit((double)shown.getX(), (double)shown.getRight(), x1);
            if (nx1 <= nx0)
                continue;

            float pitchFrac = 1.0f - (float)juce::jlimit(0, 127, note.pitch) / 127.0f;
            if (!kitRows.pitches.empty()) {
                const int row = kitRows.rowOf(note.pitch);
                if (row < 0)
                    continue; // a hidden pad's hit: no row, though it still plays
                pitchFrac = ((float)row + 0.5f) / (float)kitRows.pitches.size();
            }
            const float y = (float)rect.getY() + 2.0f + pitchFrac * (float)(rowHeight - 4);
            g.drawLine(nx0, y, nx1, y, 1.2f);
        }
    }

    const auto group = linkGroupSizes_.find(clip.linkGroup);
    const bool linked =
        (clip.linkGroup != 0 && group != linkGroupSizes_.end() && group->second > 1) || sectionFollowOf(clip).plays > 1;
    const auto markBounds = linked ? linkMarkBounds(rect) : juce::Rectangle<int>();
    if (rect.getWidth() > kMinWidthForName && clip.name.isNotEmpty()) {
        // Fixed black, not a theme token, for the same reason as the note-preview lines above: the
        // label sits on `fill` (an arbitrary per-track hue), so its contrast need is independent of
        // which app theme is active.
        g.setColour(juce::Colours::black.withAlpha(clip.muted ? kMutedClipLabelAlpha : 0.8f));
        g.setFont(juce::Font(11.0f));
        auto nameArea = rect.reduced(4, 2);
        nameArea.removeFromLeft(handles_->nameInset(rect, selected, clip)); // clear of the fade-in handle
        if (!markBounds.isEmpty())
            nameArea.setRight(markBounds.getX() - 2); // the name never runs under the link mark
        if (!clip.assetRef.isEmpty() && clip.pitchSemitones != 0.0) {
            // A shifted clip says so at its top right, so a pitch key or field never changes the sound unseen.
            const auto tag = synth::clipPitchText(clip.pitchSemitones);
            const int tagWidth = (int)std::ceil(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), tag)) + 2;
            nameArea.setRight(std::min(nameArea.getRight(), handles_->labelRight(rect, selected, clip) - 2));
            if (nameArea.getWidth() > tagWidth + kMinWidthForName / 2) {
                g.drawText(tag, nameArea.removeFromRight(tagWidth), juce::Justification::topRight, false);
                nameArea.removeFromRight(4);
            }
        }
        g.drawText(synth::clipLabelOf(track, clip), nameArea, juce::Justification::topLeft, true);
    }
    if (!markBounds.isEmpty() && markBounds.intersects(g.getClipBounds()))
        paintLinkMark(g, rect, clipColours_->muteStates.clipMuted(track.id, clip));
    handles_->paintOver(g, clip, track, rect, selected);
    if (clip.id == activeClip_)
        paintSizingReadout(g, shown);
}

juce::String TimelineClipLaneArea::emptyRowHintFor(synth::TrackKind kind) {
    switch (kind) {
    case synth::TrackKind::Midi:
        return juce::String::fromUTF8(kMidiEmptyRowHint);
    case synth::TrackKind::Audio:
        return juce::String::fromUTF8(kAudioEmptyRowHint);
    case synth::TrackKind::Folder:
    case synth::TrackKind::Automation:
        break; // nothing to author on an automation row — its points come from a lane editor
    }
    return {};
}

juce::String TimelineClipLaneArea::getEmptyRowHintForTest(int trackIndex) const {
    if (doc_ == nullptr || !juce::isPositiveAndBelow(trackIndex, (int)doc_->getTracks().size()))
        return {};
    const auto& track = doc_->getTracks()[(std::size_t)trackIndex];
    return track.clips.empty() ? emptyRowHintFor(track.kind) : juce::String();
}

// Static paint straight from doc state — no timer, no animation.
void TimelineClipLaneArea::paintEmptyRowHint(juce::Graphics& g, const synth::Track& track,
                                             juce::Rectangle<int> bounds) {
    const auto text = emptyRowHintFor(track.kind);
    if (text.isEmpty() || bounds.getHeight() < kMinRowHeightForHint)
        return;

    const juce::Font font{juce::FontOptions(kHintFontHeight)};
    if ((float)bounds.getWidth() < juce::GlyphArrangement::getStringWidth(font, text) + 2.0f * (float)kHintPaddingPx)
        return; // too narrow to read — drop the line rather than truncate it

    // Theme token via the same dynamic_cast<AppLookAndFeel*> pattern getRowHeight() uses, with
    // Theme::Colors::textMuted's own default when headless.
    const juce::Colour colour = synth::theme::themeOf(*this).colors.textMuted;

    g.setColour(colour.withAlpha(0.75f));
    g.setFont(font);
    g.drawText(text, bounds.reduced(kHintPaddingPx, 0), juce::Justification::centred, false);
}

void TimelineClipLaneArea::paintFileDropHighlight(juce::Graphics& g, juce::Rectangle<int> bounds) {
    const juce::Colour accent = synth::theme::themeOf(*this).colors.accent;

    g.setColour(accent.withAlpha(0.15f));
    g.fillRect(bounds);
    g.setColour(accent.withAlpha(0.7f));
    g.drawRect(bounds, 2);
}

void TimelineClipLaneArea::paintSoundDropOutline(juce::Graphics& g, juce::Rectangle<int> bounds) {
    g.setColour(synth::theme::themeOf(*this).colors.accent.withAlpha(0.35f));
    g.drawRect(bounds.reduced(1), 1);
}

void TimelineClipLaneArea::paintBelowTracksStrip(juce::Graphics& g) {
    const auto strip = belowTracksStrip();
    if (strip.isEmpty())
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const float radius = theme.metrics.cornerRadiusSmall;
    if (belowTracksHint_) {
        g.setColour(theme.colors.accent.withAlpha(0.15f));
        g.fillRoundedRectangle(strip.toFloat(), radius);
    }
    g.setColour(theme.colors.accent.withAlpha(belowTracksHint_ ? 0.7f : 0.35f));
    g.drawRoundedRectangle(strip.toFloat().reduced(0.5f), radius, belowTracksHint_ ? 2.0f : theme.metrics.borderWidth);
    g.setColour(belowTracksHint_ ? theme.colors.textPrimary : theme.colors.textMuted);
    g.setFont(juce::Font{juce::FontOptions(kHintFontHeight)});
    g.drawText(belowTracksMidi_ ? "New MIDI track" : "New audio track", strip, juce::Justification::centred, false);
}

void TimelineClipLaneArea::paintMarquee(juce::Graphics& g) {
    if (marqueeRect_.isEmpty())
        return;

    // SAME token recipe as GraphEditor's module-marquee band (GraphEditor.cpp
    // GraphEditor::Content::paint, "Marquee selection band", issue #156) and
    // PianoRollComponent::paintMarquee: accent fill at low alpha + a brighter accent border at the
    // theme's guideLineWidth. Previously a flat white at low alpha — indistinguishable from the
    // module marquee's own placeholder look before it too was themed, and nearly invisible on a
    // light theme. Keeping all three on one recipe means a theme change (or a user accent
    // override) moves all three marquees together rather than leaving one behind.
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    const juce::Colour accentColour = synth::theme::themeOf(*this).colors.accent;
    const float lineWidth = lf != nullptr ? lf->getTheme().metrics.guideLineWidth : 1.5f;

    const auto bandF = marqueeRect_.toFloat();
    g.setColour(accentColour.withAlpha(0.12f));
    g.fillRect(bandF);
    g.setColour(accentColour.withAlpha(0.80f));
    g.drawRect(bandF, lineWidth);
}

} // namespace synth::ui
