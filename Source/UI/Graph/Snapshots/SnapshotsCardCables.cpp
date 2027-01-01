// SnapshotsCardCables.cpp -- cables on a card's snapshot ring: they end on the panel's knob while it shows and on the
// Snapshots button otherwise; a cable let go on the button picks which of the ring's inputs it goes to. Also the rings
// that show on the card's own knobs how far the moving ring takes them.
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "SnapshotPanels.h"
#include "SnapshotRingMotion.h"
#include "SnapshotsCard.h"
#include "SnapshotsCardTestHooks.h"
#include "SnapshotsPanel.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/ModuleComponentInternal.h"
#include "UI/Graph/PluginKnobPicker/HostedModTargetPicker.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/Graph/PortPanel/PortPanelController.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr float kDotInset = 2.0f; // the dot's centre, in from the chip's corner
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
        if (snapshots().channelFor(axis) == channel)
            return true;
    return false;
}

juce::Slider* SnapshotsCard::knobForChannel(int channel) const {
    if (!open_ || panel_ == nullptr)
        return nullptr;
    for (int axis = 0; axis < kAxes; ++axis)
        if (snapshots().channelFor(axis) == channel && panel_->isKnobShown(axis))
            return &panel_->knob(axis);
    return nullptr;
}

juce::Rectangle<int> SnapshotsCard::knobBoundsOnCard(const juce::Slider& knob) const {
    return knob.getBounds() + panel_->getPosition() - card_.getPosition();
}

juce::RangedAudioParameter* SnapshotsCard::paramForChannel(int channel) const {
    for (int axis = 0; panel_ != nullptr && axis < kAxes; ++axis)
        if (snapshots().channelFor(axis) == channel)
            return panel_->param(axis);
    return nullptr;
}

int SnapshotsCard::newestSnapChannel() const {
    int channel = -1;
    juce::uint32 newest = 0;
    for (const auto& cable : editor().buildVisibleCables())
        if (cable.destNodeId == map_.node.uid && isSnapChannel(cable.destChannel) &&
            (channel < 0 || cable.id.attenUid > newest)) {
            channel = cable.destChannel;
            newest = cable.id.attenUid;
        }
    // A cable from inside a folded macro is not drawn, and moves the ring all the same.
    if (channel < 0 && moduleCard() == nullptr)
        for (const auto& info : editor().getCachedModDisplayInfo())
            if (info.destNodeID == map_.node && isSnapChannel(info.destChannelIndex) &&
                (channel < 0 || info.attenuverterNodeID.uid > newest)) {
                channel = info.destChannelIndex;
                newest = info.attenuverterNodeID.uid;
            }
    return channel;
}

std::vector<int> SnapshotsCard::parkedChannels() const {
    std::vector<int> parked;
    for (int axis = 0; axis < kAxes; ++axis)
        if (const int channel = snapshots().channelFor(axis); knobForChannel(channel) == nullptr && sourcesOn(axis) > 0)
            parked.push_back(channel);
    return parked;
}

juce::ApplicationProperties* SnapshotsCard::appProperties() const { return editor().getModDot().host.appProperties; }

int SnapshotsCard::sourcesOn(int axis) const {
    return editor().getModDot().knobSourceCount(map_.node, snapshots().channelFor(axis));
}

juce::AudioProcessorGraph::NodeID SnapshotsCard::nodeId() const { return map_.node; }

juce::String SnapshotsCard::title() const { return host_->title(); }

juce::Point<float> SnapshotsCard::landingOnCanvas(int axis) const {
    return landingOnCard(snapshots().channelFor(axis)).value_or(juce::Point<float>()) + card_.getPosition().toFloat();
}

std::optional<juce::Point<float>> SnapshotsCard::landingOnCard(int channel) const {
    const auto* knob = knobForChannel(channel);
    if (knob == nullptr)
        return std::nullopt;
    const auto bounds = knobBoundsOnCard(*knob).toFloat();
    return ::detail::modRingPointForNorm(
        ::detail::modRingCentreFor(*knob, bounds),
        ::detail::modRingRadiusFor(bounds) + ::detail::knobLandingRadiusOffsetFor(*knob), 0.0f);
}

float SnapshotsCard::landingDotDiameter() { return ModuleComponent::kKnobLandingDotDiameter; }

std::vector<graph_editor_types::VisibleCable> SnapshotsCard::undrawnCables() const {
    std::vector<graph_editor_types::VisibleCable> undrawn;
    if (moduleCard() != nullptr || map_.node.uid == 0 || !card_.isVisible())
        return undrawn;
    const auto& drawn = editor().buildVisibleCables();
    for (const auto& routing : editor().getCachedModRoutings()) {
        if (routing.destNodeID != map_.node || !isSnapChannel(routing.destChannelIndex))
            continue;
        graph_editor_types::VisibleCable cable;
        cable.id = {routing.sourceNodeID.uid, routing.sourceChannelIndex, routing.destNodeID.uid,
                    routing.destChannelIndex, routing.attenuverterNodeID.uid};
        if (std::any_of(drawn.begin(), drawn.end(), [&](const auto& other) { return other.id == cable.id; }))
            continue;
        cable.kind = graph_editor_types::VisibleCable::Kind::ModRouting;
        cable.signal = CableSignal::ModCV;
        cable.sourceCategory =
            ::detail::categoryForNode(SnapshotPanels::graphOf(editor()).getNodeForId(routing.sourceNodeID));
        cable.destNodeId = cable.id.dstUid;
        cable.destChannel = cable.id.dstPort;
        const auto knob = landingOnCard(cable.destChannel);
        cable.landsOnKnob = knob.has_value();
        cable.parkedEnd = cable.endsOnSnapshotsButton = !knob.has_value();
        cable.p2 = card_.getPosition().toFloat() + knob.value_or(button_.getPosition().toFloat() + button_.dotCentre());
        undrawn.push_back(cable);
    }
    return undrawn;
}

juce::Colour SnapshotsCard::cableEndColour(GraphEditor& editor, const graph_editor_types::VisibleCable& cable) {
    const auto focused = editor.getPortPanel().highlightedCable();
    const bool dimmed = focused.has_value() && *focused != cable.id;
    return editor.colourForCable(cable).withMultipliedAlpha(dimmed ? kPortPanelDimAlpha : 1.0f);
}

void SnapshotsCard::stepSources(int axis, juce::Slider& knob, float delta) {
    editor().getModDot().step(map_.node, snapshots().channelFor(axis), knob, delta);
}

void SnapshotsCard::openSources(int axis, ModDotButton& dot) {
    if (auto& click = editor().getModDot().onModDotClicked)
        click(map_.node, snapshots().channelFor(axis), dot);
}

ModDotButton* SnapshotsCard::modDotButton(int channel) const {
    for (int axis = 0; open_ && panel_ != nullptr && axis < kAxes; ++axis)
        if (snapshots().channelFor(axis) == channel)
            return panel_->modDotButton(axis);
    return nullptr;
}

int SnapshotsCard::channelForPoint(juce::Point<int> cardPoint) const {
    for (int axis = 0; axis < kAxes; ++axis)
        if (const auto* knob = knobForChannel(snapshots().channelFor(axis));
            knob != nullptr && knobBoundsOnCard(*knob).contains(cardPoint))
            return snapshots().channelFor(axis);
    return -1;
}

int SnapshotsCard::channelOfControl(const juce::Component* control) const {
    if (const auto* dot = dynamic_cast<const ModDotButton*>(control))
        control = dot->getKnob();
    for (int axis = 0; control != nullptr && axis < kAxes; ++axis)
        if (knobForChannel(snapshots().channelFor(axis)) == control)
            return snapshots().channelFor(axis);
    return -1;
}

bool SnapshotsCard::isOverButton(juce::Point<int> cardPoint) const { return button_.getBounds().contains(cardPoint); }

void SnapshotsCard::setDropChannel(int channel) {
    button_.setDropTarget(channel == ModuleComponent::kSnapshotsButtonDropChannel);
    if (panel_ == nullptr)
        return;
    int over = -1;
    for (int axis = 0; axis < kAxes; ++axis)
        if (snapshots().channelFor(axis) == channel)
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
    if (!snapshots().isBlending()) {
        if (editor().onDropRefused)
            editor().onDropRefused("Save two snapshots first, then a cable here can move the ring between them");
        return;
    }
    std::vector<ModMatrixPicker::Item> items;
    const int axes = snapshots().is3D() ? kAxes : kAxes - 1;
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
    const auto nodeId = map_.node;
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
    picker->setAccessibleNames("Move the snapshot ring of " + title(), "Search the ring's inputs");
    openModTargetPicker(std::move(picker), card_, screenPos, test_hooks::snapTargetPickerHookForTest());
}

bool SnapshotsCard::connectAt(juce::AudioProcessorGraph::NodeID source, int sourceJack, juce::Point<int> screenPos) {
    const int channel = channelForPoint(card_.getLocalPoint(nullptr, screenPos));
    if (channel < 0)
        return false;
    PortConnector::connectJacks(editor(), source, sourceJack, map_.node,
                                module().mapInputChannel(channel).visibleJackIndex, /*isMidi=*/false,
                                /*recordUndo=*/true);
    return true;
}

// ---- moving ends ----

void SnapshotsCard::cableEndsWillMove() {
    if (!detached_)
        host_->glideCableEnds();
}

void SnapshotsCard::cableEndsMoved() {
    if (detached_)
        return;
    host_->syncParkedDots();
    editor().notifyModuleContentChanged();
}

// ---- the rings on the card's knobs ----

std::optional<float> SnapshotsCard::ringBase(const juce::AudioProcessorParameter* param,
                                             const juce::Slider& knob) const {
    if (detached_)
        return std::nullopt;
    for (const auto& control : host_->controls())
        if (param != nullptr ? control.param == param : control.component == &knob && control.hosted)
            if (const auto shown = shownWhileDriven(control); shown || param == nullptr)
                return shown;
    return std::nullopt;
}

juce::Slider* SnapshotsCard::ringKnob(int channel) const {
    if (channel < 0 || detached_)
        return nullptr;
    for (const auto& control : host_->controls())
        if (ringChannelOf(*control.param, control.hosted) == channel)
            if (auto* slider = dynamic_cast<juce::Slider*>(control.component); slider != nullptr && slider->isVisible())
                return slider;
    return nullptr;
}

const std::vector<ModulationDisplayInfo>& SnapshotsCard::ringInfos() {
    ringInfos_.clear();
    for (const auto& info : editor().getCachedModDisplayInfo())
        if (info.destNodeID == map_.node && !isSnapChannel(info.destChannelIndex))
            ringInfos_.push_back(info);
    if (const SnapshotRingMotion motion(editor()); !detached_ && motion.movesAny())
        motion.addTo(ringInfos_, host_->controls());
    return ringInfos_;
}

bool SnapshotsCard::tickRings() { return open_ && panel_ != nullptr && panel_->tickRings(); }

} // namespace synth::ui
