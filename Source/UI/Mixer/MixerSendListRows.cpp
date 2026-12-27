// Concern: MixerSendList's keyboard row focus -- scrolling a focused row into view, its screen-reader
// text, the level nudge behind Left and Right, and the tooltip for each part of a row.
#include "AppUndoManager.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "MixerDbAccessibilityText.h"
#include "MixerRowLookGlide.h"
#include "MixerRowReveal.h"
#include "MixerRowWash.h"
#include "MixerRowsMotion.h"
#include "MixerSendList.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Layout/PointerState.h"
#include "UI/Mixer/MixerIconColumns.h"
#include "UI/Mixer/MixerSections/MixerSectionViewport.h"
#include <algorithm>

namespace synth::ui {

namespace {
ChannelStripModule* stripOf(juce::AudioProcessorGraph* graph, juce::AudioProcessorGraph::NodeID id) {
    if (graph == nullptr)
        return nullptr;
    auto* node = graph->getNodeForId(id);
    return node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
}
} // namespace

std::vector<juce::String> MixerSendList::entryKeys() const {
    std::vector<juce::String> keys;
    for (const auto& entry : entries_)
        keys.push_back(MixerRowsMotion::sendKey(entry));
    return keys;
}

std::vector<ExitEnterListRow> MixerSendList::motionRows() const {
    std::vector<ExitEnterListRow> rows;
    for (int i = 0; i < (int)entries_.size(); ++i) {
        const auto bounds = getRowBounds(i);
        rows.push_back(
            {MixerRowsMotion::sendKey(entries_[(size_t)i]), (float)bounds.getY(), (float)bounds.getHeight()});
    }
    return rows;
}

MixerSendList::MixerSendList() {
    initLookGlide();
    setUpChildren();
}

MixerSendList::~MixerSendList() = default;

void MixerSendList::initLookGlide() {
    lookGlide_ = std::make_unique<MixerRowLookGlide>(*this, [this] { placeRows(); });
}
void MixerSendList::finishLookGlide() { lookGlide_->finishNow(); }
float MixerSendList::rowGlideYOffset(int row) const { return lookGlide_->yOffsetFor(row); }
float MixerSendList::rowGlideAlpha(int row) const { return lookGlide_->alphaFor(row); }
float MixerSendList::rowGlideDim(int row, float restingDim) const { return lookGlide_->dimFor(row, restingDim); }
float MixerSendList::rowGlideOldNameWeight(int row) const { return lookGlide_->oldNameWeightFor(row); }
juce::String MixerSendList::rowGlideOldName(int row) const { return lookGlide_->oldNameFor(row); }

std::vector<MixerRowLook> MixerSendList::drawnRowLooks() const { return lookGlide_->drawn(rowLooks()); }

void MixerSendList::toggleBypassForRow(int rowIndex) {
    if (rowIndex < 0 || rowIndex >= (int)entries_.size())
        return;
    const bool newBypassed = !entries_[(size_t)rowIndex].bypassed; // what every row of a selection turns to
    const auto looksBefore = drawnRowLooks();
    mutateAndNotify([&, slots = slotsActedOn(rowIndex)] {
        std::vector<int> changed;
        for (const int slot : slots)
            if (synth::setSendBypassed(*graph_, stripNodeId_, slot, newBypassed))
                changed.push_back(rowOfSlot(slot));
        // The rows read right even where nothing rebuilds the list afterwards (a bare list in a test).
        for (const int row : changed)
            entries_[(size_t)row].bypassed = newBypassed;
        startLookGlide(looksBefore, true); // the dim eases to its new look, it does not pop
        for (const int row : changed)
            applyBypassLook(row);
        return !changed.empty();
    });
}

bool MixerSendList::startLookGlide(const std::vector<MixerRowLook>& before, bool dimOnly) {
    // A send's key is its slot, and a move swaps what the slots hold. A row whose name now sits in another old slot
    // is that send, moved: it leaves from there. A name nobody had before is a retarget, which stays in its slot.
    const auto now = rowLooks();
    std::vector<MixerRowLook> from;
    for (const auto& look : now) {
        const auto same = std::find_if(before.begin(), before.end(), [&](const auto& r) { return r.key == look.key; });
        auto moved = std::find_if(before.begin(), before.end(), [&](const auto& r) { return r.name == look.name; });
        if (same != before.end() && same->name == look.name)
            moved = same;
        if (moved != before.end() && (same == before.end() || same->name != look.name)) {
            auto leaving = *moved;
            leaving.key = look.key;
            from.push_back(leaving);
        } else if (same != before.end()) {
            from.push_back(*same);
        }
    }
    for (int i = 0; i < (int)now.size(); ++i)
        for (const auto& old : from)
            if (old.key == now[(size_t)i].key && old.reveal > 0.5f)
                reveal_->snapShown(i);
    const bool started = lookGlide_->start(from, now, dimOnly);
    placeRows();
    return started;
}

std::vector<MixerRowLook> MixerSendList::rowLooks() const {
    std::vector<MixerRowLook> looks;
    for (int i = 0; i < (int)entries_.size(); ++i) {
        const auto& entry = entries_[(size_t)i];
        looks.push_back({MixerRowsMotion::sendKey(entry), (float)(i * kRowHeight), entry.bypassed ? 1.0f : 0.0f,
                         entry.targetName, reveal_->amount(i)});
    }
    return looks;
}

juce::Rectangle<int> MixerSendList::getRemoveBoundsForTest(int rowIndex) const {
    return getRowBounds(rowIndex).removeFromRight(mixer_columns::kToggleColumnWidth);
}

float MixerSendList::getRowRevealForTest(int rowIndex) const { return reveal_->amount(rowIndex); }

void MixerSendList::pressFromButton(int rowIndex) {
    if (onRowPressed)
        onRowPressed(rowIndex, true);
}

bool MixerSendList::isPanOffCentre(int rowIndex) const {
    const auto* knob = getPanKnobForTest(rowIndex);
    return knob != nullptr && std::abs(knob->getValue()) > 0.005;
}

float MixerSendList::preFaderAlpha(int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= (int)entries_.size())
        return 0.0f;
    return entries_[(size_t)rowIndex].preFader ? 1.0f : reveal_->amount(rowIndex);
}

// Right to left: cross, level, pan, bypass, M, Pre/Post. The name stops at the leftmost one a state keeps out.
int MixerSendList::rowNameTrim(int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= (int)entries_.size())
        return 0;
    const auto& entry = entries_[(size_t)rowIndex];
    const int level = mixer_columns::kToggleColumnWidth + kKnobWidth;
    const int pan = level + kPanKnobWidth;
    const int bypass = pan + kBypassWidth;
    const int mute = bypass + kMuteWidth;
    const int all = mute + kToggleWidth;
    const int rest = entry.preFader ? all : entry.muted ? mute : isPanOffCentre(rowIndex) ? pan : level;
    return juce::roundToInt(juce::jmap(reveal_->amount(rowIndex), (float)rest, (float)all));
}

juce::Rectangle<int> MixerSendList::getRowBounds(int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= (int)entries_.size())
        return {};
    return getLocalBounds().withY(rowIndex * kRowHeight).withHeight(kRowHeight);
}

void MixerSendList::setFocusedRow(int rowIndex) {
    focusedRow_ = rowIndex >= 0 && rowIndex < (int)entries_.size() ? rowIndex : -1;
    reveal_->setFocusedRow(focusedRow_);
    if (focusedRow_ >= 0)
        if (auto* viewport = findParentComponentOfClass<MixerSectionViewport>()) {
            const auto row = getRowBounds(focusedRow_);
            viewport->revealRange(row.getY(), row.getBottom());
        }
}

void MixerSendList::setSelectedRows(int first, int last) { wash_->setRange(first, last); }

// The bus it feeds, by uuid, since slots swap their contents on a move; a second send to the same bus counts on.
juce::String MixerSendList::getRowKey(int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= (int)entries_.size())
        return {};
    const auto target = entries_[(size_t)rowIndex].targetNodeId;
    int nth = 0;
    for (int row = 0; row < rowIndex; ++row)
        nth += entries_[(size_t)row].targetNodeId == target ? 1 : 0;
    const auto* node = graph_ != nullptr ? graph_->getNodeForId(target) : nullptr;
    const auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    return (module != nullptr ? juce::String(module->getNodeUuid()) : "none") + ":" + juce::String(nth);
}

// The row a selection passes crosses it: one walk of swaps, so its lanes and MIDI mappings follow in the same step.
bool MixerSendList::stepRow(int rowIndex, int delta) {
    const auto [first, last] = wash_->rowsActedOn(rowIndex);
    const int passed = delta < 0 ? first - 1 : last + 1;
    if (first < 0 || passed < 0 || passed >= (int)entries_.size())
        return false;
    const auto announce = onStepMove; // a move that goes through frees this list
    if (announce)
        announce(true);
    const bool moved = moveRow(passed, delta < 0 ? last : first);
    if (!moved && announce)
        announce(false);
    return moved;
}

juce::String MixerSendList::describeRow(int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= (int)entries_.size())
        return {};
    const auto& entry = entries_[(size_t)rowIndex];
    const bool hasTarget = entry.targetNodeId != juce::AudioProcessorGraph::NodeID{};
    auto text = hasTarget ? "Send to " + entry.targetName : "Send " + juce::String(entry.slot + 1) + " (no target)";
    if (const auto* strip = stripOf(graph_, stripNodeId_))
        if (const auto* level = strip->getSendLevelParameter(entry.slot))
            text << ", " << juce::String(level->get(), 1) << " dB";
    if (entry.muted)
        text << ", muted";
    if (entry.bypassed)
        text << ", bypassed";
    return text;
}

// One undo step per call: the before-state is captured around the parameter's own change gesture, the
// bracket SliderParameterAttachment produces for a knob drag. A move that clamps to the current value
// changes nothing and records nothing.
bool MixerSendList::nudgeLevel(int rowIndex, float deltaDb) {
    if (rowIndex < 0 || rowIndex >= (int)entries_.size())
        return false;
    auto* strip = stripOf(graph_, stripNodeId_);
    auto* level = strip != nullptr ? strip->getSendLevelParameter(entries_[(size_t)rowIndex].slot) : nullptr;
    if (level == nullptr)
        return false;
    const auto range = level->getNormalisableRange();
    const float target = juce::jlimit(range.start, range.end, level->get() + deltaDb);
    if (target == level->get())
        return true;
    if (undoManager_ != nullptr)
        undoManager_->captureBeforeState(*graph_);
    level->beginChangeGesture();
    level->setValueNotifyingHost(range.convertTo0to1(target));
    level->endChangeGesture();
    if (undoManager_ != nullptr)
        undoManager_->pushSnapshotFromCapture(*graph_);
    return true;
}

juce::String MixerSendList::getTooltip() {
    const auto position = synth::ui::pointerIn(*this);
    const int row = rowIndexAt(position);
    if (row < 0)
        return canAddSend() && position.y >= (int)entries_.size() * kRowHeight ? "Add a send to a bus" : juce::String();
    const int fromRight = getWidth() - position.x;
    const int preFaderStart =
        mixer_columns::kToggleColumnWidth + kKnobWidth + kPanKnobWidth + kBypassWidth + kMuteWidth;
    if (fromRight > preFaderStart && fromRight <= preFaderStart + kToggleWidth)
        return "Switch this send between pre-fader and post-fader";
    return "Send to " + entries_[(size_t)row].targetName + ": click to change the target, drag to reorder" +
           (rowKeysText ? "\n" + rowKeysText() : juce::String());
}

} // namespace synth::ui
