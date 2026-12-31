// SnapshotsCardCables.cpp -- cables on a card's snapshot ring: they end on the panel's knob while it shows and on the
// Snapshots button otherwise; a cable let go on the button picks which of the ring's inputs it goes to. Also the rings
// that show on the card's own knobs how far the moving ring takes them.
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/HostedSnapshots.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "SnapshotKnobDisplay.h"
#include "SnapshotPanels.h"
#include "SnapshotsCard.h"
#include "SnapshotsCardTestHooks.h"
#include "SnapshotsPanel.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PluginKnobPicker/HostedModTargetPicker.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/Graph/PortPanel/PortPanelController.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kRingChannelBase = 10000;         // past every real input channel
constexpr int kHostedRingChannelBase = 1000000; // a plugin's parameters count from 0 too
constexpr float kDotInset = 2.0f;               // the dot's centre, in from the chip's corner
constexpr float kDiffers = 1.0e-3f;

int ringChannelOf(const juce::AudioProcessorParameter& param, bool hosted) {
    return (hosted ? kHostedRingChannelBase : kRingChannelBase) + param.getParameterIndex();
}
} // namespace

// ---- the button ----

SnapshotsButton::SnapshotsButton()
    : CardIconToggle(Glyph::snapshots, actiontext::kSnapshots, actiontext::kSnapshotsTip) {}

juce::Point<float> SnapshotsButton::dotCentre() const {
    const auto chip = cardChipIn(getLocalBounds());
    return {chip.getRight() - kDotInset, chip.getY() + kDotInset};
}

// The dot is the card's to press, as every parked cable end is, so a press on it falls through.
bool SnapshotsButton::hitTest(int x, int y) {
    if (dotIsLive && dotCentre().getDistanceFrom({(float)x, (float)y}) <= kDotReach && dotIsLive())
        return false;
    return CardIconToggle::hitTest(x, y);
}

void SnapshotsButton::setDropTarget(bool target) {
    if (std::exchange(dropTarget_, target) != target)
        repaint();
}

void SnapshotsButton::paintOverChildren(juce::Graphics& g) {
    if (!dropTarget_)
        return;
    g.setColour(synth::theme::themeOf(*this).colors.accent);
    g.drawRoundedRectangle(cardChipIn(getLocalBounds()).expanded(2.0f), kCardChipCorner + 2.0f, 2.0f);
}

// ---- where a cable ends ----

bool SnapshotsCard::isSnapTarget(const ModulationTarget& target) { return isSnapParamId(target.paramId); }

bool SnapshotsCard::isSnapChannel(int channel) const {
    for (int axis = 0; axis < kAxes; ++axis)
        if (snapshots_.channelFor(axis) == channel)
            return true;
    return false;
}

juce::Slider* SnapshotsCard::knobForChannel(int channel) const {
    if (!open_ || panel_ == nullptr)
        return nullptr;
    for (int axis = 0; axis < kAxes; ++axis)
        if (snapshots_.channelFor(axis) == channel && panel_->isKnobShown(axis))
            return &panel_->knob(axis);
    return nullptr;
}

juce::Rectangle<int> SnapshotsCard::knobBoundsOnCard(const juce::Slider& knob) const {
    return knob.getBounds() + panel_->getPosition() - card_.getPosition();
}

juce::RangedAudioParameter* SnapshotsCard::paramForChannel(int channel) const {
    for (int axis = 0; panel_ != nullptr && axis < kAxes; ++axis)
        if (snapshots_.channelFor(axis) == channel)
            return panel_->param(axis);
    return nullptr;
}

int SnapshotsCard::newestSnapChannel() const {
    int channel = -1;
    juce::uint32 newest = 0;
    for (const auto& cable : editor().buildVisibleCables())
        if (cable.destNodeId == card_.getNodeId().uid && isSnapChannel(cable.destChannel) &&
            (channel < 0 || cable.id.attenUid > newest)) {
            channel = cable.destChannel;
            newest = cable.id.attenUid;
        }
    return channel;
}

juce::ApplicationProperties* SnapshotsCard::appProperties() const { return editor().getModDot().host.appProperties; }

int SnapshotsCard::sourcesOn(int axis) const {
    return editor().getModDot().knobSourceCount(card_.getNodeId(), snapshots_.channelFor(axis));
}

juce::AudioProcessorGraph::NodeID SnapshotsCard::nodeId() const { return card_.getNodeId(); }

juce::String SnapshotsCard::title() const { return card_.cardTitle(); }

juce::Point<float> SnapshotsCard::landingOnCanvas(int axis) const {
    const auto onCard = card_.getModTargetKnobAnchor(snapshots_.channelFor(axis)).value_or(juce::Point<float>());
    return onCard + card_.getPosition().toFloat();
}

float SnapshotsCard::landingDotDiameter() { return ModuleComponent::kKnobLandingDotDiameter; }

juce::Colour SnapshotsCard::cableEndColour(GraphEditor& editor, const graph_editor_types::VisibleCable& cable) {
    const auto focused = editor.getPortPanel().highlightedCable();
    const bool dimmed = focused.has_value() && *focused != cable.id;
    return editor.colourForCable(cable).withMultipliedAlpha(dimmed ? kPortPanelDimAlpha : 1.0f);
}

void SnapshotsCard::stepSources(int axis, juce::Slider& knob, float delta) {
    editor().getModDot().step(card_.getNodeId(), snapshots_.channelFor(axis), knob, delta);
}

void SnapshotsCard::openSources(int axis, ModDotButton& dot) {
    if (auto& click = editor().getModDot().onModDotClicked)
        click(card_.getNodeId(), snapshots_.channelFor(axis), dot);
}

ModDotButton* SnapshotsCard::modDotButton(int channel) const {
    for (int axis = 0; open_ && panel_ != nullptr && axis < kAxes; ++axis)
        if (snapshots_.channelFor(axis) == channel)
            return panel_->modDotButton(axis);
    return nullptr;
}

int SnapshotsCard::channelForPoint(juce::Point<int> cardPoint) const {
    for (int axis = 0; axis < kAxes; ++axis)
        if (const auto* knob = knobForChannel(snapshots_.channelFor(axis));
            knob != nullptr && knobBoundsOnCard(*knob).contains(cardPoint))
            return snapshots_.channelFor(axis);
    return -1;
}

int SnapshotsCard::channelOfControl(const juce::Component* control) const {
    if (const auto* dot = dynamic_cast<const ModDotButton*>(control))
        control = dot->getKnob();
    for (int axis = 0; control != nullptr && axis < kAxes; ++axis)
        if (knobForChannel(snapshots_.channelFor(axis)) == control)
            return snapshots_.channelFor(axis);
    return -1;
}

bool SnapshotsCard::isOverButton(juce::Point<int> cardPoint) const { return button_.getBounds().contains(cardPoint); }

void SnapshotsCard::setDropChannel(int channel) {
    button_.setDropTarget(channel == ModuleComponent::kSnapshotsButtonDropChannel);
    if (panel_ == nullptr)
        return;
    int over = -1;
    for (int axis = 0; axis < kAxes; ++axis)
        if (snapshots_.channelFor(axis) == channel)
            over = axis;
    panel_->setDropAxis(over);
}

// ---- a cable let go on the button ----

namespace test_hooks {
std::function<void(std::unique_ptr<ModMatrixPicker>)>& snapTargetPickerHookForTest() {
    static std::function<void(std::unique_ptr<ModMatrixPicker>)> hook;
    return hook;
}
} // namespace test_hooks

void SnapshotsCard::takeDrop(juce::AudioProcessorGraph::NodeID source, int sourceJack, juce::Point<int> screenPos) {
    if (!snapshots_.isBlending()) {
        if (editor().onDropRefused)
            editor().onDropRefused("Save two snapshots first, then a cable here can move the ring between them");
        return;
    }
    std::vector<ModMatrixPicker::Item> items;
    const int axes = snapshots_.is3D() ? kAxes : kAxes - 1;
    static constexpr const char* names[] = {"Snap X", "Snap Y", "Snap Z"};
    for (int axis = 0; axis < axes; ++axis) {
        ModMatrixPicker::Item item;
        item.id = axis + 1;
        item.text = names[axis];
        if (sourcesOn(axis) > 0)
            item.detail = "Modulated";
        items.push_back(std::move(item));
    }
    const juce::Component::SafePointer<GraphEditor> safeEditor(&editor());
    const auto nodeId = card_.getNodeId();
    auto picker = std::make_unique<ModMatrixPicker>(
        "input", std::move(items), 0, [safeEditor, nodeId, source, sourceJack](int id) {
            if (safeEditor == nullptr)
                return;
            auto* node = SnapshotPanels::graphOf(*safeEditor).getNodeForId(nodeId);
            auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
            const auto* snapshots = module != nullptr ? module->getSnapshots() : nullptr;
            if (snapshots == nullptr || !snapshots->isBlending() || id < 1 || id > kAxes)
                return;
            PortConnector::connectJacks(*safeEditor, source, sourceJack, nodeId,
                                        module->mapInputChannel(snapshots->channelFor(id - 1)).visibleJackIndex,
                                        /*isMidi=*/false, /*recordUndo=*/true);
        });
    picker->setAccessibleNames("Move the snapshot ring of " + card_.cardTitle(), "Search the ring's inputs");
    openModTargetPicker(std::move(picker), card_, screenPos, test_hooks::snapTargetPickerHookForTest());
}

// ---- moving ends ----

void SnapshotsCard::cableEndsWillMove() {
    if (!detached_)
        card_.glideCableEnds();
}

void SnapshotsCard::cableEndsMoved() {
    if (detached_)
        return;
    card_.syncParkedDotButtons();
    editor().notifyModuleContentChanged();
}

// ---- the rings on the card's knobs ----

std::optional<float> SnapshotsCard::ringBase(const juce::AudioProcessorParameter* param,
                                             const juce::Slider& knob) const {
    if (detached_)
        return std::nullopt;
    if (param == nullptr) {
        const auto* entry = card_.midiLearnableRegistry_->find(&knob);
        const bool driven = entry != nullptr && entry->hosted && display_->drives(*entry->param);
        return driven ? std::optional((float)knob.getValue()) : std::nullopt;
    }
    if (!display_->drives(*param))
        return std::nullopt;
    for (const auto& entry : card_.midiLearnableRegistry_->entries())
        if (entry.param == param)
            if (const auto* slider = dynamic_cast<const juce::Slider*>(entry.component))
                return dynamic_cast<const juce::RangedAudioParameter&>(*param).convertTo0to1((float)slider->getValue());
    return std::nullopt;
}

/** A plugin parameter's live value without what its own cable adds, which has a ring of its own. */
float SnapshotsCard::ownLiveValue(const juce::AudioProcessorParameter& hostedParam) const {
    return snapshots_.hosted()->playedValue(hostedParam);
}

juce::Slider* SnapshotsCard::ringKnob(int channel) const {
    if (channel < kRingChannelBase || detached_)
        return nullptr;
    for (const auto& entry : card_.midiLearnableRegistry_->entries())
        if (entry.param != nullptr && ringChannelOf(*entry.param, entry.hosted) == channel)
            if (auto* slider = dynamic_cast<juce::Slider*>(entry.component); slider != nullptr && slider->isVisible())
                return slider;
    return nullptr;
}

// The blend moves the live value under a knob that rests, so the ring is live minus shown. A knob with a cable of its
// own already has a ring, and the two add up as they do in the sound. No depth band: how far the ring's travel can take
// a knob depends on the whole map.
const std::vector<ModulationDisplayInfo>& SnapshotsCard::ringInfos() {
    ringInfos_.clear();
    const auto node = card_.getNodeId();
    bool ringMoves = false;
    for (const auto& info : editor().getCachedModDisplayInfo()) {
        if (info.destNodeID != node)
            continue;
        if (isSnapChannel(info.destChannelIndex))
            ringMoves = ringMoves || !info.isBypassed;
        else
            ringInfos_.push_back(info);
    }
    if (!ringMoves || detached_ || !snapshots_.isBlending())
        return ringInfos_;
    const auto& list = snapshots_.list();
    const auto& params = snapshots_.params();
    const auto targets = module_.getModulationTargets();
    const size_t own = ringInfos_.size();
    const auto add = [&](int channel, float moved, const auto& isItsOwn) {
        bool added = false;
        for (size_t k = 0; k < own; ++k)
            for (const auto& target : targets)
                if (target.channelIndex == ringInfos_[k].destChannelIndex && isItsOwn(target)) {
                    ringInfos_[k].modSignalValue += moved;
                    added = true;
                }
        if (added)
            return;
        ModulationDisplayInfo info{};
        info.destNodeID = node;
        info.destChannelIndex = channel;
        info.modSignalValue = info.modSignalPeak = moved;
        info.amount = 0.0f;
        ringInfos_.push_back(info);
    };
    for (size_t i = 0; i < params.size(); ++i) {
        const auto& param = *params[i];
        const auto differs = [&](const ModuleSnapshot& s) {
            return i < s.values.size() && std::abs(s.values[i] - list.front().values[i]) > kDiffers;
        };
        const int channel = ringChannelOf(param, false);
        const auto* knob = ringKnob(channel);
        if (std::none_of(list.begin(), list.end(), differs) || !display_->drives(param) || snapshots_.isHandOn(param) ||
            knob == nullptr)
            continue;
        add(channel, param.getValue() - ringBase(&param, *knob).value_or(shownValueOf(param)),
            [&](const ModulationTarget& target) { return module_.parameterForModTarget(target) == &param; });
    }
    for (const auto& entry : card_.midiLearnableRegistry_->entries()) {
        const auto* knob = entry.hosted ? dynamic_cast<const juce::Slider*>(entry.component) : nullptr;
        if (knob == nullptr || !knob->isVisible() || snapshots_.isHandOn(*entry.param))
            continue;
        if (const auto base = ringBase(nullptr, *knob))
            add(ringChannelOf(*entry.param, true), ownLiveValue(*entry.param) - *base,
                [&](const ModulationTarget& target) { return target.paramId == entry.paramId; });
    }
    return ringInfos_;
}

bool SnapshotsCard::tickRings() { return open_ && panel_ != nullptr && panel_->tickRings(); }

} // namespace synth::ui
