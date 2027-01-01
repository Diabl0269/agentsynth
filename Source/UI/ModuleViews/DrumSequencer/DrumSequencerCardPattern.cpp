// DrumSequencerCardPattern.cpp -- the card's tie to its module: the picked pattern as the one clip of a scratch
// document, every edit written back and recorded as one undo step, changes from elsewhere followed on the card's tick,
// and the playing step and pass.
#include "AppUndoManager.h"
#include "AudioEngine/GraphSnapshotCache.h"
#include "DrumSequencerCardView.h"
#include "Timeline/TimelineDoc/ClipVar.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/Layout/ScrolledOutOfView.h"
#include "UI/ModuleViews/StepGrid/StepGridPageStrip.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kKitTicks = 4; // the kit is looked for on every 4th tick: a walk of the cables

void setParameter(juce::AudioProcessor& module, const char* id, float normalised) {
    if (auto* param = findParameterByID(&module, id)) {
        param->beginChangeGesture();
        param->setValueNotifyingHost(normalised);
        param->endChangeGesture();
    }
}

float unitParameter(juce::AudioProcessor& module, const char* id, float fallback) {
    const auto* param = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&module, id));
    return param != nullptr ? param->get() : fallback;
}
} // namespace

//==============================================================================
int DrumSequencerCardView::pickedPattern() const {
    const auto* param =
        dynamic_cast<juce::AudioParameterInt*>(findParameterByID(&module_, drum_sequencer_ids::kPattern));
    return param != nullptr ? juce::jlimit(0, kDrumSequencerPatterns - 1, param->get() - 1) : 0;
}

void DrumSequencerCardView::pickPattern(int index) {
    auto* param = findParameterByID(&module_, drum_sequencer_ids::kPattern);
    if (param == nullptr || index == pickedPattern())
        return;
    setParameter(module_, drum_sequencer_ids::kPattern, param->convertTo0to1(static_cast<float>(index + 1)));
    syncPattern();
}

void DrumSequencerCardView::toggleRun() {
    if (auto* run = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(&module_, drum_sequencer_ids::kRun)))
        setParameter(module_, drum_sequencer_ids::kRun, run->get() ? 0.0f : 1.0f);
}

int DrumSequencerCardView::filledMask() const {
    int mask = 0;
    for (int i = 0; i < kDrumSequencerPatterns; ++i)
        if (!module_.getPattern(i).clip.notes.empty())
            mask |= 1 << i;
    return mask;
}

//==============================================================================
// Through the document's own loader, so the pattern's note ids stay: a gesture, the selection and the glides know hits
// by id, and Chance and Humanise roll from it.
void DrumSequencerCardView::loadScratch() {
    Clip clip = module_.getPattern(shown_).clip;
    clip.id = scratchId_;
    std::int64_t nextNote = 1;
    for (const auto& note : clip.notes)
        nextNote = std::max(nextNote, static_cast<std::int64_t>(note.id.value) + 1);
    auto state = scratchShell_.clone();
    state.getDynamicObject()->setProperty("nextNoteId", static_cast<juce::int64>(nextNote));
    if (auto* tracks = state.getProperty("tracks", {}).getArray(); tracks != nullptr && !tracks->isEmpty())
        tracks->getReference(0).getDynamicObject()->setProperty("clips", juce::Array<juce::var>{clipToVar(clip)});
    const bool loaded = scratch_.fromVar(state);
    jassert(loaded);
    juce::ignoreUnused(loaded);
}

bool DrumSequencerCardView::patternDiffers() const {
    const auto& stored = module_.getPattern(shown_).clip;
    auto mine = scratchClip();
    mine.id = stored.id;
    return !sameJson(clipToVar(mine), clipToVar(stored));
}

void DrumSequencerCardView::noteReplaced(const juce::var& before, const juce::var& after) {
    constexpr size_t kRemembered = 16; // an older one glides hit by hit when it is undone
    if (replacements_.size() == kRemembered)
        replacements_.erase(replacements_.begin());
    replacements_.emplace_back(before, after);
}

// Whether what the module holds and what the grid shows are the two sides of a replacement.
bool DrumSequencerCardView::changeIsReplacement() const {
    if (replacements_.empty())
        return false;
    const auto& stored = module_.getPattern(shown_).clip;
    auto mine = scratchClip();
    mine.id = stored.id;
    const auto was = clipToVar(mine), now = clipToVar(stored);
    return std::any_of(replacements_.begin(), replacements_.end(), [&](const auto& pair) {
        return (sameJson(pair.first, was) && sameJson(pair.second, now)) ||
               (sameJson(pair.first, now) && sameJson(pair.second, was));
    });
}

// The module makes the clip fit to be a pattern, or refuses it: what it kept is what the grid shows.
void DrumSequencerCardView::storeScratch() {
    module_.setPatternClip(shown_, scratchClip());
    if (patternDiffers())
        loadScratch();
}

// A card on its way out loses the keyboard, which ends an open drag: nothing is written then, because the module may
// be freed already and a delete is its own undo step.
bool DrumSequencerCardView::moduleGone() const { return detached_ || (hooks_.moduleIsLive && !hooks_.moduleIsLive()); }

void DrumSequencerCardView::recordEdit(const std::function<void()>& edit) {
    if (moduleGone())
        return;
    if (module_.patternGeneration() != seenGeneration_ && patternDiffers())
        loadScratch(); // an undo landed since the last tick: the edit goes on the pattern as it is now
    const auto before = module_.getExtraState();
    edit();
    storeScratch();
    seenGeneration_ = module_.patternGeneration();
    const auto after = module_.getExtraState();
    if (hooks_.recordEdit && !sameJson(before, after))
        hooks_.recordEdit(before, after);
    refreshMarks(false);
}

void DrumSequencerCardView::reloadFromModule() {
    if (patternDiffers())
        loadScratch();
    seenGeneration_ = module_.patternGeneration();
}

// A new pick, or a clip copied onto the pattern, swaps the grid's pattern under a cross-fade. The same pattern changed
// by an undo, a load or a tool glides from what it was, and the keyboard stays where it is.
void DrumSequencerCardView::syncPattern() {
    const int restore = hooks_.undoManager != nullptr ? hooks_.undoManager->getRestoreSerial() : 0;
    const int generation = module_.patternGeneration();
    if (const int picked = pickedPattern(); picked != shown_) {
        endAmountGesture(); // a drag still under way goes on as a step of its own on the new pattern
        stepsHeld_ = false;
        shown_ = picked;
        seenGeneration_ = generation;
        seenRestore_ = restore;
        playingStep_ = -1;
        grid_->setPatternPlayhead(std::nullopt);
        grid_->swapPattern([this] { loadScratch(); }, true);
        refreshMarks(true);
        refreshAll();
        return;
    }
    if (generation == seenGeneration_ && restore == seenRestore_)
        return;
    seenRestore_ = restore;
    if (changeIsReplacement()) {
        endAmountGesture();
        seenGeneration_ = generation;
        grid_->swapPattern([this] { loadScratch(); }, true);
        refreshMarks(true);
        refreshAll();
        return;
    }
    reloadFromModule();
    grid_->refreshFromDoc();
    refreshAll();
}

void DrumSequencerCardView::poll() {
    if (moduleGone())
        return;
    syncPattern();
    if (ticks_++ % kKitTicks == 0) {
        grid_->refreshKitRows();
        refreshHint();
        refreshDrumFields();
    }
    if (isScrolledOutOfView(*this))
        return;
    refreshMarks(false);
    const auto playback = module_.getPlayback();
    patterns_.setState(shown_, playback.playing ? playback.pattern : -1, filledMask());
    if (playback.playing || playingStep_ >= 0)
        frames_->start();
}

//==============================================================================
// One display frame while the pattern plays: the lit step, the page and the pass follow the module; a step that did
// not change repaints nothing. It ends by itself when playback stops or the card leaves the view.
bool DrumSequencerCardView::followFrame() {
    if (!isShowing() || isScrolledOutOfView(*this) || moduleGone())
        return false;
    const auto playback = module_.getPlayback();
    const bool playsHere = playback.playing && playback.pattern == shown_;
    const int step = playsHere ? grid_->stepOfBeat(playback.beat) : -1;
    if (playsHere) {
        if (step != playingStep_ && followsPages_ && step >= 0)
            grid_->showPage(step / grid_->getStepsPerPage());
        grid_->setPatternPlayhead(playback.beat);
        if (playback.pass != marksKey_.pass) // a cabled Density moves every block: the card's tick is often enough
            refreshMarks(false);
    } else if (playingStep_ >= 0) {
        grid_->setPatternPlayhead(std::nullopt);
    }
    if (step != playingStep_) {
        playingStep_ = step;
        refreshPages();
    }
    return playback.playing;
}

// Which drawn hits the pass skips and which it adds, by the rule the sound uses. Stopped, the knobs answer for the
// first pass, so turning Density shows its work before the first beat.
void DrumSequencerCardView::refreshMarks(bool snap) {
    const auto playback = module_.getPlayback();
    MarksKey key;
    key.pass = playback.playing && playback.pattern == shown_ ? playback.pass : 0;
    key.density = playback.playing ? playback.density : unitParameter(module_, drum_sequencer_ids::kDensity, 0.5f);
    key.variation =
        playback.playing ? playback.variation : unitParameter(module_, drum_sequencer_ids::kVariation, 0.0f);
    key.generation = module_.patternGeneration();
    key.pattern = shown_;
    if (key == marksKey_ && !snap)
        return;
    marksKey_ = key;
    const auto candidates = module_.getCandidates(shown_);
    if (candidates == nullptr)
        return;
    const auto& pattern = module_.getPattern(shown_);
    std::set<DrumPassMarks::Cell> sounding, skipped, added;
    for (const auto& hit : candidates->hits) {
        const DrumPassMarks::Cell cell{hit.pitch, grid_->stepOfBeat(hit.drawnStart)};
        const double density = combinedDrumDensity(pattern.amountsFor(hit.pitch).density, key.density);
        const bool sounds = drumHitSounds(hit.rule, density, key.variation, module_.getBank().seed, key.pass);
        if (hit.drawn)
            (sounds ? sounding : skipped).insert(cell);
        else if (sounds)
            added.insert(cell);
    }
    for (const auto& cell : sounding) // a step with several hits stays lit while one of them sounds
        skipped.erase(cell);
    if (snap)
        marks_.snap(std::move(skipped), std::move(added));
    else
        marks_.show(std::move(skipped), std::move(added));
}

//==============================================================================
// The two amounts of the picked drum are heard while they move and are one undo step per gesture.
void DrumSequencerCardView::setupAmount(CardStepper& field, bool density) {
    field.setRange(0, 100, density ? 50 : 100);
    field.setWidestValueText("100%");
    field.setTypable(true);
    field.onGestureBegin = [this] { amountsBefore_ = module_.getExtraState(); };
    field.onStep = [this, &field, density](int) { applyAmount(field.getValue(), density); };
    field.onGestureEnd = [this] { endAmountGesture(); };
    field.onTypedValue = [this, density](const juce::String& text) {
        if (text.containsAnyOf("0123456789")) {
            amountsBefore_ = module_.getExtraState();
            applyAmount(juce::jlimit(0, 100, text.getIntValue()), density);
            endAmountGesture();
        }
        refreshDrumFields();
    };
}

void DrumSequencerCardView::applyAmount(int percent, bool density) {
    if (amountsBefore_.isVoid())
        amountsBefore_ = module_.getExtraState();
    const int pitch = grid_->getSelectedPitch();
    auto amounts = module_.getPattern(shown_).amountsFor(pitch);
    (density ? amounts.density : amounts.chance) = static_cast<float>(percent) * 0.01f;
    module_.setDrumAmounts(shown_, pitch, amounts);
    seenGeneration_ = module_.patternGeneration();
    refreshDrumFields();
    refreshMarks(false);
}

void DrumSequencerCardView::endAmountGesture() {
    const auto before = std::exchange(amountsBefore_, juce::var());
    if (before.isVoid() || !hooks_.recordEdit || moduleGone())
        return;
    if (const auto after = module_.getExtraState(); !sameJson(before, after))
        hooks_.recordEdit(before, after);
}

} // namespace synth::ui
