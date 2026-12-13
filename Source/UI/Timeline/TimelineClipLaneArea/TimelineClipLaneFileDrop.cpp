// TimelineClipLaneFileDrop.cpp
//
// Files dropped from the OS (and Sounds dragged from the sidebar, which arrive the same way): an audio file lands on an
// audio row, a MIDI file on a MIDI row, and either one on the strip under the last track makes new tracks. The lane
// only says what was dropped where; its owner imports it.

#include "TimelineClipLaneArea.h"
#include "UI/Timeline/TrackFreezeUi.h"

namespace synth::ui {

namespace {
bool isMidiFile(const juce::File& file) { return file.hasFileExtension("mid;midi"); }
} // namespace

bool TimelineClipLaneArea::isReadableAudioFile(const juce::File& file) const {
    return audioFormats_.findFormatForFileExtension(file.getFileExtension()) != nullptr;
}

// The first file of either kind with an owner to take it; its kind decides which rows accept the whole drop.
juce::File TimelineClipLaneArea::firstDroppableFileIn(const juce::StringArray& files) const {
    for (const auto& path : files) {
        const juce::File file(path);
        if (isReadableAudioFile(file) || (onMidiFileDropped && isMidiFile(file)))
            return file;
    }
    return {};
}

// A row takes only its own kind of file (an Automation or Folder row neither), and a frozen one none.
int TimelineClipLaneArea::dropRowFor(const juce::StringArray& files, int x, int y) const {
    const auto file = firstDroppableFileIn(files);
    if (doc_ == nullptr || file == juce::File())
        return -1;
    const auto row = trackIndexAt({x, y});
    if (!row)
        return -1;
    const auto& track = doc_->getTracks()[(std::size_t)*row];
    const auto kind = isMidiFile(file) ? synth::TrackKind::Midi : synth::TrackKind::Audio;
    return track.kind == kind && !track.freeze.active() ? *row : -1;
}

void TimelineClipLaneArea::setFileDropRow(int row) {
    if (row == fileDropRow_)
        return; // repaint ONLY on a row change — a drag reports every pixel of movement
    const auto layout = getRowLayout();
    const int previous = fileDropRow_;
    fileDropRow_ = row;
    if (previous >= 0)
        repaint(rowBounds(layout, previous));
    if (fileDropRow_ >= 0)
        repaint(rowBounds(layout, fileDropRow_));
}

bool TimelineClipLaneArea::isInterestedInFileDrag(const juce::StringArray& files) {
    return firstDroppableFileIn(files) != juce::File();
}

// The empty space under the last track (or the whole area when there are no tracks): a drop there makes new tracks. It
// needs an owner's callback, so a lane area with none shows no hint and takes no drop there.
bool TimelineClipLaneArea::isBelowTracks(juce::Point<int> pos) const {
    return doc_ != nullptr && (onAudioFileDroppedBelowTracks || onMidiFileDropped) && pos.y >= 0 &&
           pos.y + (int)std::llround(viewState_.trackScrollY) >= getRowLayout().totalHeight();
}

juce::Rectangle<int> TimelineClipLaneArea::belowTracksStrip() const {
    if (doc_ == nullptr)
        return {};
    constexpr int kInset = 3;
    const int top = getRowLayout().totalHeight() - (int)std::llround(viewState_.trackScrollY);
    return juce::Rectangle<int>(kInset, top + kInset, getWidth() - 2 * kInset, getRowHeight() - 2 * kInset)
        .getIntersection(getLocalBounds());
}

// `midi` picks the strip's words: the kind of track the drop would make.
void TimelineClipLaneArea::setBelowTracksHint(bool on, bool midi) {
    if (on == belowTracksHint_ && midi == belowTracksMidi_)
        return;
    belowTracksHint_ = on;
    belowTracksMidi_ = midi;
    repaint(belowTracksStrip());
}

void TimelineClipLaneArea::fileDragMove(const juce::StringArray& files, int x, int y) {
    const auto file = firstDroppableFileIn(files);
    const bool midi = isMidiFile(file);
    const bool takes = midi || (file != juce::File() && onAudioFileDroppedBelowTracks);
    setFileDropRow(dropRowFor(files, x, y));
    const bool below = takes && isBelowTracks({x, y});
    setBelowTracksHint(below, below && midi);
}

void TimelineClipLaneArea::fileDragExit(const juce::StringArray& files) {
    juce::ignoreUnused(files);
    setFileDropRow(-1);
    setBelowTracksHint(false, false);
}

void TimelineClipLaneArea::filesDropped(const juce::StringArray& files, int x, int y) {
    const auto file = firstDroppableFileIn(files);
    const bool below = file != juce::File() && isBelowTracks({x, y});
    const int row = dropRowFor(files, x, y);
    setFileDropRow(-1);
    setBelowTracksHint(false, false);
    if (file == juce::File() || doc_ == nullptr)
        return;

    if (const auto frozenRow = trackIndexAt({x, y}); frozenRow && !below && row < 0)
        TrackFreezeUi::refuseEdit(freezeUi_, *doc_,
                                  doc_->getTracks()[(std::size_t)*frozenRow].id); // says why it ignores the drop
    const double startBeat = floorSnappedBeatAt(viewState_.xToBeat((double)x));
    std::optional<synth::TrackId> track;
    if (row >= 0)
        track = doc_->getTracks()[(std::size_t)row].id;
    else if (!below)
        return;
    if (isMidiFile(file))
        onMidiFileDropped(track, startBeat, file);
    else if (track.has_value() && onAudioFileDropped)
        onAudioFileDropped(*track, startBeat, file);
    else if (!track.has_value() && onAudioFileDroppedBelowTracks)
        onAudioFileDroppedBelowTracks(startBeat, file);
}

} // namespace synth::ui
