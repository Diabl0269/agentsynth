// DrumMachineComponent: what a screen reader says. The grid is one group whose value is the focused cell, so arrowing
// speaks "Kick, step 5, hit, loudness 100, accent", "Kick, step 5, 2 hits, loudness 100 and 60" or "Kick, step 5,
// empty".

#include "DrumClipExtras.h"
#include "DrumHitBlocks.h"
#include "DrumMachineComponent.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/HeaderMoreButton.h"
#include "UI/Layout/HearNotes.h"

#include "TestMode/TestModeStateSource.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"
#include <algorithm>
#include <map>

namespace synth::ui {

// The cell's per-hit settings that are not their default, as ", chance 50%, repeat 3, nudge -10%, condition 2/4".
juce::String DrumMachineComponent::describeHitSettings(int pitch, int step) const {
    const auto hits = shownHits(pitch, step);
    if (hits.empty())
        return {};
    juce::String text;
    for (int i = 1; i < kDrumLaneKindCount; ++i) {
        const auto& spec = drumLaneSpec(static_cast<DrumLaneKind>(i));
        const int value = drumLaneValueOf(spec.kind, hits);
        if (value != drumLaneValueOf(spec.kind, drumgrid::CellHits{}))
            text += ", " + spec.word + " " + spec.textOf(value);
    }
    return text;
}

// The focused cell, then what is selected.
juce::String DrumMachineComponent::getAccessibilityValueText() const {
    auto text = describeFocusCell();
    if (isDraft())
        text += ", No clip yet, add a hit to make one";
    const int selected = getSelectedCellCount();
    if (selected == 0)
        return text;
    return text + (isCellSelected(focus_.row, focus_.step) ? ", selected" : "") + ", " + juce::String(selected) +
           (selected == 1 ? " step" : " steps") + " in the selection";
}

juce::String DrumMachineComponent::describeFocusCell() const {
    const int pitch = getLanePitch(focus_.row);
    if (!isOpen() || pitch < 0)
        return "No drum rows";
    auto text = slots_[(size_t)focus_.row].lane.name + ", step " + juce::String(focus_.step + 1);
    // A cell past the drum's end repeats an earlier one: it reads that cell's hit, after saying so.
    const int source = ghostSourceStep(focus_.row, focus_.step);
    if (source >= 0)
        text += ", repeats step " + juce::String(source + 1);
    const int step = source >= 0 ? source : focus_.step;
    const int velocity = source >= 0 ? shownHits(pitch, step).velocity : getCellVelocity(focus_.row, focus_.step);
    if (velocity == 0)
        return text + ", empty";
    const int stacked = getStackedHitCount(focus_.row, step);
    auto described = stacked > 1 ? text + ", " + juce::String(stacked) + " hits, loudness " +
                                       drumblocks::loudnessList(shownHits(pitch, step))
                                 : text + ", hit, loudness " + juce::String(velocity);
    if (drumgrid::isAccent(velocity))
        described += ", accent";
    described += describeHitSettings(pitch, step);
    if (rowSilenced(pitch))
        described += ", row silenced";
    return described;
}

std::unique_ptr<juce::AccessibilityHandler> DrumMachineComponent::createAccessibilityHandler() {
    return makeValueTextHandler(*this, [this] { return getAccessibilityValueText(); });
}

void DrumMachineComponent::focusGained(FocusChangeType) {
    repaint();
    announceFocus();
}

// Focus leaving the grid (to a header stop, or anywhere else) starts the Tab walk over. The walk is null while the
// component is torn down.
void DrumMachineComponent::focusLost(FocusChangeType) {
    if (tabWalk_ != nullptr)
        tabWalk_->reset();
    repaint();
}

// Screen order: the header, each drum's name, Mute and Solo, the open lanes, then the lane chips (they open a lane) and
// the picked drum's Density and Chance beside them.
std::vector<juce::Component*> DrumMachineComponent::tabStops() {
    std::vector<juce::Component*> stops{&backButton_,
                                        &viewSwitch_,
                                        &clipLoop_->button(),
                                        &hearNotes_->button(),
                                        &showAllButton_,
                                        &stepsCombo_,
                                        &swingField_,
                                        &humaniseField_,
                                        &extras_->variation,
                                        extras_->moveLeft.get(),
                                        extras_->moveRight.get(),
                                        &ideasButton_,
                                        moreButton_.get()};
    for (const auto& slot : slots_)
        for (int column = 0; slot.to > 0.0f && column < 3; ++column)
            stops.push_back(labels_.getControl(slot.lane.pitch, column));
    for (int i = 0; i < kDrumLaneKindCount; ++i)
        if (isLaneShown(static_cast<DrumLaneKind>(i)))
            stops.push_back(bands_[(size_t)i].lane.get());
    stops.insert(stops.end(), {&chips_, &extras_->density, &extras_->chance});
    return stops;
}

void DrumMachineComponent::setupTabWalk() {
    tabWalk_->setShortcuts([this] { return shortcuts_; });
    tabWalk_->setStops([this] { return tabStops(); });
    tabWalk_->setStopKeepsKey([this](const juce::KeyPress& key, juce::Component& stop) {
        const auto ref = labels_.controlOf(&stop);
        return ref.has_value() && ref->column == 0 && isRowLengthKey(key);
    });
    tabWalk_->setOnLanded([this](juce::Component& stop) { showLandedStop(stop); });
}

// A drum's row scrolled out of view comes into it when its name, M or S takes the keyboard. The grid stays put
// sideways.
void DrumMachineComponent::showLandedStop(juce::Component& stop) {
    if (const auto ref = labels_.controlOf(&stop))
        if (const int row = rowOfPitch(ref->pitch); row >= 0)
            ensureCellVisible({row, focus_.step}, false, true);
}

// A row that is going (hidden pad, Show all off) takes its buttons with it: the grid takes the keyboard back first.
void DrumMachineComponent::leaveDepartingRow() {
    if (tabWalk_ == nullptr)
        return;
    const auto ref = labels_.controlOf(tabWalk_->currentFocus());
    if (ref.has_value() && rowOfPitch(ref->pitch) < 0) {
        tabWalk_->focusStop(*this);
        tabWalk_->reset();
    }
}

// The accessible name of the control that holds focus inside the drum machine: its title, else a button's text.
static juce::String focusedNameIn(const juce::Component& owner) {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused == nullptr || (focused != &owner && !owner.isParentOf(focused)))
        return {};
    if (focused->getTitle().isNotEmpty())
        return focused->getTitle();
    if (auto* button = dynamic_cast<juce::Button*>(focused))
        return button->getButtonText();
    return {};
}

// Test mode: a hidden child (id `drumMachineState`) reports `stepCount`, `hitCount` (cells holding a hit), `hits` (each
// row's steps as `pitch:step,step;...`), `velocities` (`pitch:step=velocity,...`), `velocityGliding` (an undo's glide
// runs), `stackedLoudness` (each hit of a cell that holds several, `pitch:step=velocity+velocity,...`), `blocksGliding`
// (the blocks slide to their places on another grid), `playsAt` (the beat in the clip each swung or nudged hit plays
// at, `pitch@beat,...`), `repeatsAt` (the beat of every strike of each repeated hit, `pitch@beat+beat,...`), `rowEnds`
// (each drum's own end in beats, `pitch@beat,...`), `stroke` (a paint or erase stroke is in flight), `selection` and
// `selectedCount`, `copyDragging` and `focused` (the name of the focused control inside the editor, empty when focus is
// elsewhere). `rowColours` (`pitch:rrggbb` as drawn) shows each row's pad colour.
class DrumMachineComponent::StateProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit StateProbe(const DrumMachineComponent& owner)
        : owner_(owner) {
        setComponentID("drumMachineState");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        const auto* draft = owner_.draftClip();
        into.setProperty("draft", draft != nullptr);
        into.setProperty("draftStart", draft != nullptr ? draft->startBeat : -1.0);
        into.setProperty("draftLength", draft != nullptr ? draft->lengthBeats : 0.0);
        std::map<int, std::vector<int>> byPitch;
        for (const auto& [key, hits] : owner_.cells_)
            byPitch[static_cast<int>(key / 1000000)].push_back(static_cast<int>(key % 1000000));
        juce::StringArray rows;
        for (auto& [pitch, steps] : byPitch) {
            std::sort(steps.begin(), steps.end());
            juce::StringArray list;
            for (const int step : steps)
                list.add(juce::String(step));
            rows.add(juce::String(pitch) + ":" + list.joinIntoString(","));
        }
        into.setProperty("heard", owner_.hearNotes_->heardCount());
        into.setProperty("hitCount", static_cast<int>(owner_.cells_.size()));
        into.setProperty("stepCount", owner_.getStepCount());
        juce::StringArray cellStarts; // absolute beats, to compare with the timeline's grid lines
        const auto* clip = owner_.clip();
        for (int i = 0; clip != nullptr && i < std::min(owner_.getStepCount(), 256); ++i)
            cellStarts.add(juce::String(clip->startBeat + owner_.cellGrid().start(i), 4));
        into.setProperty("cellStarts", cellStarts.joinIntoString(","));
        into.setProperty("stackedCells",
                         static_cast<int>(std::count_if(owner_.cells_.begin(), owner_.cells_.end(),
                                                        [](const auto& kv) { return kv.second.ids.size() > 1; })));
        into.setProperty("hits", rows.joinIntoString(";"));
        // The velocity of each hit as `pitch:step=velocity,...`, and whether an undo's glide still runs on any of them.
        std::map<drumgrid::CellKey, int> velocities;
        for (const auto& [key, hits] : owner_.cells_)
            velocities[key] = owner_.shownHits(key).velocity;
        juce::StringArray velocityList, stackedList;
        for (const auto& [key, velocity] : velocities)
            velocityList.add(juce::String(static_cast<int>(key / 1000000)) + ":" +
                             juce::String(static_cast<int>(key % 1000000)) + "=" + juce::String(velocity));
        into.setProperty("velocities", velocityList.joinIntoString(","));
        into.setProperty("velocityGliding", owner_.isVelocityGlideActive());
        for (const auto& [key, velocity] : velocities) {
            const auto hits = owner_.shownHits(key);
            juce::StringArray each;
            for (const auto& block : hits.blocks)
                each.add(juce::String(block.velocity));
            if (each.size() > 1)
                stackedList.add(juce::String(static_cast<int>(key / 1000000)) + ":" +
                                juce::String(static_cast<int>(key % 1000000)) + "=" + each.joinIntoString("+"));
        }
        into.setProperty("stackedLoudness", stackedList.joinIntoString(","));
        into.setProperty("blocksGliding", owner_.isBlockGlideActive());
        juce::StringArray rowColours;
        for (const auto& slot : owner_.slots_)
            rowColours.add(juce::String(slot.lane.pitch) + ":" +
                           owner_.drawnRowColour(slot.lane.pitch).toDisplayString(false));
        into.setProperty("rowColours", rowColours.joinIntoString(","));
        juce::StringArray playsAt, repeatsAt, rowEnds;
        const auto beatText = [](double beat) {
            return juce::String(beat, 5).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        };
        const auto at = [&](int pitch, double beat) { return juce::String(pitch) + "@" + beatText(beat); };
        for (const auto& [key, velocity] : velocities) {
            const int pitch = static_cast<int>(key / 1000000), step = static_cast<int>(key % 1000000);
            const auto marks = owner_.getCellMarks(owner_.rowOfPitch(pitch), step);
            const double cellStart = owner_.cellGrid().start(step), stepBeats = owner_.getStepBeats();
            if (marks.playsOffStart)
                playsAt.add(at(pitch, cellStart + marks.playOffset * stepBeats));
            const auto& hits = owner_.cells_.at(key);
            const double first = (marks.playsOffStart ? marks.playOffset : hits.offset);
            juce::StringArray strikes;
            for (int i = 0; hits.repeat > 1 && i < hits.repeat; ++i)
                strikes.add(beatText(cellStart + (first + hits.repeatCells * i / hits.repeat) * stepBeats));
            if (!strikes.isEmpty())
                repeatsAt.add(juce::String(pitch) + "@" + strikes.joinIntoString("+"));
        }
        for (const auto& slot : owner_.slots_)
            if (const double end = owner_.shownRowLengthBeats(slot.lane.pitch); end > 0.0)
                rowEnds.add(at(slot.lane.pitch, end));
        into.setProperty("playsAt", playsAt.joinIntoString(","));
        into.setProperty("repeatsAt", repeatsAt.joinIntoString(","));
        into.setProperty("rowEnds", rowEnds.joinIntoString(","));
        into.setProperty("stroke", owner_.gesture_.kind == Gesture::Kind::Stroke);
        juce::StringArray selected; // `pitch:step` of every selected cell
        for (int row = 0; row < owner_.getLaneCount(); ++row)
            for (int step = 0; step < owner_.getStepCount(); ++step)
                if (owner_.isCellSelected(row, step))
                    selected.add(juce::String(owner_.getLanePitch(row)) + ":" + juce::String(step));
        into.setProperty("selection", selected.joinIntoString(","));
        into.setProperty("selectedCount", owner_.getSelectedCellCount());
        into.setProperty("copyDragging", owner_.isCopyDragging());
        into.setProperty("firstVisibleBeat", owner_.getViewState().firstVisibleBeat);
        into.setProperty("edgeScrolling", owner_.isEdgeScrollRunningForTest());
        into.setProperty("focusRow", owner_.focus_.row);
        into.setProperty("kickRow", owner_.rowOfPitch(36));
        into.setProperty("focusStep", owner_.focus_.step);
        into.setProperty("ringShown", owner_.focusRingKey().has_value()); // false after a press or a shortcut on one
        into.setProperty("focused", focusedNameIn(owner_)); // the Tab walk's stop, read as a screen reader names it
        into.setProperty("density", owner_.extras_->density.getValue()); // of the picked drum
        into.setProperty("chance", owner_.extras_->chance.getValue());
        into.setProperty("variation", owner_.extras_->variation.getValue());
        into.setProperty("addedHits", owner_.extras_->marks.addedCount()); // by the pass that plays, or the first one
        into.setProperty("skippedHits", owner_.extras_->marks.skippedCount());
        into.setProperty("clipLoop", owner_.clipLoop_->isPlaying());            // the Play clip button is lit
        into.setProperty("clipLoopRunning", owner_.clipLoop_->isLoopRunning()); // the track's module runs the loop
        into.setProperty("clipLoopWaiting", owner_.clipLoop_->isWaitingForSongStop());
    }

private:
    const DrumMachineComponent& owner_;
};

void DrumMachineComponent::attachStateProbe() {
    stateProbe_ = std::make_unique<StateProbe>(*this);
    addChildComponent(*stateProbe_);
    stateProbe_->setBounds(0, 0, 1, 1);
}

} // namespace synth::ui
