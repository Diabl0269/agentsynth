// PortConnectionsPanelPages.cpp -- the panel's second page and what feeds it: "Add destination" swaps the list for the
// search page (a cross-fade while the height settles), a pick connects, "Pick on canvas" picks a jack or knob on the
// canvas. docs/layout/cables.md#port-connections-panel.

#include "PortConnectionsPanel.h"

#include "AudioEngine/AudioEngine.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "PortModuleMatch.h"
#include "PortPanelController.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotMotion.h"
#include "UI/Graph/ModDot/ModDotPanelFrame.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PluginKnobPicker/HostedModTargetPicker.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Layout/ReducedMotion.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {

ModuleComponent* moduleCardFor(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node) {
    for (auto* card : editor.getModuleComponents())
        if (card != nullptr && card->getNodeId() == node)
            return card;
    return nullptr;
}

// The body of a plugin's card takes a cable from an output as "one of its parameters": the list a drag opens there.
bool opensParameterList(GraphEditor& editor, const PortRef& from, juce::AudioProcessorGraph::NodeID node) {
    if (from.isInput || from.isMidi || from.node == node)
        return false;
    auto* graphNode = editor.getAudioEngine().getGraph().getNodeForId(node);
    auto* hosted = graphNode != nullptr ? dynamic_cast<HostedPluginModule*>(graphNode->getProcessor()) : nullptr;
    return hosted != nullptr && hosted->hasInstance();
}

// The name of a knob whose channel is only a stand-in; empty when `index` names no such knob.
juce::String unboundKnobName(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node, int index) {
    auto* card = moduleCardFor(editor, node);
    if (card == nullptr || index > ModuleComponent::kUnboundHostedKnobChannelBase)
        return {};
    return modTargetParamName(*card, card->hostedParamForDropChannel(index));
}

bool sameTargets(const std::vector<PortTargetModule>& a, const std::vector<PortTargetModule>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const PortTargetModule& x, const PortTargetModule& y) {
        return x.node == y.node && x.title == y.title &&
               std::equal(x.targets.begin(), x.targets.end(), y.targets.begin(), y.targets.end(),
                          [](const PortTarget& s, const PortTarget& t) {
                              return s.kind == t.kind && s.jack == t.jack && s.knobChannel == t.knobChannel &&
                                     s.connected == t.connected;
                          });
    });
}

} // namespace

int PortConnectionsPanel::preferredHeight() const { return settledHeight(searchOpen_); }

int PortConnectionsPanel::settledHeight(bool searchOpen) const {
    return searchOpen ? searchPage_->preferredHeight() : desiredHeight_;
}

// The panel is the list page and the search page laid over one another. Each keeps its own height; the panel's edge
// follows a mix of the two as far as the swap has got, and each page's alpha is its share of it. Under Reduce Motion
// the height is the new page's from the first frame, so only the fade is seen.
void PortConnectionsPanel::applyPages() {
    const float a = searchAmount_;
    listLayer_.setAlpha(1.0f - a);
    listLayer_.setVisible(a < 1.0f);
    searchPage_->setAlpha(a);
    searchPage_->setVisible(a > 0.0f);
    const int searchHeight = searchPage_->preferredHeight();
    searchPage_->setBounds(0, 0, kWidth, searchHeight);
    const int height = heightFollowsFade_
                           ? juce::roundToInt((float)desiredHeight_ + (float)(searchHeight - desiredHeight_) * a)
                           : settledHeight(searchOpen_);
    if (height != getHeight() || getWidth() != kWidth)
        setSize(kWidth, height);
    heightChanged();
    repaint();
}

void PortConnectionsPanel::applyPageTweenAt(float t) {
    searchAmount_ = pageFrom_ + (pageTo_ - pageFrom_) * t;
    applyPages();
}

void PortConnectionsPanel::setSearchOpen(bool open) {
    if (searchOpen_ == open)
        return;
    searchOpen_ = open;
    if (open) {
        stopPick();
        refreshTargets();
        searchPage_->reset();
    } else if (controller_ != nullptr) {
        controller_->clearPreview(); // no row of the page is under the pointer any more
    }
    split_.setLeftLit(open);
    const bool focusWasInSearch = searchPage_->isParentOf(juce::Component::getCurrentlyFocusedComponent());
    listLayer_.setInterceptsMouseClicks(!open, !open);
    searchPage_->setInterceptsMouseClicks(open, open);

    pageFrom_ = searchAmount_;
    pageTo_ = open ? 1.0f : 0.0f;
    const auto settle = [this, open, focusWasInSearch] {
        searchAmount_ = pageTo_;
        heightFollowsFade_ = true;
        applyPages();
        if (open)
            searchPage_->focusEntry();
        else if (focusWasInSearch)
            focusEntry();
    };
    if (!(isShowing() || forceAnimate_)) {
        pageAnim_.stop(pageUpdater_);
        settle();
        return;
    }
    const bool reduced = prefersReducedMotion();
    heightFollowsFade_ = !reduced;
    pageAnim_.start(
        pageUpdater_, reduced ? kPageReducedMs : (open ? kPageInMs : kPageOutMs),
        reduced ? std::function<float(float)>([](float t) { return t; })
                : (open ? std::function<float(float)>(easeOutCubic) : std::function<float(float)>(easeInCubic)),
        [this](float t) { applyPageTweenAt(t); }, settle);
    applyPageTweenAt(0.0f); // frame 0 lands now, so the new height (Reduce Motion) is not a frame late
    if (open)
        searchPage_->focusEntry();
}

// The targets the search page lists and a canvas pick may land on, as of now.
void PortConnectionsPanel::refreshTargets() {
    auto modules = listPortTargets(editor_, port_);
    if (picker_ != nullptr && !sameTargets(modules, pickTargets_)) {
        pickTargets_ = modules;
        picker_->targetsChanged();
    }
    if (searchOpen_)
        searchPage_->setTargets(std::move(modules), listNewModuleTargets(port_));
}

// One undo step (PortPanelController::connect); the list takes the new row in as the page swaps back.
void PortConnectionsPanel::connectTarget(const PortTarget& target) {
    if (controller_ == nullptr || target.connected)
        return;
    stopPick();
    const PortTarget picked = target; // the page's rows are rebuilt by the refresh below
    selectNewRow_ = true;
    const bool connected = controller_->connect(port_, picked);
    if (connected)
        sync();
    selectNewRow_ = false;
    if (!connected)
        return;
    setSearchOpen(false);
}

// ---- Pick on canvas ----

// What a press on `hit` does, and what the pointer says there. Asked for every hover, mark and press, so none of them
// can disagree.
ModDotCanvasPicker::Verdict PortConnectionsPanel::judgePick(const ModDotCanvasPicker::Hit& hit) const {
    using Hit = ModDotCanvasPicker::Hit;
    if (hit.kind == Hit::Kind::Module)
        return judgeModule(hit.node);
    const auto* target = targetAt(hit);
    if (target != nullptr && target->connected)
        return {false, "Connected"};
    if (hit.kind == Hit::Kind::Knob) {
        const auto name = target != nullptr ? target->portName : unboundKnobName(editor_, hit.node, hit.index);
        return name.isEmpty() ? ModDotCanvasPicker::Verdict{false, nothingToConnectText()}
                              : ModDotCanvasPicker::Verdict{true, "Modulate " + name + ", " + newSourceDepthText()};
    }
    if (target == nullptr)
        return {false, nothingToConnectText()};
    return {true, (port_.isInput ? "Connect from " : "Connect to ") + target->portName +
                      (port_.isMidi ? "" : ", full level")};
}

ModDotCanvasPicker::Verdict PortConnectionsPanel::judgeModule(juce::AudioProcessorGraph::NodeID node) const {
    if (opensParameterList(editor_, port_, node))
        return {true, "Modulate a parameter"};
    const auto module = std::find_if(pickTargets_.begin(), pickTargets_.end(),
                                     [node](const PortTargetModule& m) { return m.node == node; });
    if (module == pickTargets_.end())
        return {false, nothingToConnectText()};
    const auto match = matchModule(editor_, port_, *module);
    const bool hasKnobs = std::any_of(module->targets.begin(), module->targets.end(), [](const PortTarget& t) {
        return t.kind == PortTarget::Kind::Knob && !t.connected;
    });
    if (match.kind == ModuleMatch::Kind::Nothing && hasKnobs)
        return {false, "Pick a knob on " + module->title};
    return {match.kind != ModuleMatch::Kind::Nothing, moduleMatchLabel(editor_, port_, match, module->title)};
}

const PortTarget* PortConnectionsPanel::targetAt(const ModDotCanvasPicker::Hit& hit) const {
    return hit.kind == ModDotCanvasPicker::Hit::Kind::Knob
               ? findKnobTarget(pickTargets_, hit.node, hit.index)
               : findJackTarget(pickTargets_, PortRef{hit.node, hit.index, hit.isInput, hit.isMidi});
}

void PortConnectionsPanel::pickHit(const ModDotCanvasPicker::Hit& hit, juce::Point<int> screenPoint) {
    using Hit = ModDotCanvasPicker::Hit;
    if (editor_.getLoadReveal().refuseEdit())
        return;
    if (hit.kind == Hit::Kind::Module) {
        pickModule(hit.node, screenPoint);
        return;
    }
    if (const auto* target = targetAt(hit)) {
        connectTarget(*target);
        return;
    }
    if (hit.kind != Hit::Kind::Knob)
        return;
    // A plugin's or pad's knob that nothing modulates yet has no channel until it is picked.
    auto* card = moduleCardFor(editor_, hit.node);
    const auto channel =
        card != nullptr ? claimModSlotForDrop(*card, hit.index, editor_.onStatusMessage) : std::nullopt;
    if (!channel.has_value())
        return;
    PortTarget knob;
    knob.kind = PortTarget::Kind::Knob;
    knob.node = hit.node;
    knob.knobChannel = *channel;
    connectTarget(knob);
}

void PortConnectionsPanel::pickModule(juce::AudioProcessorGraph::NodeID node, juce::Point<int> screenPoint) {
    if (opensParameterList(editor_, port_, node)) { // as a cable let go on a plugin's card does
        stopPick();
        selectNewRow_ = true;
        if (auto* card = moduleCardFor(editor_, node))
            showHostedModTargetPicker(editor_, *card, port_.node, port_.jack, screenPoint);
        return;
    }
    const auto match = matchModule(editor_, port_, node);
    if (match.kind == ModuleMatch::Kind::Connect)
        connectTarget(match.target);
    if (match.kind != ModuleMatch::Kind::Choose || picker_ == nullptr)
        return;
    std::vector<PickChoice> rows;
    for (const auto& target : match.choices)
        rows.push_back({target.portName, target.connected});
    picker_->showChoices(moduleChoiceHeader(editor_, port_), std::move(rows), screenPoint,
                         [this, targets = match.choices](int index) { connectTarget(targets[(size_t)index]); });
}

void PortConnectionsPanel::startPick() {
    if (picker_ != nullptr)
        return;
    retiredPicker_.reset();
    pickTargets_ = listPortTargets(editor_, port_);
    ModDotCanvasPicker::Rules rules;
    rules.judge = [this](const ModDotCanvasPicker::Hit& hit) { return judgePick(hit); };
    rules.knobs = !port_.isInput && !port_.isMidi;
    rules.title = rules.knobs ? "Pick a jack, knob or module to connect" : "Pick a jack or module to connect";
    picker_ = std::make_unique<ModDotCanvasPicker>(editor_, std::move(rules));
    picker_->onPicked = [this](const ModDotCanvasPicker::Hit& hit, juce::Point<int> at) { pickHit(hit, at); };
    picker_->onEscape = [this] { stopPick(); };
    picker_->begin();
    if (auto* frame = findParentComponentOfClass<ModDotPanelFrame>())
        frame->beginPickThrough(*picker_, split_.rightHalf());
    split_.setRightLit(true);
    juce::AccessibilityHandler::postAnnouncement(
        port_.isInput || port_.isMidi ? "Pick on canvas. Click a jack or module to connect to. Escape stops."
                                      : "Pick on canvas. Click a jack, knob or module to connect to. Escape stops.",
        juce::AccessibilityHandler::AnnouncementPriority::medium);
}

// The layer is parked, not deleted: this can run from inside one of its own event handlers, and it may still be
// fading out.
void PortConnectionsPanel::stopPick() {
    split_.setRightLit(false);
    if (picker_ == nullptr)
        return;
    if (auto* frame = findParentComponentOfClass<ModDotPanelFrame>())
        frame->endPickThrough();
    picker_->end();
    retiredPicker_ = std::move(picker_);
}

void PortConnectionsPanel::togglePick() {
    if (picker_ != nullptr)
        stopPick();
    else
        startPick();
}

} // namespace synth::ui
