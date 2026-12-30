#include "PianoRollFixes.h"

#include "PianoRollGrooveState.h"
#include "PianoRollHeaderChip.h"
#include "PianoRollInternal.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/GrooveMath.h"
#include "Timeline/Melody/TakeKeys.h"
#include "Transport/TransportService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/HeaderMoreButton.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/Suggested.h"
#include "UI/PianoRoll/Fixes/FittingKeysList.h"
#include "UI/PianoRoll/Fixes/QuantiseAmountPanel.h"
#include "UI/PianoRoll/PreviewSoundRow.h"
#include "UI/PianoRoll/SoundPreview.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

using namespace synth::ui::detail;
namespace fix = synth::clipfix;

namespace {
constexpr int kNoteMs = 2600;
constexpr std::size_t kMostKeys = 4;
constexpr int kMoreRow = 6000; // clear of PianoRollFixes::Row

std::optional<FixLights::Light> lightOf(PianoRollFixes::ButtonId id) {
    using Id = PianoRollFixes::ButtonId;
    switch (id) {
    case Id::Quantise:
        return FixLights::Light::Quantise;
    case Id::QuantisePitches:
        return FixLights::Light::Key;
    case Id::Functions:
        return FixLights::Light::Functions;
    case Id::Scale:
        return FixLights::Light::Scale;
    default:
        return std::nullopt;
    }
}

// The buttons that can light, left to right.
constexpr PianoRollFixes::ButtonId kLightButtons[] = {
    PianoRollFixes::ButtonId::Quantise, PianoRollFixes::ButtonId::QuantisePitches, PianoRollFixes::ButtonId::Functions,
    PianoRollFixes::ButtonId::Scale};

juce::String withHint(juce::String text, const juce::String& hint) {
    return hint.isEmpty() ? text : text + " (" + hint + ")";
}

SoundPreview::Edit tryPlan(synth::ClipId clip, const fix::Plan& plan) {
    return [clip, plan](synth::TimelineDoc& doc) { fix::apply(doc, clip, plan); };
}

juce::String notes(int count) { return juce::String(count) + (count == 1 ? " note" : " notes"); }
} // namespace

PianoRollFixes::PianoRollFixes(PianoRollComponent& roll)
    : roll_(roll)
    , lights_(
          roll,
          [this] {
              roll_.moreButton_->setSuggested(moreAmount());
              roll_.repaint(0, 0, roll_.getWidth(), PianoRollComponent::kToolbarHeight);
          },
          [this] { roll_.repaint(); })
    , note_(roll)
    , amountPopover_(std::make_unique<PopoverSlot>())
    , sound_(std::make_unique<SoundPreview>(roll, *roll.clipLoop_, [&roll] {
        return roll.transport_ != nullptr && roll.transport_->getPositionSnapshot().playing;
    })) {}

PianoRollFixes::~PianoRollFixes() { stopTimer(); }

juce::Component* PianoRollFixes::amountPanel() const { return amountPopover_->content(); }

const synth::Clip* PianoRollFixes::clip() const {
    return roll_.doc_ != nullptr && roll_.clipId_.isValid() ? roll_.doc_->getClip(roll_.clipId_) : nullptr;
}

std::optional<synth::MusicalScale> PianoRollFixes::songKey() const {
    return roll_.transport_ != nullptr ? roll_.transport_->getDocumentState().songKey : std::nullopt;
}

fix::Plan PianoRollFixes::planFor(const fix::Fixes& fixes, double gridAmount) const {
    const auto* open = clip();
    if (open == nullptr)
        return {};
    auto context =
        fix::contextFor(*open, songKey(), roll_.transport_ != nullptr ? &roll_.transport_->getTempoMap() : nullptr);
    context.gridAmount = gridAmount;
    return fix::plan(*open, fixes, context);
}

//==============================================================================
// ---- What is lit ----

void PianoRollFixes::offer(Offer offer) {
    if (clip() == nullptr)
        return;
    offering_ = true;
    functionsOnly_ = offer.functionsOnly;
    keysWanted_ = false;
    startDelayMs_ = FadeVisibility::kFadeInMs; // the lights follow the editor's own fade
    refresh();
    startDelayMs_ = 0.0;
    if (offer.sayIfNothing && !lights_.anyLit())
        say("Nothing to fix in this clip");
    if (offer.focusFirst)
        focusFirstLit();
}

void PianoRollFixes::stop() {
    offering_ = functionsOnly_ = keysWanted_ = false;
    quantiseCount_ = keyCount_ = cleanUpCount_ = octavesCount_ = 0;
    hotRow_ = 0;
    lights_.clear();
    roll_.moreButton_->setSuggested(0.0f);
    note_.hide();
    stopTimer();
    closePanels();
    roll_.scalePanel_.showFittingKeys({}, false);
    for (const auto id : kLightButtons)
        if (auto* chip = roll_.getHeaderChipButtonForTest(id))
            chip->setDescription({});
}

void PianoRollFixes::closeAmountPanel() { amountPopover_->close(); }

// Both panels show and play the clip they opened on, so they go with it.
void PianoRollFixes::closePanels() {
    sound_->end();
    amountPopover_->close();
    if (roll_.groove_ == nullptr)
        return;
    roll_.groove_->popover->close();
    roll_.groove_->ghosts.clear();
}

void PianoRollFixes::refresh() {
    // An undo, a redo or another project replaced the document under an open panel: its moves are of the old notes.
    if (sound_->isOpen() && roll_.doc_ != nullptr && roll_.doc_->getReplaceCount() != soundOnDoc_)
        closePanels();
    const auto* open = clip();
    if (!offering_ || open == nullptr)
        return;
    seenSongKey_ = songKey();
    cleanUpCount_ = planFor(fix::kCleanUp).count();
    octavesCount_ = planFor(fix::kOctaves).count();
    keyCount_ = functionsOnly_ ? 0 : planFor(fix::kKey).count();
    // A take that was given a grid, by any amount, has had its Quantise; Quantise amount changes it from there.
    const bool onGrid = open->humTake != nullptr && open->humTake->settings.gridAmount > 0.0;
    quantiseCount_ = functionsOnly_ || onGrid ? 0 : planFor(fix::kGrid).count();
    refreshKeys(*open);
    const bool noKey = !functionsOnly_ && !roll_.activeScaleForOpenClip().has_value() && !open->notes.empty();
    lights_.set({quantiseCount_ > 0, keyCount_ > 0, cleanUpCount_ + octavesCount_ > 0, noKey}, startDelayMs_);
    for (const auto id : kLightButtons)
        if (auto* chip = roll_.getHeaderChipButtonForTest(id)) {
            const auto text = tooltip(id);
            chip->setDescription(text.isEmpty() ? text : "Suggested. " + text);
        }
    pointedAtChanged();
}

void PianoRollFixes::songKeyMayHaveChanged() {
    if (offering_ && !synth::sameKey(seenSongKey_, songKey()))
        refresh();
}

// The list stays after a pick, so the picked key can still be made the song's; a song key ends it.
void PianoRollFixes::refreshKeys(const synth::Clip& open) {
    keysWanted_ = keysWanted_ || (!functionsOnly_ && !roll_.activeScaleForOpenClip().has_value());
    std::vector<FittingKey> rows;
    if (keysWanted_ && !songKey().has_value()) {
        const auto context =
            fix::contextFor(open, {}, roll_.transport_ != nullptr ? &roll_.transport_->getTempoMap() : nullptr);
        auto keys = synth::melody::rankTakeKeys(fix::notesForKeys(open, context));
        // The rows show how many notes fit, so that is their order; the ranking (home note, say) settles a tie.
        std::stable_sort(keys.begin(), keys.end(), [](const auto& a, const auto& b) { return a.fitting > b.fitting; });
        for (const auto& ranked : keys) {
            if (rows.size() == kMostKeys)
                break;
            rows.push_back({ranked.key, ranked.fitting, ranked.total});
        }
    }
    roll_.scalePanel_.showFittingKeys(std::move(rows));
}

bool PianoRollFixes::isLit(ButtonId id) const {
    const auto light = lightOf(id);
    return light.has_value() && lights_.isLit(*light);
}

float PianoRollFixes::litAmount(ButtonId id) const {
    const auto light = lightOf(id);
    return light.has_value() ? lights_.amount(*light) : 0.0f;
}

float PianoRollFixes::moreAmount() const {
    float most = 0.0f;
    for (const auto id : kLightButtons)
        if (roll_.headerButtonBoundsFor(id).isEmpty())
            most = std::max(most, litAmount(id));
    return most;
}

void PianoRollFixes::focusFirstLit() {
    for (const auto id : kLightButtons) {
        if (!isLit(id))
            continue;
        juce::Component* target = roll_.getHeaderChipButtonForTest(id);
        if (roll_.headerButtonBoundsFor(id).isEmpty())
            target = roll_.moreButton_.get();
        target->grabKeyboardFocus();
        return;
    }
}

juce::String PianoRollFixes::tooltip(ButtonId id) const {
    if (!isLit(id))
        return {};
    const auto* open = clip();
    if (open == nullptr)
        return {};
    switch (id) {
    case ButtonId::Quantise:
        return withHint("Quantise to " + juce::String(synth::groove::divisionName(fix::suitedGrid(*open))),
                        shortcutHintFor(roll_.shortcuts_, "pianoRollQuantise", plainKey('q')));
    case ButtonId::QuantisePitches: {
        const auto key = roll_.activeScaleForOpenClip();
        if (!key.has_value())
            return {};
        const auto outside = (int)std::count_if(open->notes.begin(), open->notes.end(),
                                                [&](const auto& note) { return !key->contains(note.pitch); });
        const auto name = synth::keyDisplayName(*key);
        // Taking out the singer's own tuning can move a note that is in the key as well.
        const auto what = outside == keyCount_ ? (outside == 1 ? " is outside " : " are outside ") : " would move to ";
        return withHint(
            "Fit notes to key: " + notes(keyCount_) + what + name,
            shortcutHintFor(roll_.shortcuts_, "pianoRollQuantisePitches",
                            modKey('q', juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier)));
    }
    case ButtonId::Functions: {
        juce::StringArray rows;
        if (cleanUpCount_ > 0)
            rows.add("clean up short notes (" + juce::String(cleanUpCount_) + ")");
        if (octavesCount_ > 0)
            rows.add("fix octave jumps (" + juce::String(octavesCount_) + ")");
        return withHint("MIDI functions: " + rows.joinIntoString(", "),
                        shortcutHintFor(roll_.shortcuts_, "pianoRollMidiFunctions",
                                        modKey('f', juce::ModifierKeys::shiftModifier)));
    }
    case ButtonId::Scale:
        return withHint("Scale assist: keys that fit these notes",
                        shortcutHintFor(roll_.shortcuts_, "pianoRollToggleScalePanel",
                                        modKey('s', juce::ModifierKeys::ctrlModifier)));
    default:
        return {};
    }
}

//==============================================================================
// ---- Preview ----

void PianoRollFixes::preview(const fix::Plan& plan) {
    std::vector<FixGhost> ghosts;
    const auto* open = clip();
    if (open != nullptr) {
        for (const auto& change : plan.changes) {
            const auto was = std::find_if(open->notes.begin(), open->notes.end(),
                                          [&](const auto& note) { return note.id == change.id; });
            if (was == open->notes.end())
                continue;
            if (change.remove)
                ghosts.push_back({was->startBeat, was->lengthBeats, was->pitch, true});
            else if (change.startBeat != was->startBeat || change.lengthBeats != was->lengthBeats ||
                     change.pitch != was->pitch)
                ghosts.push_back({change.startBeat, change.lengthBeats, change.pitch, false});
        }
        for (const auto& note : plan.add)
            ghosts.push_back({note.startBeat, note.lengthBeats, note.pitch, false});
    }
    lights_.showGhosts(std::move(ghosts));
}

// The pointer wins over the focus; an open menu row or the amount panel over both.
void PianoRollFixes::pointedAtChanged() {
    if (hotRow_ != 0 || amountPopover_->isOpen())
        return;
    auto pointed = roll_.hoveredHeaderButton_;
    if (pointed == ButtonId::None)
        for (const auto id : kLightButtons)
            if (const auto* chip = roll_.getHeaderChipButtonForTest(id))
                if (chip->hasKeyboardFocus(false))
                    pointed = id;
    preview(planForButton(pointed));
}

fix::Plan PianoRollFixes::planForButton(ButtonId id) const {
    if (!isLit(id))
        return {};
    switch (id) {
    case ButtonId::Quantise:
        return planFor(fix::kGrid);
    case ButtonId::QuantisePitches:
        return planFor(fix::kKey);
    case ButtonId::Functions:
        return planFor({true, true, false, false});
    default:
        return {}; // Scale opens a panel: no note to show
    }
}

void PianoRollFixes::paintGhosts(juce::Graphics& g) {
    const auto* open = clip();
    if (open == nullptr)
        return;
    const auto colour = synth::theme::themeOf(roll_).colors.textPrimary;
    lights_.forEachGhost([&](const FixGhost& ghost, float opacity) {
        const auto rect =
            roll_.computeNoteRect(open->startBeat + ghost.startBeat, ghost.lengthBeats, ghost.pitch).toFloat();
        if (rect.getRight() < 0.0f || rect.getX() > (float)roll_.getWidth())
            return;
        g.setColour(colour.withAlpha(0.85f * opacity));
        if (ghost.goes) // no new place to show: a line through the note
            g.fillRect(rect.expanded(2.0f, 0.0f).withSizeKeepingCentre(rect.getWidth() + 4.0f, 1.5f));
        else
            paintDashedNote(g, rect);
    });
}

//==============================================================================
// ---- Using a fix ----

bool PianoRollFixes::perform(const fix::Plan& plan) {
    if (plan.empty())
        return false;
    roll_.commitGlidingEdit([this, plan] { fix::apply(*roll_.doc_, roll_.clipId_, plan); });
    refresh();
    if (plan.skipped > 0)
        say(plan.skipped == 1 ? juce::String("1 note you edited stays as it is")
                              : juce::String(plan.skipped) + " notes you edited stay as they are");
    return true;
}

bool PianoRollFixes::press(ButtonId id) {
    if (id != ButtonId::Quantise && id != ButtonId::QuantisePitches)
        return false; // Functions and Scale open what they always open
    return perform(planForButton(id));
}

fix::Plan PianoRollFixes::planForRow(int row) const {
    switch (row) {
    case kCleanUpRow:
        return planFor(fix::kCleanUp);
    case kOctavesRow:
        return planFor(fix::kOctaves);
    case kOriginalRow:
        return clip() != nullptr ? fix::planOriginal(*clip()) : fix::Plan{};
    default: // a header button's row in the More menu
        return row >= kMoreRow ? planForButton((ButtonId)(row - kMoreRow)) : fix::Plan{};
    }
}

// Rows can hear "cold" after their neighbour heard "hot" (they answer as they repaint), so only the hot row may clear.
void PianoRollFixes::rowIsHot(int row, bool hot) {
    if (hot) {
        hotRow_ = row;
        preview(planForRow(row));
    } else if (hotRow_ == row) {
        hotRow_ = 0;
        pointedAtChanged();
    }
}

void PianoRollFixes::addMenuRows(juce::PopupMenu& menu) {
    juce::Component::SafePointer<PianoRollComponent> safe(&roll_);
    const auto add = [&](int row, const juce::String& text, bool enabled, int count) {
        addSuggestedMenuRow(menu, row, {text, enabled, count, false, false, [safe, row](bool hot) {
                                            if (safe != nullptr)
                                                safe->getFixes().rowIsHot(row, hot);
                                        }});
    };
    const int cleanUp = planForRow(kCleanUpRow).count(), octaves = planForRow(kOctavesRow).count();
    const bool hasNotes = clip() != nullptr && !clip()->notes.empty();
    menu.addSeparator();
    add(kCleanUpRow, "Clean up short notes", cleanUp > 0, cleanUp);
    add(kOctavesRow, "Fix octave jumps", octaves > 0, octaves);
    add(kAmountRow, juce::String::fromUTF8("Quantise amount\xE2\x80\xA6"), hasNotes, 0);
    menu.addSeparator();
    add(kOriginalRow, "Back to original take", !planForRow(kOriginalRow).empty(), 0);
}

void PianoRollFixes::addMoreRow(juce::PopupMenu& menu, ButtonId id, const juce::String& text, bool ticked,
                                std::function<void()> pick) {
    const int row = kMoreRow + (int)id;
    const int count = id == ButtonId::Quantise          ? quantiseCount_
                      : id == ButtonId::QuantisePitches ? keyCount_
                      : id == ButtonId::Functions       ? cleanUpCount_ + octavesCount_
                                                        : 0;
    juce::Component::SafePointer<PianoRollComponent> safe(&roll_);
    const auto hot = [safe, row](bool isHot) {
        if (safe != nullptr)
            safe->getFixes().rowIsHot(row, isHot);
    };
    addSuggestedMenuRow(menu, row, {text, true, count, ticked, true, hot}, [safe, row, pick = std::move(pick)] {
        if (safe != nullptr)
            safe->getFixes().rowIsHot(row, false); // the menu is gone, whatever its row still says
        pick();
    });
}

bool PianoRollFixes::pickMenuRow(int row) {
    if (row < kCleanUpRow || row > kOriginalRow)
        return false;
    hotRow_ = 0;
    if (row == kAmountRow)
        showAmountPanel();
    else
        perform(planForRow(row));
    pointedAtChanged(); // the row's dashes go, unless the amount panel has put up its own
    return true;
}

bool PianoRollFixes::showAmountPanel() {
    const auto* open = clip();
    if (open == nullptr || open->notes.empty())
        return false;
    const auto* take = open->humTake.get();
    const bool onGrid = take != nullptr && take->settings.gridAmount > 0.0;
    const double grid = onGrid ? take->settings.gridBeats : fix::suitedGrid(*open);
    const int percent = onGrid ? (int)std::lround(take->settings.gridAmount * 100.0) : 100;
    juce::Component::SafePointer<PianoRollComponent> safe(&roll_);
    if (roll_.groove_ != nullptr)
        roll_.groove_->popover->close(); // one panel plays at a time
    PopoverOptions options;
    options.escapeFocus = &roll_;
    const auto result = amountPopover_->open(
        [&] {
            auto panel = std::make_unique<QuantiseAmountPanel>(synth::groove::divisionName(grid), percent,
                                                               isPreviewSoundOn(), whySilent());
            panel->onChanged = [safe](int amount) {
                if (safe == nullptr)
                    return;
                auto& fixes = safe->getFixes();
                const auto plan = fixes.planFor(fix::kGrid, amount / 100.0);
                fixes.preview(plan);
                fixes.sound().change(tryPlan(safe->clipId_, plan));
            };
            panel->onSoundChanged = [safe](bool on) {
                if (safe != nullptr)
                    safe->getFixes().setPreviewSoundOn(on);
            };
            panel->onApply = [safe](int amount) {
                if (safe != nullptr)
                    safe->getFixes().perform(safe->getFixes().planFor(fix::kGrid, amount / 100.0));
            };
            panel->onClose = [safe] {
                if (safe != nullptr)
                    safe->getFixes().amountPopover_->closeReturningFocus();
                return safe != nullptr;
            };
            panel->onLeaving = [safe] {
                if (safe == nullptr)
                    return;
                safe->getFixes().sound().end();
                safe->getFixes().preview({});
            };
            return panel;
        },
        roll_.localAreaToGlobal(roll_.menuAnchor(roll_.functionsButtonBounds_)), &roll_, options);
    if (result != PopoverSlot::Result::Opened)
        return result == PopoverSlot::Result::ClosedIt;
    const auto plan = planFor(fix::kGrid, percent / 100.0);
    preview(plan);
    beginSound(tryPlan(roll_.clipId_, plan));
    return true;
}

//==============================================================================
// ---- Hearing a change before it is made ----

void PianoRollFixes::beginSound(std::function<void(synth::TimelineDoc&)> edit) {
    soundOnDoc_ = roll_.doc_->getReplaceCount();
    sound_->begin(std::move(edit), isPreviewSoundOn());
}

bool PianoRollFixes::isPreviewSoundOn() const {
    return roll_.propertiesFile_ != nullptr ? previewSoundEnabledIn(roll_.propertiesFile_) : soundOnWithoutFile_;
}

void PianoRollFixes::setPreviewSoundOn(bool on) {
    soundOnWithoutFile_ = on;
    setPreviewSoundEnabledIn(roll_.propertiesFile_, on);
    sound_->setOn(on);
}

juce::String PianoRollFixes::whySilent() const { return roll_.whySilent ? roll_.whySilent() : juce::String(); }

//==============================================================================
// ---- The small note under Functions ----

// Under the ruler: the panel's ruler covers the band between the header and the grid (canvasTop), so a note drawn there
// is never seen.
void PianoRollFixes::say(const juce::String& text) {
    const auto button = roll_.menuAnchor(roll_.functionsButtonBounds_).toFloat();
    note_.show({button.getCentreX(), (float)roll_.canvasTop() + 30.0f}, text);
    startTimer(kNoteMs);
}

void PianoRollFixes::sayWhyNothingHappened(Needs needs) {
    const auto* open = clip();
    if (open == nullptr)
        return;
    if (open->notes.empty())
        say("No notes in this clip yet");
    else if (needs == Needs::Key)
        say("No key set: pick a song key or this clip's own");
    else if (needs == Needs::Grid)
        say("The grid is off: pick a grid size first");
}

void PianoRollFixes::timerCallback() {
    stopTimer();
    note_.hide();
}

} // namespace synth::ui
