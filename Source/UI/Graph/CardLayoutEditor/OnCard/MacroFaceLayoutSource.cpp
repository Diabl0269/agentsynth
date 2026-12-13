// MacroFaceLayoutSource.cpp -- reading and writing a folded macro's face for the on-card editor.
// docs/macros/custom-module-design.md.

#include "MacroFaceLayoutSource.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CardBody/CardBodyPlan.h"
#include "UI/Graph/CardBody/CardItemKey.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include <algorithm>

namespace synth::ui {

namespace {

template <typename Fn>
void forEachParamItem(CardLayout& layout, Fn&& fn) {
    for (auto& section : layout.sections)
        for (auto& item : section.items)
            if (auto* param = std::get_if<CardParamItem>(&item))
                fn(*param);
}

int paramItemCount(const CardLayout& layout) {
    int count = 0;
    for (const auto& section : layout.sections)
        count += (int)section.items.size();
    return count;
}

} // namespace

MacroFaceLayoutSource::MacroFaceLayoutSource(GraphEditor& editor, AppUndoManager* undo, juce::String macroId)
    : editor_(&editor)
    , undo_(undo)
    , id_(std::move(macroId)) {
    if (const auto* m = macro()) {
        openedFaceless_ = !m->face;
        opening_ = m->face;
    }
    suggestion_ = suggestedFace(faceMembers(editor, id_));
    rememberBanks();
}

MacroFaceLayoutSource::~MacroFaceLayoutSource() = default;

GraphEditor* MacroFaceLayoutSource::graphEditor() const { return dynamic_cast<GraphEditor*>(editor_.getComponent()); }

const Macro* MacroFaceLayoutSource::macro() const {
    auto* editor = graphEditor();
    return editor != nullptr ? editor->getMacros().find(id_) : nullptr;
}

void MacroFaceLayoutSource::showOpeningFace() {
    auto* editor = graphEditor();
    if (editor == nullptr || !openedFaceless_)
        return;
    CardGlideAnimator::Scope glide(editor->getCardGlide());
    editor->getMacroController().previewMacroFace(id_, suggestion_);
}

bool MacroFaceLayoutSource::isAlive() const {
    const auto* m = macro();
    return m != nullptr && m->collapsed && graphEditor()->getMacros().isVisible(id_) &&
           (openedFaceless_ || m->face.has_value());
}

juce::String MacroFaceLayoutSource::title() const {
    const auto* m = macro();
    return (m != nullptr ? m->name : juce::String("Macro")) + " face";
}

std::set<juce::String> MacroFaceLayoutSource::faceNodes() const {
    std::set<juce::String> nodes;
    if (auto* editor = graphEditor()) {
        auto& macros = editor->getMacros();
        for (const auto& uuid : macros.descendantMembers(id_))
            if (const auto* holder = macros.findByMember(uuid); holder != nullptr && !holder->memberIsPort(uuid))
                nodes.insert(uuid);
    }
    return nodes;
}

std::optional<MacroFace> MacroFaceLayoutSource::shownFace() const {
    const auto* m = macro();
    if (m == nullptr || (!m->face && !openedFaceless_))
        return std::nullopt;
    auto face = m->shownFace() != nullptr ? *m->shownFace() : suggestion_;
    face.retainNodes(faceNodes());
    return face;
}

std::vector<CardLayoutEditorParam> MacroFaceLayoutSource::parameters() const {
    std::vector<CardLayoutEditorParam> params;
    auto* editor = graphEditor();
    if (editor == nullptr)
        return params;
    for (const auto& member : faceMembers(*editor, id_))
        for (const auto& control : member.controls) {
            auto choices = cardWidgetChoicesFor(*control.param);
            // A pad pairs two knobs of one Macros card; a face does not offer it.
            choices.erase(std::remove(choices.begin(), choices.end(), CardWidget::XYPad), choices.end());
            params.push_back({cardItemKey(member.uuid, control.param->paramID), control.name, -1, choices});
        }
    return params;
}

CardLayout MacroFaceLayoutSource::currentLayout() const {
    const auto face = shownFace();
    if (!face.has_value())
        return {};
    auto layout = face->layout;
    forEachParamItem(layout, [](CardParamItem& item) {
        item.paramId = cardItemKey(item.node.value_or(juce::String()), item.paramId);
        item.node.reset();
    });
    layout.widthStep = face->widthStep;
    return layout;
}

std::optional<MacroFace> MacroFaceLayoutSource::faceFrom(const CardLayout& edited) const {
    auto* editor = graphEditor();
    if (editor == nullptr)
        return std::nullopt;
    auto layout = edited;
    for (auto& section : layout.sections) {
        auto& items = section.items;
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [&edited](const CardItem& item) {
                                       const auto* param = std::get_if<CardParamItem>(&item);
                                       return param == nullptr || edited.hidden.contains(param->paramId);
                                   }),
                    items.end());
        if (section.title.has_value())
            section.title = section.title->substring(0, MacroFace::kMaxTextLength);
    }
    forEachParamItem(layout, [](CardParamItem& item) {
        const auto key = item.paramId;
        item.node = cardItemKeyNode(key);
        item.paramId = cardItemKeyParam(key);
        if (item.label.has_value())
            item.label = item.label->substring(0, MacroFace::kMaxTextLength);
    });
    MacroFace face;
    face.widthStep = layout.widthStep.value_or(MacroFace::kWidthSteps.front());
    layout.widthStep.reset();
    layout.hidden.clear();
    layout.basedOn.reset();
    face.layout = std::move(layout);
    const auto nodes = faceNodes();
    face.retainNodes(nodes);
    if (validateMacroFace(face, nodes, macroFaceParamsInGraph(editor->getAudioEngine().getGraph())).isNotEmpty())
        return std::nullopt;
    return face;
}

bool MacroFaceLayoutSource::write(const MacroFace& face) {
    auto* editor = graphEditor();
    const auto* m = macro();
    // Nothing to write when it is what the card already draws: a preview stays a preview.
    if (editor == nullptr || m == nullptr || (m->shownFace() != nullptr && *m->shownFace() == face))
        return false;
    editor->getMacroController().setMacroFace(id_, face, groupDepth_ == 0);
    return true;
}

void MacroFaceLayoutSource::apply(const CardLayout& layout, bool) {
    if (const auto face = faceFrom(layout))
        write(*face);
}

CardLayout MacroFaceLayoutSource::reset(bool) {
    auto face = suggestion_;
    face.retainNodes(faceNodes());
    write(face);
    return currentLayout();
}

juce::Component* MacroFaceLayoutSource::findCard() const {
    auto* editor = graphEditor();
    auto* card = editor != nullptr ? editor->getMacroController().getMacroCard(id_) : nullptr;
    return card != nullptr && card->isVisible() ? card : nullptr;
}

juce::uint32 MacroFaceLayoutSource::glideKey() const { return CardGlideAnimator::macroKey(id_); }

// A face has no lanes: a standard card holds any of its controls, so every width step is open.
int MacroFaceLayoutSource::contentWidthFor(const CardLayout&) const { return LayoutUtil::kSingleWidth; }

void MacroFaceLayoutSource::beginGroupedWrite() {
    auto* editor = graphEditor();
    if (groupDepth_++ > 0 || editor == nullptr || undo_ == nullptr)
        return;
    graphBefore_ = AIStateMapper::graphToJSON(editor->getAudioEngine().getGraph());
    macrosBefore_ = editor->getMacros().toVar();
}

void MacroFaceLayoutSource::endGroupedWrite() {
    auto* editor = graphEditor();
    if (groupDepth_ == 0 || --groupDepth_ > 0 || editor == nullptr || undo_ == nullptr)
        return;
    undo_->recordGraphAndMacroChange(
        editor->getAudioEngine().getGraph(), editor->getMacros(), [] {}, std::exchange(graphBefore_, juce::var()),
        std::exchange(macrosBefore_, juce::var()));
}

void MacroFaceLayoutSource::recorded(const std::function<void()>& mutation) {
    beginGroupedWrite();
    mutation();
    endGroupedWrite();
}

// The face, and what the session changed on the Macros modules (knob names, polarity, curves, count, a module "New
// knob" added), go back as one step. The face goes first: a face may not stay bound to a module about to be removed.
void MacroFaceLayoutSource::restoreOpeningLayout() {
    auto* editor = graphEditor();
    if (editor == nullptr || macro() == nullptr)
        return;
    editor->getCardGlide().setCardExempt(glideKey(), false); // the card shrinks or grows back where it stands
    recorded([&] {
        // A faceless macro never written has only its preview, which sessionEnded takes down.
        if (macro()->face) {
            auto opening = opening_;
            if (opening)
                opening->retainNodes(faceNodes());
            editor->getMacroController().setMacroFace(id_, std::move(opening), false);
        }
        restoreBanks();
    });
}

MacroControlModule* MacroFaceLayoutSource::bankOf(const juce::String& uuid) const {
    auto* editor = graphEditor();
    if (editor == nullptr)
        return nullptr;
    auto* node =
        editor->getAudioEngine().getGraph().getNodeForId(editor->getMacroController().resolveMemberNodeId(uuid));
    return node != nullptr ? dynamic_cast<MacroControlModule*>(node->getProcessor()) : nullptr;
}

void MacroFaceLayoutSource::rememberBanks() {
    auto* editor = graphEditor();
    if (editor == nullptr)
        return;
    for (const auto& member : faceMembers(*editor, id_)) {
        const auto* bank = bankOf(member.uuid);
        if (bank == nullptr)
            continue;
        OpeningBank opening{member.uuid, bank->getMacroCount(), {}};
        for (int i = 0; i < MacroControlModule::kMaxMacros; ++i)
            opening.knobs.emplace_back(bank->getMacroName(i), bank->isBipolar(i), bank->getMacroCurve(i));
        openingBanks_.push_back(std::move(opening));
    }
}

void MacroFaceLayoutSource::restoreBanks() {
    auto* editor = graphEditor();
    for (const auto& opening : openingBanks_) {
        auto* bank = bankOf(opening.uuid);
        if (bank == nullptr)
            continue;
        for (int i = 0; i < (int)opening.knobs.size(); ++i) {
            const auto& [name, bipolar, curve] = opening.knobs[(size_t)i];
            bank->setMacroName(i, name);
            if (bank->isBipolar(i) != bipolar)
                if (auto* param = bank->getBipolarParameter(i))
                    param->setValueNotifyingHost(bipolar ? 1.0f : 0.0f);
            if (!(bank->getMacroCurve(i) == curve))
                bank->setMacroCurve(i, curve);
        }
        if (bank->getMacroCount() != opening.count)
            if (auto* count = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(bank, "macroCount")))
                count->setValueNotifyingHost(count->convertTo0to1((float)opening.count));
    }
    std::vector<juce::AudioProcessorGraph::NodeID> added;
    for (const auto& uuid : addedBanks_)
        if (bankOf(uuid) != nullptr)
            added.push_back(editor->getMacroController().resolveMemberNodeId(uuid));
    // Not GraphEditor::removeNodesNow: its port sweeps would take the macro's uncabled jacks along.
    if (!added.empty()) {
        editor->detachModuleComponentsFor(added);
        for (const auto node : added)
            editor->getAudioEngine().getGraph().removeNode(node);
    }
    editor->updateComponents();
}

void MacroFaceLayoutSource::sessionDone() {
    const auto* m = macro();
    if (m != nullptr && !m->face && m->previewFace)
        graphEditor()->getMacroController().setMacroFace(id_, *m->previewFace);
}

void MacroFaceLayoutSource::sessionEnded() {
    auto* editor = graphEditor();
    const auto* m = macro();
    if (editor == nullptr || m == nullptr || !m->previewFace)
        return;
    editor->getCardGlide().setCardExempt(glideKey(), false);
    CardGlideAnimator::Scope glide(editor->getCardGlide());
    editor->getMacroController().previewMacroFace(id_, std::nullopt);
}

// An undo back to faceless keeps the editor open over the suggestion again.
void MacroFaceLayoutSource::beforeResync() {
    const auto* m = macro();
    if (!openedFaceless_ || m == nullptr || !m->collapsed || m->face || m->previewFace)
        return;
    auto face = suggestion_;
    face.retainNodes(faceNodes());
    graphEditor()->getMacroController().previewMacroFace(id_, face);
}

std::optional<OnCardMacroKnob> MacroFaceLayoutSource::macroKnob(const juce::String& key) const {
    auto* editor = graphEditor();
    if (editor == nullptr)
        return std::nullopt;
    const auto nodeId = editor->getMacroController().resolveMemberNodeId(cardItemKeyNode(key));
    auto* node = editor->getAudioEngine().getGraph().getNodeForId(nodeId);
    const auto* macros = node != nullptr ? dynamic_cast<const MacroControlModule*>(node->getProcessor()) : nullptr;
    const int index = macros != nullptr ? macroIndexOf(cardItemKeyParam(key)) : -1;
    if (index < 0)
        return std::nullopt;
    return OnCardMacroKnob{macros, index, nodeId};
}

// The name and polarity are the Macros module's own, not the face's; on a macro not yet given its face the same step
// writes the face.
bool MacroFaceLayoutSource::setMacroKnob(const juce::String& key, const std::optional<juce::String>& name,
                                         std::optional<bool> bipolar) {
    auto* editor = graphEditor();
    const auto knob = macroKnob(key);
    if (editor == nullptr || !knob.has_value())
        return false;
    auto* macros = const_cast<MacroControlModule*>(knob->module);
    const bool renames = name.has_value() && name->trim() != macros->getMacroName(knob->index);
    if (!renames && (!bipolar.has_value() || *bipolar == macros->isBipolar(knob->index)))
        return false;
    recorded([&] {
        if (name.has_value())
            macros->setMacroName(knob->index, *name);
        if (bipolar.has_value())
            if (auto* param = macros->getBipolarParameter(knob->index))
                param->setValueNotifyingHost(*bipolar ? 1.0f : 0.0f);
        if (const auto* m = macro(); m != nullptr && !m->face && m->previewFace)
            editor->getMacroController().setMacroFace(id_, *m->previewFace, false);
        editor->updateComponents();
    });
    return true;
}

std::optional<std::vector<AddableControl>> MacroFaceLayoutSource::ownAddableControls() const {
    std::vector<AddableControl> controls;
    auto* editor = graphEditor();
    const auto face = shownFace();
    if (editor == nullptr || !face.has_value())
        return controls;
    std::set<juce::String> placed;
    auto layout = face->layout;
    forEachParamItem(layout, [&placed](CardParamItem& item) {
        placed.insert(cardItemKey(item.node.value_or(juce::String()), item.paramId));
    });
    const bool full = paramItemCount(face->layout) >= MacroFace::kMaxItems;
    for (const auto& member : faceMembers(*editor, id_))
        for (const auto& control : member.controls) {
            const auto key = cardItemKey(member.uuid, control.param->paramID);
            if (placed.count(key) == 0)
                controls.push_back({key, control.name, member.title, !full});
        }
    AddableControl knob;
    knob.paramId = kNewKnobKey;
    knob.name = "+ New knob of your own";
    knob.enabled = !full;
    knob.alwaysListed = true;
    controls.push_back(knob);
    return controls;
}

// A control joins the end of the face's last grid section; an emptied face gets its section back.
std::optional<CardLayout> MacroFaceLayoutSource::layoutWithAdded(const juce::String& key) {
    auto layout = currentLayout();
    auto target = std::find_if(layout.sections.rbegin(), layout.sections.rend(), [](const CardSection& s) {
        return s.presentation == CardPresentation::Grid && s.id != CardSection::kFooterId;
    });
    if (target == layout.sections.rend()) {
        CardSection section;
        section.id = kFaceSectionId;
        layout.sections.push_back(std::move(section));
        target = layout.sections.rbegin();
    }
    CardParamItem item;
    item.paramId = key;
    target->items.emplace_back(std::move(item));
    return layout;
}

std::optional<juce::String> MacroFaceLayoutSource::addOwnControl(const juce::String& key) {
    if (key != kNewKnobKey)
        return std::nullopt;
    return addNewKnob();
}

// The next Macros knob nothing uses yet, on the face; a macro with no Macros module gets one first. One undo step
// holds the module, its membership and the face.
juce::String MacroFaceLayoutSource::addNewKnob() {
    auto* editor = graphEditor();
    if (editor == nullptr || macro() == nullptr)
        return {};
    auto& graph = editor->getAudioEngine().getGraph();
    const auto layout = currentLayout();
    std::set<juce::String> placed;
    for (const auto& section : layout.sections)
        for (const auto& item : section.items)
            if (const auto* param = std::get_if<CardParamItem>(&item))
                placed.insert(param->paramId);

    juce::String key;
    recorded([&] {
        juce::String uuid;
        juce::AudioProcessorGraph::Node* bank = nullptr;
        juce::Point<int> below;
        for (const auto& member : faceMembers(*editor, id_)) {
            auto* node = graph.getNodeForId(member.node);
            below = {(int)node->properties["x"], std::max(below.y, (int)node->properties["y"] + 320)};
            if (bank == nullptr && member.module->getModuleType() == ModuleType::MacroControl) {
                bank = node;
                uuid = member.uuid;
            }
        }
        if (bank == nullptr) {
            auto processor = AIStateMapper::createModule("Macros");
            auto node = processor != nullptr ? graph.addNode(std::move(processor)) : nullptr;
            if (node == nullptr)
                return;
            node->properties.set("x", below.x);
            node->properties.set("y", below.y);
            uuid = AIStateMapper::ensureNodeUuid(node.get());
            // A new module has no cable, so it joins the macro directly: "Add to macro" would also take off the
            // jacks that nothing outside is cabled to.
            editor->getMacros().addMember(id_, uuid);
            editor->updateComponents();
            addedBanks_.push_back(uuid);
            bank = node.get();
        }
        auto* macros = dynamic_cast<MacroControlModule*>(bank->getProcessor());
        const auto free = [&](int index) {
            if (placed.count(cardItemKey(uuid, "macro" + juce::String(index + 1))) > 0)
                return false;
            for (const auto& connection : graph.getConnections())
                if (connection.source.nodeID == bank->nodeID && connection.source.channelIndex == index)
                    return false;
            return true;
        };
        int index = 0;
        while (index < MacroControlModule::kMaxMacros && !free(index))
            ++index;
        if (macros == nullptr || index == MacroControlModule::kMaxMacros)
            return;
        if (index >= macros->getMacroCount())
            if (auto* count = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(macros, "macroCount")))
                count->setValueNotifyingHost(count->convertTo0to1((float)(index + 1)));
        editor->updateComponents();
        key = cardItemKey(uuid, "macro" + juce::String(index + 1));
        if (auto added = layoutWithAdded(key))
            if (const auto face = faceFrom(*added))
                editor->getMacroController().setMacroFace(id_, *face, false);
    });
    return key;
}

juce::String MacroFaceLayoutSource::moduleOf(const juce::String& key) const {
    if (auto* editor = graphEditor())
        for (const auto& member : faceMembers(*editor, id_))
            if (member.uuid == cardItemKeyNode(key))
                return member.title;
    return {};
}

} // namespace synth::ui
