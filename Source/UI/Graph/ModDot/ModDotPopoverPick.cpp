// ModDotPopover's "Pick on canvas": which output of the module under the pointer becomes the knob's new source. A press
// on an output jack takes that output; a press on the module takes its one modulation output, or asks which.
// docs/modules/modulation.md#the-mod-dot-menu.

#include "ModDotPopover.h"

#include "AudioEngine/AudioEngine.h"
#include "ModDotController.h"
#include "ModDotPanelFrame.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/Graph/PortPanel/PortModuleMatch.h"
#include <algorithm>

namespace synth::ui {

namespace {

bool isModulationOutput(GraphEditor& editor, const ModSourceItem& item) {
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(item.node);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    const int jacks = module != nullptr ? module->getVisibleOutputPortCount() : 0;
    for (int jack = 0; jack < jacks; ++jack) {
        if (PortConnector::rawSourceChannel(editor, item.node, jack) != item.channel)
            continue;
        const auto roles = jackRoles(editor, PortRef{item.node, jack, false, false});
        return std::find(roles.begin(), roles.end(), PortRole::ModCV) != roles.end();
    }
    return false;
}

// The one source a press on the module itself means: its only free output, or its only free modulation output.
const ModSourceItem* clearSource(GraphEditor& editor, const std::vector<ModDotAddSourcePage::Choice>& sources) {
    const ModSourceItem* only = nullptr;
    const ModSourceItem* onlyModulation = nullptr;
    int free = 0, modulation = 0;
    for (const auto& source : sources) {
        if (source.added)
            continue;
        ++free;
        only = &source.item;
        if (isModulationOutput(editor, source.item)) {
            ++modulation;
            onlyModulation = &source.item;
        }
    }
    return free == 1 ? only : modulation == 1 ? onlyModulation : nullptr;
}

ModDotCanvasPicker::Verdict verdictFor(const ModSourceItem& item) {
    return {true, "Modulate with " + item.label() + ", " + newSourceDepthText()};
}

} // namespace

std::vector<ModDotAddSourcePage::Choice> ModDotPopover::sourcesOf(juce::AudioProcessorGraph::NodeID node) const {
    std::vector<ModDotAddSourcePage::Choice> sources;
    std::copy_if(canvasSources_.begin(), canvasSources_.end(), std::back_inserter(sources),
                 [node](const ModDotAddSourcePage::Choice& c) { return c.item.node == node; });
    return sources;
}

const ModSourceItem* ModDotPopover::sourceAtJack(const ModDotCanvasPicker::Hit& hit) const {
    if (hit.isInput || hit.isMidi)
        return nullptr;
    const int channel = PortConnector::rawSourceChannel(editor_, hit.node, hit.index);
    const auto it =
        std::find_if(canvasSources_.begin(), canvasSources_.end(), [&](const ModDotAddSourcePage::Choice& c) {
            return c.item.node == hit.node && c.item.channel == channel;
        });
    return it != canvasSources_.end() ? &it->item : nullptr;
}

ModDotCanvasPicker::Verdict ModDotPopover::judgePick(const ModDotCanvasPicker::Hit& hit) const {
    const auto sources = sourcesOf(hit.node);
    if (hit.kind == ModDotCanvasPicker::Hit::Kind::Jack) {
        const auto* item = sourceAtJack(hit);
        if (item == nullptr)
            return {false, nothingToConnectText()};
        const bool added = std::any_of(sources.begin(), sources.end(), [item](const ModDotAddSourcePage::Choice& c) {
            return c.added && c.item.channel == item->channel;
        });
        return added ? ModDotCanvasPicker::Verdict{false, "Connected"} : verdictFor(*item);
    }
    if (sources.empty())
        return {false, nothingToConnectText()};
    if (std::all_of(sources.begin(), sources.end(), [](const auto& c) { return c.added; }))
        return {false, "Connected"};
    if (const auto* item = clearSource(editor_, sources))
        return verdictFor(*item);
    return {true, "Modulate from " + sources.front().item.moduleTitle};
}

void ModDotPopover::pickHit(const ModDotCanvasPicker::Hit& hit, juce::Point<int> screenPoint) {
    if (hit.kind == ModDotCanvasPicker::Hit::Kind::Jack) {
        if (const auto* item = sourceAtJack(hit))
            pickSource(ModSourceItem(*item)); // a copy: the pick re-reads the list it points into
        return;
    }
    const auto sources = sourcesOf(hit.node);
    if (const auto* item = clearSource(editor_, sources)) {
        pickSource(*item);
        return;
    }
    if (picker_ == nullptr)
        return;
    std::vector<PickChoice> rows;
    for (const auto& source : sources)
        rows.push_back(
            {source.item.outputLabel.isNotEmpty() ? source.item.outputLabel : source.item.moduleTitle, source.added});
    picker_->showChoices("Modulate " + target_.paramName + " from", std::move(rows), screenPoint,
                         [this, sources](int index) { pickSource(sources[(size_t)index].item); });
}

void ModDotPopover::startPick() {
    if (picker_ != nullptr)
        return;
    retiredPicker_.reset();
    refreshChoicesIfChanged(/*fresh=*/true);
    ModDotCanvasPicker::Rules rules;
    rules.judge = [this](const ModDotCanvasPicker::Hit& hit) { return judgePick(hit); };
    rules.title = "Pick a source module";
    picker_ = std::make_unique<ModDotCanvasPicker>(editor_, std::move(rules));
    picker_->onPicked = [this](const ModDotCanvasPicker::Hit& hit, juce::Point<int> at) { pickHit(hit, at); };
    picker_->onEscape = [this] { stopPick(); };
    picker_->begin();
    if (auto* frame = findParentComponentOfClass<ModDotPanelFrame>())
        frame->beginPickThrough(*picker_, sourcesPage_.splitButton().rightHalf());
    sourcesPage_.splitButton().setRightLit(true);
    juce::AccessibilityHandler::postAnnouncement(
        "Pick on canvas. Click a module or an output jack to add it as a source. Escape stops.",
        juce::AccessibilityHandler::AnnouncementPriority::medium);
}

// The layer is parked, not deleted: this can run from inside one of its own event handlers, and its outline may
// still be fading out.
void ModDotPopover::stopPick() {
    sourcesPage_.splitButton().setRightLit(false);
    if (picker_ == nullptr)
        return;
    if (auto* frame = findParentComponentOfClass<ModDotPanelFrame>())
        frame->endPickThrough();
    picker_->end();
    retiredPicker_ = std::move(picker_);
}

} // namespace synth::ui
