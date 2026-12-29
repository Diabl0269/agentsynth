// PianoRollComponent — the scale-assist panel: opening/closing its slide-in animation, pushing the
// active MusicalScale context down into the roll's visible-pitch filtering, and the panel's
// Generate-random-notes action, and the fade a scale or key change runs instead of popping
// (docs/timeline/scale-assist.md). The class itself is declared in PianoRollComponent.h; sibling PianoRoll<Concern>.cpp
// units in this directory hold the rest (construction/geometry, painting, edit tools, audition, clipboard, mouse,
// zoom).

#include "PianoRollComponent.h"
#include "UI/PianoRoll/NoteGlide.h"
#include "UI/PianoRoll/NoteOverrideGlide.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"

#include "AppUndoManager.h"
#include "Music/NoteNames.h"
#include "Music/SongKey.h"
#include "PianoRollFixes.h"
#include "PianoRollInternal.h"
#include "Timeline/FitToKey.h"
#include "Timeline/ScaleNoteGenerator.h"
#include "Transport/TransportService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/PianoRoll/VelocityLane/PianoRollVelocityLane.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

//==============================================================================
// ---- Scale assist panel ----

namespace {
// The roll's own "was the panel open" flag — the panel's user scales persist under their OWN key
// (ScaleAssistPanel.h's kUserScalesPropertyKey), set directly via setPropertiesFile below.
constexpr const char* kScalePanelVisiblePropertyKey = "pianoRollScalePanelVisible";
} // namespace

void PianoRollComponent::setPropertiesFile(juce::PropertiesFile* props) {
    propertiesFile_ = props;
    scalePanel_.setPropertiesFile(props);
    const bool visible = props != nullptr && props->getBoolValue(kScalePanelVisiblePropertyKey, false);
    // A restore must never itself look like the panel sliding open.
    setScalePanelVisible(visible, /*animate=*/false);
    // The velocity strip's remembered visibility (absent = shown). Without a properties file the
    // current, session-only state is kept.
    if (props != nullptr) {
        // The stacked lanes as last left; without them, one Velocity lane at the remembered strip height.
        const int height = props->getIntValue(detail::velocityLaneHeightKey(), PianoRollVelocityLane::kDefaultHeight);
        auto lanes = ControllerLaneSet::fromString(props->getValue(detail::controllerLanesKey()),
                                                   PianoRollVelocityLane::kMinHeight);
        if (lanes.size() == 0)
            lanes = ControllerLaneSet({{ControllerLaneSet::kVelocity, height}});
        velocityLane_->restoreLanes(lanes);
        setVelocityLaneHeight(velocityLane_->desiredHeight());
        // Like the scale panel, a restore lands at once.
        setVelocityLaneVisible(props->getBoolValue(detail::velocityLaneVisibleKey(), true), /*animate=*/false);
    }
}

void PianoRollComponent::setScalePanelVisible(bool visible, bool animate) {
    if (scalePanelVisible_ == visible)
        return; // restoring the same state (a fresh PropertiesFile's default, or a repeat toggle) costs nothing
    scalePanelVisible_ = visible;
    syncHeaderChipStates();
    if (propertiesFile_ != nullptr) {
        propertiesFile_->setValue(kScalePanelVisiblePropertyKey, visible);
        propertiesFile_->saveIfNeeded();
    }

    // The tween starts from WHEREVER the slide is right now — a mid-flight toggle reverses from
    // there rather than jumping to an extreme first (see getScalePanelAnimFromForTest).
    scalePanelAnimFrom_ = scalePanelOpenProgress_;
    scalePanelAnimTo_ = visible ? 1.0f : 0.0f;
    if (visible)
        scalePanel_.setVisible(true); // shown for the WHOLE open-or-close slide; hidden again only
                                      // once a CLOSE finishes (finishScalePanelAnimation)

    if (!animate || !isShowing()) {
        // No VBlank reaches an off-screen component (headless tests, or a restore before the
        // window exists), and a persisted restore must never play a slide at all (see the class
        // comment on setPropertiesFile) — either way, land on the target immediately.
        finishScalePanelAnimation();
        return;
    }

    if (!scalePanelVblankUpdater_.has_value())
        scalePanelVblankUpdater_.emplace(this);
    const float from = scalePanelAnimFrom_;
    const float to = scalePanelAnimTo_;
    scalePanelAnim_.start(
        *scalePanelVblankUpdater_, kScalePanelAnimMs, synth::ui::easeInOutCubic,
        [this, from, to](float t) { applyScalePanelOpenProgress(from + (to - from) * t); },
        [this] { finishScalePanelAnimation(); });
}

void PianoRollComponent::applyScalePanelOpenProgress(float progress) {
    scalePanelOpenProgress_ = juce::jlimit(0.0f, 1.0f, progress);
    resized(); // leftGutterWidth() just moved — re-carve the panel/keys-column/grid split again
    repaint();
    // leftGutterWidth() genuinely moves EVERY frame of the slide, and that IS the roll's horizontal
    // mapping (beatToX/xToBeat offset by it) — the same seam a wheel zoom/scroll already fires.
    // TimelinePanelComponent's wiring re-issues the ruler's mapping-override offset from this, so
    // the ruler's ticks/hit-testing track the slide rather than only its two endpoints.
    if (onHorizontalViewChanged)
        onHorizontalViewChanged();
}

void PianoRollComponent::setScalePanelOpenProgressForTest(float progress) { applyScalePanelOpenProgress(progress); }

void PianoRollComponent::finishScalePanelAnimation() {
    if (scalePanelVblankUpdater_.has_value())
        scalePanelAnim_.stop(*scalePanelVblankUpdater_);
    applyScalePanelOpenProgress(scalePanelAnimTo_); // pin the EXACT end value
    if (!scalePanelVisible_)
        scalePanel_.setVisible(false); // closed at rest — gone only once the slide is actually done
}

void PianoRollComponent::toggleScalePanel() { setScalePanelVisible(!scalePanelVisible_); }

// The clip's own key, or the song key it follows (a clip with no scale of its own follows). The transport is read
// at every call rather than cached, so a transport wired after the clip opened is still seen.
synth::ResolvedClipKey PianoRollComponent::resolvedKeyForOpenClip() const {
    const auto songKey = transport_ != nullptr ? transport_->getDocumentState().songKey : std::nullopt;
    const auto* clip = clipId_.isValid() && doc_ != nullptr ? doc_->getClip(clipId_) : nullptr;
    return clip != nullptr ? synth::resolveClipKey(*clip, songKey) : synth::ResolvedClipKey{};
}

// The key in force: what highlighting, snapping, Generate, quantise and the range picker use. Never a write
// source: writes take the clip's OWN scale, or a following clip would silently freeze the song key as its own.
std::optional<synth::MusicalScale> PianoRollComponent::activeScaleForOpenClip() const {
    return resolvedKeyForOpenClip().key;
}

// The transport poll's hook: only a following clip whose shown key is stale is re-shown, so a steady song key costs
// one comparison and never closes the custom-scale editor.
void PianoRollComponent::refreshSongKey() {
    fixes_->songKeyMayHaveChanged();
    const auto resolved = resolvedKeyForOpenClip();
    if (!clipId_.isValid() || !resolved.following)
        return;
    if (synth::sameKey(scalePanel_.getSelectedScale(), resolved.key) && scalePanel_.isFollowingSongKey())
        return;
    restoreScaleForOpenClip();
    repaint();
}

void PianoRollComponent::pushScaleContextFromClip() {
    const auto scale = activeScaleForOpenClip();
    if (scale.has_value()) {
        const synth::MusicalScale resolved = *scale;
        setScaleContext([resolved](int pitch) { return resolved.contains(pitch); }, isScaleFilterOn());
    } else {
        setScaleContext({}, false);
    }
    fixes_->refresh(); // a new key changes what fits it
}

void PianoRollComponent::restoreScaleForOpenClip() {
    // setSelection fires no callback: this reflects what the doc holds, it is not a user edit.
    const auto resolved = resolvedKeyForOpenClip();
    scalePanel_.setSongKey(transport_ != nullptr ? transport_->getDocumentState().songKey : std::nullopt);
    scalePanel_.setSelection(resolved.key, isScaleFilterOn(), resolved.following);
    // The saved range wins over the band's shift for a root change, so a song-key change never rewrites it.
    const auto* clip = clipId_.isValid() && doc_ != nullptr ? doc_->getClip(clipId_) : nullptr;
    scalePanel_.showClipRange(clip != nullptr ? clip->noteRange : std::nullopt);
    pushScaleContextFromClip();
}

// The one write path for the clip's scale: through the doc (so it is saved, marks the project
// changed and survives a restart) and as an undo step. It must be an undo step: every timeline undo
// restores a whole-document snapshot, so a scale change made outside the undo stack would be
// silently reverted by undoing an earlier note edit.
// `carryRange` (an own key was picked): a clip with a saved range gets the band as the panel shifted it for the new
// root, inside this same step, so one undo restores key and range together. A clip with none stays without one.
void PianoRollComponent::commitClipScale(std::optional<synth::MusicalScale> scale, bool pitchVisibilityOn,
                                         bool carryRange) {
    if (doc_ == nullptr || !clipId_.isValid())
        return;
    const auto id = clipId_;
    const std::pair<int, int> shown{scalePanel_.getMinPitchSelection(), scalePanel_.getMaxPitchSelection()};
    auto mutate = [this, id, scale = std::move(scale), pitchVisibilityOn, carryRange, shown] {
        doc_->setClipScale(id, scale, pitchVisibilityOn);
        const auto* clip = doc_->getClip(id);
        if (carryRange && clip != nullptr && clip->noteRange.has_value())
            doc_->setClipNoteRange(id, shown);
    };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    pushScaleContextFromClip();
}

void PianoRollComponent::quantisePitchesToScale(const synth::MusicalScale& scale) {
    if (doc_ == nullptr || !clipId_.isValid())
        return;
    const auto* clip = doc_->getClip(clipId_);
    if (clip == nullptr)
        return;

    // Selected notes if any; every note in the clip otherwise — the same "or all notes when
    // nothing is selected" contract the Q button's Shift+click quantise follows.
    const auto ids = synth::fitToKeyTargets(*clip, selection_.getSelected());
    if (ids.empty())
        return;

    auto mutate = [this, ids, scale] { synth::fitNotesToKey(*doc_, ids, scale); };
    // recordTimelineChange itself pushes no undo step when the mutation changed nothing (every
    // note already in scale) — the "no-op pushes nothing" half of the contract needs no extra
    // code here.
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();

    // Selection is deliberately left untouched: this only ever moves pitches.
    repaint();
}

bool PianoRollComponent::quantisePitchesToActiveScale() {
    if (fixes_->press(HeaderButtonId::QuantisePitches))
        return true;
    if (!isPitchQuantiseEnabled())
        return false;
    const auto scale = activeScaleForOpenClip();
    if (!scale.has_value())
        return false;
    // By value (see activeScaleForOpenClip): quantisePitchesToScale mutates the doc, so the scale it
    // is handed must not be a reference into the clip.
    quantisePitchesToScale(*scale);
    return true;
}

bool PianoRollComponent::isPitchQuantiseEnabled() const {
    if (doc_ == nullptr || !clipId_.isValid())
        return false;
    if (!activeScaleForOpenClip().has_value())
        return false; // "No scale" has nothing to quantise INTO — a no-op, not an identity pass
    const auto* clip = doc_->getClip(clipId_);
    return clip != nullptr && !clip->notes.empty();
}

void PianoRollComponent::generateRandomNotesIntoClip(const synth::MusicalScale* scale, int minPitch, int maxPitch,
                                                     juce::Random& rng, bool addToExisting) {
    if (doc_ == nullptr || !clipId_.isValid())
        return;
    const auto* clip = doc_->getClip(clipId_);
    if (clip == nullptr)
        return;

    // The RAW division, ignoring the on/off toggle (the same "clean up notes drawn free-hand"
    // reasoning isQuantiseEnabled documents), falling back to a sixteenth when that division is
    // Off/0 — generation always wants a concrete grid step to place notes on.
    double gridBeats = viewState_.divisionBeatsRaw(currentBeatsPerBar());
    if (gridBeats <= 0.0)
        gridBeats = 0.25;

    auto notes = synth::generateRandomNotes(clip->lengthBeats, gridBeats, minPitch, maxPitch, scale, rng);

    if (addToExisting) {
        // OVERLAY. Duplicate suppression is by exact (pitch, startBeat), which is precisely the key
        // a re-run collides on: generation walks the same grid steps every time, so without this a
        // second Generate would stack unison notes at the same offsets — invisible in the roll (one
        // rect drawn over another) and unclickable apart. A note at the same start but a DIFFERENT
        // pitch is a chord and is kept; different lengths at the same (pitch, start) are still the
        // same note as far as the user can tell, so the incoming one is dropped rather than merged.
        const auto isDuplicate = [clip](const synth::MidiNote& candidate) {
            for (const auto& existing : clip->notes)
                if (existing.pitch == candidate.pitch && std::abs(existing.startBeat - candidate.startBeat) < 1.0e-9)
                    return true;
            return false;
        };
        notes.erase(std::remove_if(notes.begin(), notes.end(), isDuplicate), notes.end());
    }

    // ONE mutation either way — the difference is only whether it starts by clearing. Replace means
    // undo restores the old contents in a single step rather than unwinding a clear-then-paste; add
    // means the existing notes were never touched, so undo just removes what was added.
    const bool clearFirst = !addToExisting;
    std::vector<synth::NoteId> newIds;
    auto mutate = [this, notes, clearFirst, &newIds] {
        if (clearFirst)
            doc_->clearNotes(clipId_);
        newIds.clear();
        for (const auto& note : notes)
            if (const auto id = doc_->addNote(clipId_, note); id.isValid())
                newIds.push_back(id);
    };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();

    // Only the notes that were actually ADDED — which is what makes "generate again" reviewable: the
    // selection is the diff, not the whole clip.
    selection_.setSelection(newIds);
    repaint();
}

synth::ui::NotePaint PianoRollComponent::resolveNoteColourFor(int pitch, int velocity, bool selected,
                                                              bool muted) const {
    // Fallback discipline matches every other paint helper in this file: no AppLookAndFeel means no
    // theme to read, so the resolver gets a plain default-constructed Colors rather than reaching
    // into a null LookAndFeel.
    synth::theme::Colors colors;
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        colors = lf->getTheme().colors;
    const auto overrides = noteColours_ != nullptr ? noteColours_->drawn() : synth::ui::NoteColourOverrides();
    const bool outOfScale = (bool)isInScale_ && !isInScale_(pitch);
    // A scale change fading: the tint is blended between the in-scale and out-of-scale looks by how far it has got.
    if (scaleFade_.active) {
        const float out = shownRowFor(pitch).out;
        const auto in = synth::ui::resolveNoteColour(colors, pitch, velocity, selected, muted, false, overrides);
        const auto off = synth::ui::resolveNoteColour(colors, pitch, velocity, selected, muted, true, overrides);
        return {in.fill.interpolatedWith(off.fill, out), in.border.interpolatedWith(off.border, out)};
    }
    return synth::ui::resolveNoteColour(colors, pitch, velocity, selected, muted, outOfScale, overrides);
}

synth::ui::NotePaint PianoRollComponent::notePaintFor(const synth::MidiNote& note) const {
    return resolveNoteColourFor(note.pitch, note.velocity, selection_.contains(note.id), note.muted);
}

juce::String PianoRollComponent::keyLabelFor(int pitch, KeyLabelMode mode, int rowHeightPx) {
    if (pitch < 0 || pitch > 127)
        return {};
    const int pitchClass = ((pitch % 12) + 12) % 12;
    // Below the readability floor, or in OctavesOnly, only the C rows get a label at all — the
    // pre-scale-feature behaviour.
    if (rowHeightPx < 9 || mode == KeyLabelMode::OctavesOnly) {
        if (pitchClass != 0)
            return {};
        return synth::noteNameWithOctave(pitch);
    }
    return synth::noteNameWithOctave(pitch);
}

juce::Rectangle<int> PianoRollComponent::gridRegion() const noexcept {
    const int gutter = leftGutterWidth();
    return {gutter, canvasTop(), std::max(0, getWidth() - gutter), std::max(0, canvasBottom() - canvasTop())};
}

juce::Rectangle<int> PianoRollComponent::computeNoteRect(double absStartBeat, double absLengthBeats, int pitch) const {
    const double x0 = beatToX(absStartBeat);
    const double x1 = beatToX(absStartBeat + absLengthBeats);
    const int left = (int)std::llround(x0);
    const int right = (int)std::llround(x1);
    return {left, yForPitch(pitch), std::max(right - left, 1), (int)pixelsPerSemitone_};
}

juce::Rectangle<int> PianoRollComponent::getNoteRect(synth::NoteId id) const {
    if (doc_ == nullptr || !clipId_.isValid())
        return {};
    const auto* clip = doc_->getClip(clipId_);
    if (clip == nullptr)
        return {};
    for (const auto& note : clip->notes)
        if (note.id == id)
            return computeNoteRect(clip->startBeat + note.startBeat, note.lengthBeats, note.pitch);
    return {};
}

std::vector<std::pair<synth::NoteId, juce::Rectangle<int>>> PianoRollComponent::collectNoteRects() const {
    std::vector<std::pair<synth::NoteId, juce::Rectangle<int>>> rects;
    if (doc_ == nullptr || !clipId_.isValid())
        return rects;
    const auto* clip = doc_->getClip(clipId_);
    if (clip == nullptr)
        return rects;
    for (const auto& note : clip->notes)
        rects.emplace_back(note.id, computeNoteRect(clip->startBeat + note.startBeat, note.lengthBeats, note.pitch));
    return rects;
}

std::optional<PianoRollComponent::NoteHit> PianoRollComponent::hitTestNote(juce::Point<int> pos) const {
    if (doc_ == nullptr || !clipId_.isValid())
        return std::nullopt;
    const auto* clip = doc_->getClip(clipId_);
    if (clip == nullptr)
        return std::nullopt;

    for (const auto& note : clip->notes) {
        const auto rect = computeNoteRect(clip->startBeat + note.startBeat, note.lengthBeats, note.pitch);
        if (!rect.contains(pos))
            continue;
        NoteHit hit{note.id, rect, pos.x >= rect.getRight() - kResizeZonePx};
        return hit;
    }
    return std::nullopt;
}

double PianoRollComponent::currentBeatsPerBar() const { return synth::ui::beatsPerBarFor(transport_); }

double PianoRollComponent::currentGridBeats() const { return viewState_.divisionBeats(currentBeatsPerBar()); }

double PianoRollComponent::drawnGridBeats() const { return viewState_.divisionBeatsRaw(currentBeatsPerBar()); }

double PianoRollComponent::snappedBeatAt(double rawBeat) const {
    return viewState_.snapBeat(rawBeat, currentBeatsPerBar());
}

double PianoRollComponent::resizePreviewLengthFor(const NoteOrigin& origin) const noexcept {
    // The grabbed note takes the pointer's own value verbatim: snapping, the grid floor and the Cmd
    // bypass have all already been applied to it, and re-deriving it here from the delta could
    // disagree by a rounding step with what the mouse is on.
    if (origin.id == activeNote_)
        return previewLength_;
    // Everyone else: their OWN original length plus the shared delta, floored so a shortening drag
    // can never invert a note. The floor is the editor's absolute minimum rather than the grid — a
    // note already shorter than one division must not get LONGER because the group was trimmed.
    return std::max(origin.lengthBeats + previewLengthDelta_, kMinNoteLengthBeats);
}

PianoRollComponent::NoteGeometry PianoRollComponent::effectiveGeometryFor(const synth::MidiNote& note) const {
    // A copy drag leaves the originals exactly where they are; only the ghost (paintCopyGhosts) moves.
    if (dragMode_ == DragMode::Move && !copyDrag_) {
        for (const auto& origin : dragNotes_)
            if (origin.id == note.id)
                return {origin.startBeat + previewDeltaBeats_, origin.lengthBeats,
                        rowShiftedPitch(origin.pitch, previewDeltaPitch_), origin.velocity};
    } else if (dragMode_ == DragMode::Resize) {
        // Every note the gesture snapshotted, not just the grabbed one — a resize inside a
        // multi-selection previews the whole group by the shared delta (see resizeNotes_).
        for (const auto& origin : resizeNotes_)
            if (origin.id == note.id)
                return {note.startBeat, resizePreviewLengthFor(origin), note.pitch, note.velocity};
    } else if (dragMode_ == DragMode::VelocityScrub) {
        for (const auto& origin : dragNotes_)
            if (origin.id == note.id)
                return {note.startBeat, note.lengthBeats, note.pitch,
                        juce::jlimit(1, 127, origin.velocity + previewDeltaVelocity_)};
    }
    // A velocity-strip gesture's live value (see PianoRollVelocity.cpp) — so the note recolours
    // while its stick is dragged, through the same resolveNoteColourFor every note paints with.
    const auto preview = velocityPreview_.find(note.id);
    // At rest, or while an undo's glide eases it, the velocity a note is drawn at
    // (PianoRollVelocityLane::syncVelocities).
    const int velocity = preview != velocityPreview_.end() ? preview->second
                         : velocityLane_ != nullptr        ? velocityLane_->drawnVelocity(note.id, note.velocity)
                                                           : note.velocity;
    // A function's or an undo's glide: the geometry is final, the drawn start and length trail it.
    const auto glide = noteGlide_->isGliding() ? noteGlide_->offsetFor(note.id) : pianoroll::NoteGlide::Offset{};
    return {note.startBeat + glide.start, std::max(note.lengthBeats + glide.length, 0.0), note.pitch, velocity};
}

//==============================================================================
// ---- Simple accessors (moved out of the header — see PianoRollComponent.h for each contract) ----
void PianoRollComponent::setNoteColourOverrides(const synth::ui::NoteColourOverrides& overrides) {
    synth::theme::Colors colors;
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        colors = lf->getTheme().colors;
    if (noteColours_ == nullptr)
        noteColours_ = std::make_unique<synth::ui::NoteOverrideGlide>(*this);
    noteColours_->set(overrides, colors.noteFill);
}

synth::ui::ScaleAssistPanel& PianoRollComponent::getScaleAssistPanel() noexcept { return scalePanel_; }
const synth::ui::ScaleAssistPanel& PianoRollComponent::getScaleAssistPanel() const noexcept { return scalePanel_; }
juce::Rectangle<int> PianoRollComponent::getScaleButtonBounds() const noexcept { return scaleButtonBounds_; }

void PianoRollComponent::setKeyLabelMode(KeyLabelMode mode) noexcept { keyLabelMode_ = mode; }
PianoRollComponent::KeyLabelMode PianoRollComponent::getKeyLabelMode() const noexcept { return keyLabelMode_; }

float PianoRollComponent::getScalePanelOpenProgressForTest() const noexcept { return scalePanelOpenProgress_; }
float PianoRollComponent::getScalePanelAnimFromForTest() const noexcept { return scalePanelAnimFrom_; }
bool PianoRollComponent::isScalePanelAnimatingForTest() const noexcept { return scalePanelAnim_.isRunning(); }
bool PianoRollComponent::isScalePanelTargetVisibleForTest() const noexcept { return scalePanelVisible_; }

double PianoRollComponent::getGridDivisionForTest() const noexcept { return currentGridBeats(); }
double PianoRollComponent::getDrawnGridDivisionForTest() const noexcept { return drawnGridBeats(); }

//==============================================================================
// ---- Scale-change fade ----
namespace {
constexpr double kScaleFadeMs = 220.0;
constexpr float kSame = 1.0e-4f;
} // namespace

// The state the roll is heading for (or rests in): the row's place under the current scroll, whether the filter keeps
// it, and whether the open scale rejects it. A pitch the filter hides sits where the nearest kept row is, so it
// collapses into its neighbour and a new row grows out of it.
pianoroll::ScaleFade::Row PianoRollComponent::shownRowFor(int pitch) const {
    pianoroll::ScaleFade::Row to;
    to.rel = (float)(topRowPosition_ - (double)nearestVisibleRowIndex(pitch));
    to.alpha = std::binary_search(visiblePitches_.begin(), visiblePitches_.end(), pitch) ? 1.0f : 0.0f;
    to.out = isInScale_ && !isInScale_(pitch) ? 1.0f : 0.0f;
    if (!scaleFade_.active || pitch < 0 || pitch > 127)
        return to;
    auto from = scaleFade_.from[(size_t)pitch];
    from.rel += (float)(topRowPosition_ - scaleFade_.topAtStart);
    const float t = scaleFade_.t;
    return {from.rel + (to.rel - from.rel) * t, from.alpha + (to.alpha - from.alpha) * t,
            from.out + (to.out - from.out) * t};
}

void PianoRollComponent::setScaleContext(std::function<bool(int)> isInScale, bool pitchVisibilityOn) {
    const bool canFade = clipId_.isValid() && clipId_ == scaleFade_.clip && FadeVisibility::canAnimateIn(this) &&
                         !prefersReducedMotion();
    // What is on screen right now, a fade still running included: the new fade starts from it.
    std::array<pianoroll::ScaleFade::Row, 128> drawn{};
    if (canFade)
        for (int p = 0; p < 128; ++p)
            drawn[(size_t)p] = shownRowFor(p);
    scaleFade_.stop();

    isInScale_ = std::move(isInScale);
    pitchVisibilityOn_ = pitchVisibilityOn;
    rebuildVisiblePitches();
    syncHeaderChipStates();
    scaleFade_.clip = clipId_;

    bool changes = false;
    if (canFade)
        for (int p = 0; p < 128 && !changes; ++p) {
            const auto now = shownRowFor(p); // the final state: no fade runs yet
            const auto& was = drawn[(size_t)p];
            changes = std::abs(was.rel - now.rel) > kSame || std::abs(was.alpha - now.alpha) > kSame ||
                      std::abs(was.out - now.out) > kSame;
        }
    if (changes) {
        scaleFade_.from = drawn;
        scaleFade_.topAtStart = topRowPosition_;
        scaleFade_.active = true;
        scaleFade_.t = 0.0f;
        if (!scalePanelVblankUpdater_.has_value())
            scalePanelVblankUpdater_.emplace(this);
        scaleFade_.driver.start(
            *scalePanelVblankUpdater_, kScaleFadeMs, synth::ui::easeOutCubic,
            [this](float t) {
                scaleFade_.t = t;
                repaint();
            },
            [this] {
                scaleFade_.stop();
                repaint();
            });
    }
    repaint();
}

} // namespace synth::ui
