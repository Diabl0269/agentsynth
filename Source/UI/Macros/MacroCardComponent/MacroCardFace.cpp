// MacroCardFace.cpp -- the folded macro card drawing its face: a CardBody of the members' controls, jacks along the top
// and the card sized to the body. MacroCardComponent is declared in MacroCardComponent.h; the faceless card is
// MacroCardComponent.cpp and MacroCardComponentPorts.cpp. docs/layout/macro-cards.md#a-folded-macro-with-a-face.

#include "AudioEngine/AudioEngine.h"
#include "MacroCardComponent.h"
#include "MacroFaceBodyHost.h"
#include "MacroFaceGeometry.h"
#include "MacroPortRepair.h"
#include "MacroPreviewLayout.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyHost.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace {

// A face item's node uuid and parameter id to the member's processor and parameter: only a descendant member that is
// not a port, is a built-in module and has the parameter (the validator's rule, validateMacroFace). Poly is left to the
// face's own switch.
synth::FaceParamResolver makeResolver(GraphEditor& owner, const juce::String& macroId) {
    return [&owner, macroId](const juce::String& uuid, const juce::String& paramId) {
        synth::FaceParam out;
        auto& macros = owner.getMacros();
        const auto* member = macros.findByMember(uuid);
        if (member == nullptr || member->memberIsPort(uuid) || macros.descendantMembers(macroId).count(uuid) == 0)
            return out;
        const auto nodeId = owner.getMacroController().resolveMemberNodeId(uuid);
        auto* node = owner.getAudioEngine().getGraph().getNodeForId(nodeId);
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (module == nullptr || module->getModuleType() == ModuleType::HostedPlugin ||
            synth::isMacroPortModule(module) || paramId == "poly")
            return out;
        out.module = module;
        out.node = nodeId;
        out.param = findParameterByID(module, paramId);
        return out;
    };
}

// The processors a face's items resolve to, in item order (null for one that does not): what a built body is compared
// with, so a removed or replaced member rebuilds it.
std::vector<const juce::AudioProcessor*> resolvedProcessors(const synth::MacroFace& face,
                                                            const synth::FaceParamResolver& resolve) {
    std::vector<const juce::AudioProcessor*> out;
    for (const auto& section : face.layout.sections)
        for (const auto& item : section.items)
            if (const auto* p = std::get_if<synth::CardParamItem>(&item); p != nullptr && p->node.has_value())
                out.push_back(resolve(*p->node, p->paramId).module);
    return out;
}

bool allAliveIn(const std::vector<const juce::AudioProcessor*>& processors, juce::AudioProcessorGraph& graph) {
    return std::all_of(processors.begin(), processors.end(), [&graph](const juce::AudioProcessor* p) {
        if (p == nullptr)
            return true;
        for (auto* node : graph.getNodes())
            if (node->getProcessor() == p)
                return true;
        return false;
    });
}

} // namespace

void MacroCardComponent::syncFace() {
    const auto* macro = owner.getMacros().find(macroId);
    const bool want = macro != nullptr && macro_face::drawsFace(*macro) && owner.getMacros().isVisible(macroId);
    if (!want) {
        if (faceBody_ != nullptr)
            dropFaceBody(allAliveIn(faceProcessors_, owner.getAudioEngine().getGraph()));
        return;
    }
    const auto resolve = makeResolver(owner, macroId);
    auto processors = resolvedProcessors(*macro->face, resolve);
    if (faceBody_ != nullptr && builtFace_ == macro->face && processors == faceProcessors_)
        return;
    if (faceBody_ != nullptr)
        dropFaceBody(allAliveIn(faceProcessors_, owner.getAudioEngine().getGraph()));

    auto host = std::make_unique<synth::MacroFaceBodyHost>(*this);
    faceHost_ = host.get();
    faceBody_ = std::make_unique<synth::CardBody>(std::move(host), macro->face->layout, resolve);
    faceBody_->createViews();
    faceBody_->createParameterWidgets();
    builtFace_ = macro->face;
    faceProcessors_ = std::move(processors);
    nameFaceControls();
    faceBody_->applyDimHints();
    layoutFace();
    repaint();
}

void MacroCardComponent::dropFaceBody(bool processorsAlive) {
    if (faceBody_ == nullptr)
        return;
    faceBody_->releaseViews(processorsAlive);
    faceBody_->releaseBindings(processorsAlive);
    faceBody_.reset(); // the body owns the host and its widgets
    faceHost_ = nullptr;
    builtFace_ = std::nullopt;
    faceProcessors_.clear();
    repaint();
}

bool MacroCardComponent::faceBoundTo(const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) const {
    if (faceBody_ == nullptr)
        return false;
    return std::any_of(
        faceBody_->getPlan().items.begin(), faceBody_->getPlan().items.end(),
        [&nodes](const auto& item) { return std::find(nodes.begin(), nodes.end(), item.node) != nodes.end(); });
}

int MacroCardComponent::getFaceControlCount() const {
    if (faceBody_ == nullptr)
        return 0;
    const auto& items = faceBody_->getPlan().items;
    return (int)std::count_if(items.begin(), items.end(), [](const auto& item) {
        return item.kind != synth::CardBodyItem::Kind::View && item.widget != nullptr;
    });
}

// The rows the card's jacks take on its busier side (a Stereo port with Dual I/O on takes two).
static int jackRowsOf(GraphEditor& owner, const juce::String& macroId) {
    int rows = 0;
    for (const auto& p : owner.getMacroController().macroCardPortLayout(macroId))
        rows = std::max(rows, p.row + 1);
    return rows;
}

// Measure and apply share this: the body from the lowest jack down, then the footer row, then the bottom padding.
int MacroCardComponent::faceMeasuredHeight() const {
    const auto* macro = owner.getMacros().find(macroId);
    if (faceBody_ == nullptr || macro == nullptr)
        return 0;
    const auto g = synth::cardbody::BodyGeometry::forCardWidth(macro_face::cardWidth(*macro->face));
    int y = macro_face::bodyTop(jackRowsOf(owner, macroId));
    y = faceBody_->layout(y, g, false);
    if (faceBody_->hasFooter())
        y = faceBody_->layoutFooter(y, g, false, {});
    return std::max(macro_face::kMinHeight, y + synth::cardbody::kBottomPadding);
}

juce::Point<int> MacroCardComponent::getFaceSize() const {
    const auto* macro = owner.getMacros().find(macroId);
    if (faceBody_ == nullptr || macro == nullptr)
        return {};
    return {macro_face::cardWidth(*macro->face), faceMeasuredHeight()};
}

// While a port shape change glides the card's height, the body rides the card's bottom edge, so it moves with its
// container instead of jumping to the new jack rows; at rest the offset is nothing.
int MacroCardComponent::faceBodyTop() const {
    int top = macro_face::bodyTop(jackRowsOf(owner, macroId));
    if (portGlide_ != nullptr && portGlide_->isLive())
        top += getHeight() - faceMeasuredHeight();
    return top;
}

void MacroCardComponent::layoutFace() {
    if (faceBody_ == nullptr)
        return;
    const auto g = synth::cardbody::BodyGeometry::forCardWidth(getWidth());
    int y = faceBodyTop();
    y = faceBody_->layout(y, g, true);
    if (faceBody_->hasFooter())
        faceBody_->layoutFooter(y, g, true, {});
}

void MacroCardComponent::resized() { layoutFace(); }

void MacroCardComponent::faceContentChanged() {
    if (faceBody_ == nullptr)
        return;
    const auto size = getFaceSize();
    if (size.y != getHeight() && !portGlide_->isLive()) {
        setSize(getWidth(), size.y);
        faceResized();
        return;
    }
    layoutFace();
}

void MacroCardComponent::faceResized() {
    if (auto* macro = owner.getMacros().find(macroId))
        macro->bounds.setHeight(getHeight());
    owner.getMacroController().makeRoomFor("m:" + macroId);
    owner.notifyModuleContentChanged();
}

void MacroCardComponent::faceCableEndsMoved() { owner.notifyModuleContentChanged(); }

bool MacroCardComponent::faceRefusesEdit() const { return owner.getLoadReveal().refuseEdit(); }

std::vector<juce::Rectangle<float>>
MacroCardComponent::faceMemberBoxes(const std::vector<std::set<juce::String>>& memberUuids) const {
    std::vector<std::vector<juce::Rectangle<int>>> controls(memberUuids.size());
    if (faceBody_ != nullptr)
        for (const auto& item : faceBody_->getPlan().items) {
            if (item.widget == nullptr)
                continue;
            auto rect = item.widget->getBounds();
            if (item.label != nullptr)
                rect = rect.getUnion(item.label->getBounds());
            for (size_t i = 0; i < memberUuids.size(); ++i)
                if (memberUuids[i].count(item.faceNode) > 0)
                    controls[i].push_back(rect);
        }
    return macro_preview::faceBoxes(controls, getLocalBounds());
}

// Each face control's name and what it is and whose it is, for a screen reader: "Cutoff, knob, Filter".
void MacroCardComponent::nameFaceControls() {
    if (faceHost_ == nullptr)
        return;
    for (const auto& control : faceHost_->controls()) {
        if (control.widget == nullptr)
            continue;
        juce::String module;
        for (auto* card : owner.getModuleComponents())
            if (card != nullptr && card->getNodeId() == control.node)
                module = card->cardTitle();
        const auto name = control.param != nullptr ? control.param->getName(100) : control.widget->getTitle();
        if (control.widget->getTitle().isEmpty())
            control.widget->setTitle(name);
        control.widget->setDescription(name + ", " + control.kind +
                                       (module.isNotEmpty() ? ", " + module : juce::String()));
        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(control.widget);
            tip != nullptr && tip->getTooltip().isEmpty())
            tip->setTooltip(name);
    }
}

// Under the controls: the theme's card surface, so a knob reads as on any module card whatever colour the macro is.
// The header band (the name and the jacks) keeps the macro's colour.
void MacroCardComponent::paintFace(juce::Graphics& g, const synth::Macro&, juce::Colour, juce::Colour,
                                   const synth::theme::Colors&) {
    const auto& theme = synth::theme::themeOf(*this);
    const float top = (float)faceBodyTop() - 8.0f;
    const float inset = (float)macro_face::kBandInset;
    const juce::Rectangle<float> panel(inset, top, (float)getWidth() - 2.0f * inset, (float)getHeight() - top - inset);
    if (panel.isEmpty())
        return;
    g.setColour(theme.colors.surface);
    g.fillRoundedRectangle(panel, 6.0f);
}
