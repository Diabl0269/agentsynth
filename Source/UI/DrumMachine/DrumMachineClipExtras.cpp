// DrumMachineComponent: Density and Chance of the picked drum, the clip's Variation, Move, and the hits a pass adds or
// skips. The fields follow the Swing field's rule: a gesture moves the number and is one undo step when it ends. What a
// narrow header or lane row has no room for is in the More menu.
// docs/timeline/drum-machine.md#density-chance-and-variation.

#include "DrumClipExtras.h"
#include "DrumMachineComponent.h"
#include "DrumPatternHost.h"
#include "DrumToolbarCaption.h"
#include "Transport/TransportService.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/ModuleViews/StepGrid/StepGridTools.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <set>
#include <utility>

namespace synth::ui {

namespace {
constexpr int kFieldHeight = 18;
constexpr int kArrowGap = 2;
constexpr int kMinDrumNameWidth = 60;
constexpr int kMaxDrumNameWidth = 150;
constexpr const char* kDensityCaption = "Density";
constexpr const char* kChanceCaption = "Chance";
constexpr const char* kVariationCaption = "Variation";
constexpr const char* kMoveCaption = "Move";
constexpr const char* kDensityTooltip =
    "Density of the picked drum: 50% is as drawn, less drops weak hits, more adds hits";
constexpr const char* kChanceTooltip = "Chance of the picked drum: how often its hits sound, on top of each hit's own";
constexpr const char* kVariationTooltip =
    "Variation: each pass swaps a few weak hits for likely new ones; 0% plays the beat as drawn";
constexpr const char* kAmountKeys =
    "Click an arrow or press Up and Down to step, hold to repeat. Drag the number, with Shift "
    "for fine; double-click to type, Cmd-click to reset.";

void showPercent(CardStepper& field, double share) {
    const int percent = juce::roundToInt(share * 100.0);
    field.setValue(percent);
    field.setValueText(juce::String(percent) + "%");
}
} // namespace

DrumClipExtras::DrumClipExtras(juce::Component& grid)
    : density(kDensityCaption)
    , chance(kChanceCaption)
    , variation(kVariationCaption)
    , moveLeft(StepGridTools::makeButton(StepGridTools::Tool::ShiftLeft))
    , moveRight(StepGridTools::makeButton(StepGridTools::Tool::ShiftRight))
    , marks(grid) {}

bool DrumClipExtras::someInMenu() const {
    return density.getWidth() == 0 || variation.getWidth() == 0 || moveLeft->getWidth() == 0;
}

//==============================================================================
void DrumMachineComponent::setupClipExtras() {
    extras_ = std::make_unique<DrumClipExtras>(*this);
    const auto setup = [this](CardStepper& field, const char* id, int reset) {
        addAndMakeVisible(field);
        field.setComponentID(id);
        field.setRange(0, 100, reset);
        field.setWidestValueText("100%");
        field.setTypable(true);
        field.setDescription(kAmountKeys);
        field.onGestureBegin = [this, &field] { extras_->held = &field; };
        field.onStep = [&field](int) { field.setValueText(juce::String(field.getValue()) + "%"); };
        field.onGestureEnd = [this, &field] {
            extras_->held = nullptr;
            commitClipAmount(field);
        };
        field.onTypedValue = [this, &field](const juce::String& text) {
            if (text.containsAnyOf("0123456789")) {
                field.setValue(juce::jlimit(0, 100, text.getIntValue()));
                commitClipAmount(field);
            }
            showClipAmounts();
        };
    };
    setup(extras_->density, "drumDensity", 50);
    setup(extras_->chance, "drumChance", 100);
    setup(extras_->variation, "drumVariation", 0);
    for (auto* arrow : extras_->arrows())
        addAndMakeVisible(arrow);
    extras_->moveLeft->setComponentID("drumMoveLeft");
    extras_->moveLeft->onClick = [this] { shiftPattern(-1); };
    extras_->moveRight->setComponentID("drumMoveRight");
    extras_->moveRight->onClick = [this] { shiftPattern(1); };
    extras_->marks.repaintCell = [this](DrumPassMarks::Cell cell) { repaintStep(cell.first, cell.second); };
    showClipAmounts();
}

// The number the field shows goes to the clip as one undo step; one that already reads so changes nothing.
void DrumMachineComponent::commitClipAmount(const CardStepper& field) {
    const auto* c = clip();
    if (c == nullptr || isDraft())
        return;
    const auto row = rowSettings(selectedPitch_);
    const bool density = &field == &extras_->density, chance = &field == &extras_->chance;
    const double stored = density ? row.density : chance ? row.chance : c->variation;
    if (juce::roundToInt(stored * 100.0) == field.getValue())
        return;
    const double value = field.getValue() / 100.0;
    record([this, density, chance, value](synth::ClipId id) {
        if (density)
            doc_->setClipRowDensity(id, selectedPitch_, value);
        else if (chance)
            doc_->setClipRowChance(id, selectedPitch_, value);
        else
            doc_->setClipVariation(id, value);
    });
    refreshFromDoc();
}

synth::Clip::DrumRow DrumMachineComponent::rowSettings(int pitch) const {
    if (const auto* c = clip())
        for (const auto& row : c->drumRows)
            if (row.pitch == pitch)
                return row;
    return {};
}

void DrumMachineComponent::showClipAmounts() {
    const auto* c = clip();
    const auto row = rowSettings(selectedPitch_);
    const auto name = drumLaneFor(kitRows(), selectedPitch_).name;
    auto& x = *extras_;
    x.density.setTitle(name + " density");
    x.chance.setTitle(name + " chance");
    if (x.held != &x.density)
        showPercent(x.density, row.density);
    if (x.held != &x.chance)
        showPercent(x.chance, row.chance);
    if (x.held != &x.variation)
        showPercent(x.variation, c != nullptr ? c->variation : 0.0);
}

// Greyed on the empty grid, Move also on a clip without a hit; the keyboard goes back to the grid from one that greys.
void DrumMachineComponent::syncClipExtras() {
    if (host_ != nullptr)
        return;
    const auto* c = clip();
    const bool works = c != nullptr && !isDraft();
    const bool moves = works && !c->notes.empty();
    const auto* stop = tabWalk_->focusedStop();
    bool losesFocus = false;
    const auto set = [&](juce::Component& part, juce::SettableTooltipClient& tip, bool on, const juce::String& words) {
        losesFocus = losesFocus || (!on && stop == &part);
        part.setEnabled(on);
        tip.setTooltip(on ? words : juce::String(kAddAHitFirst));
    };
    auto& x = *extras_;
    set(x.density, x.density, works, kDensityTooltip);
    set(x.chance, x.chance, works, kChanceTooltip);
    set(x.variation, x.variation, works, kVariationTooltip);
    set(*x.moveLeft, *x.moveLeft, moves, StepGridTools::tooltipFor(StepGridTools::Tool::ShiftLeft));
    set(*x.moveRight, *x.moveRight, moves, StepGridTools::tooltipFor(StepGridTools::Tool::ShiftRight));
    if (losesFocus)
        grabKeyboardFocus();
}

// After every refresh of the clip, its rows or the picked drum.
void DrumMachineComponent::refreshClipExtras() {
    if (host_ != nullptr)
        return;
    showClipAmounts();
    syncClipExtras();
    const auto font = drumtoolbar::captionFont(synth::theme::themeOf(*this));
    int widest = 0;
    for (const auto& slot : slots_)
        widest = std::max(widest, juce::GlyphArrangement::getStringWidthInt(font, "for " + slot.lane.name));
    widest = std::min(widest, kMaxDrumNameWidth);
    if (std::exchange(extras_->drumNameWidth, widest) != widest) {
        layoutBottom();
        layoutToolbar(); // its More button may now hold the lane row's fields, or no longer
    }
    extras_->clipHits.reset();
    const std::pair<synth::ClipId, double> grid{clipId_, getStepBeats()};
    const bool sameGrid = extras_->marksGrid == grid;
    extras_->marksGrid = grid;
    extras_->marksKey.reset();
    refreshPassMarks(!sameGrid);
}

//==============================================================================
// The width of Variation (`shown` 1), or Variation and Move (2), with the gap before each.
int DrumMachineComponent::headerExtrasWidth(int shown, int gap) const {
    const auto& theme = synth::theme::themeOf(*this);
    int width = 0;
    if (shown >= 1)
        width +=
            gap + drumtoolbar::captionWidth(theme, kVariationCaption) + extras_->variation.getIdealWidth(kFieldHeight);
    if (shown >= 2)
        width += gap + drumtoolbar::captionWidth(theme, kMoveCaption) +
                 2 * StepGridTools::buttonWidth(*extras_->moveLeft) + kArrowGap;
    return width;
}

void DrumMachineComponent::placeHeaderExtras(juce::Rectangle<int>& row, int shown, int gap) {
    const auto& theme = synth::theme::themeOf(*this);
    auto& x = *extras_;
    x.variationCaption = x.moveCaption = {};
    juce::Rectangle<int> field, left, right;
    if (shown >= 1) {
        row.removeFromLeft(gap);
        x.variationCaption = row.removeFromLeft(drumtoolbar::captionWidth(theme, kVariationCaption));
        const int width = x.variation.getIdealWidth(kFieldHeight);
        field = row.removeFromLeft(width).withSizeKeepingCentre(width, kFieldHeight);
    }
    if (shown >= 2) {
        row.removeFromLeft(gap);
        x.moveCaption = row.removeFromLeft(drumtoolbar::captionWidth(theme, kMoveCaption));
        const int width = StepGridTools::buttonWidth(*x.moveLeft);
        left = row.removeFromLeft(width).withSizeKeepingCentre(width, kFieldHeight);
        row.removeFromLeft(kArrowGap);
        right = row.removeFromLeft(width).withSizeKeepingCentre(width, kFieldHeight);
    }
    x.variation.setBounds(field);
    x.moveLeft->setBounds(left);
    x.moveRight->setBounds(right);
}

// "for <drum>", then its Density and Chance: both or neither. A long drum name gives way before the fields do.
void DrumMachineComponent::layoutLaneFields(juce::Rectangle<int> area) {
    auto& x = *extras_;
    forBounds_ = area;
    x.densityCaption = x.chanceCaption = {};
    const auto& theme = synth::theme::themeOf(*this);
    const int gap = 2 * theme.metrics.spacingUnit;
    const int field = x.density.getIdealWidth(kFieldHeight);
    const int densityWords = drumtoolbar::captionWidth(theme, kDensityCaption);
    const int chanceWords = drumtoolbar::captionWidth(theme, kChanceCaption);
    const int nameRoom = area.getWidth() - (gap + densityWords + field + gap + chanceWords + field);
    if (host_ != nullptr || nameRoom < std::min(kMinDrumNameWidth, x.drumNameWidth)) {
        x.density.setBounds({});
        x.chance.setBounds({});
        return;
    }
    forBounds_ = area.removeFromLeft(std::min(nameRoom, x.drumNameWidth));
    area.removeFromLeft(gap);
    x.densityCaption = area.removeFromLeft(densityWords);
    x.density.setBounds(area.removeFromLeft(field).withSizeKeepingCentre(field, kFieldHeight));
    area.removeFromLeft(gap);
    x.chanceCaption = area.removeFromLeft(chanceWords);
    x.chance.setBounds(area.removeFromLeft(field).withSizeKeepingCentre(field, kFieldHeight));
}

void DrumMachineComponent::paintClipCaptions(juce::Graphics& g, bool header) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& x = *extras_;
    drumtoolbar::paintCaption(g, theme, header ? kVariationCaption : kDensityCaption,
                              header ? x.variationCaption : x.densityCaption);
    drumtoolbar::paintCaption(g, theme, header ? kMoveCaption : kChanceCaption,
                              header ? x.moveCaption : x.chanceCaption);
}

// The two directions of Move are one item with its own small menu, like the fields.
void DrumMachineComponent::addMoveToMenu(juce::PopupMenu& menu) {
    juce::Component::SafePointer<DrumMachineComponent> safe(this);
    juce::PopupMenu sub;
    for (const int direction : {-1, 1})
        sub.addItem(direction < 0 ? "One step left" : "One step right", [safe, direction] {
            if (safe != nullptr)
                safe->shiftPattern(direction);
        });
    menu.addSubMenu(kMoveCaption, sub, extras_->moveLeft->isEnabled());
}

//==============================================================================
// Which drawn hits the pass skips and which it adds, by the rule the sound uses. Stopped, the controls answer for the
// first pass, so turning Density shows its work before the first beat.
void DrumMachineComponent::refreshPassMarks(bool snap) {
    if (host_ != nullptr)
        return;
    auto& x = *extras_;
    const auto* c = isDraft() ? nullptr : clip();
    const auto now = c != nullptr && kitRows_.beatNow ? kitRows_.beatNow() : synth::DrumBeatNow{};
    const DrumClipExtras::MarksKey key{now.pass, now.density, now.variation};
    if (x.marksKey == key && !snap)
        return;
    x.marksKey = key;
    std::set<DrumPassMarks::Cell> sounding, skipped, added;
    const bool asDrawn = c == nullptr || (now.density == synth::kDrumDensityAsDrawn && !(now.variation > 0.0) &&
                                          !synth::hasOwnDrumAmounts(*c));
    if (!asDrawn) {
        if (!x.clipHits)
            x.clipHits =
                synth::drumClipHits(*c, beatsPerBar(), transport_ != nullptr ? &transport_->getTempoMap() : nullptr);
        const double variation = std::clamp(c->variation + now.variation, 0.0, 1.0);
        const auto seed = synth::drumClipSeed(c->id);
        for (const auto& hit : x.clipHits->hits) {
            const double density = synth::combinedDrumDensity(rowSettings(hit.pitch).density, now.density);
            const bool sounds = synth::drumHitSounds(hit.rule, density, variation, seed, now.pass);
            const DrumPassMarks::Cell cell{hit.pitch, cellGrid().cellOf(hit.drawnStart)};
            if (hit.drawn)
                (sounds ? sounding : skipped).insert(cell);
            else if (sounds)
                added.insert(cell);
        }
        for (const auto& cell : sounding) // a step with several hits stays lit while one of them sounds
            skipped.erase(cell);
    }
    if (snap)
        x.marks.snap(std::move(skipped), std::move(added));
    else
        x.marks.show(std::move(skipped), std::move(added));
}

} // namespace synth::ui
