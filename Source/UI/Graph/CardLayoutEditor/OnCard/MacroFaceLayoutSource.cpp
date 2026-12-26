// MacroFaceLayoutSource.cpp -- reading and writing a folded macro's face for the on-card editor.
// docs/macros/custom-module-design.md.

#include "MacroFaceLayoutSource.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroFaceArrangement.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CardBody/CardItemKey.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/CardRemovalAnimation.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Macros/MacroCardComponent/MacroFaceGeometry.h"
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
        openingColour_ = m->colour;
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
    return face.has_value() ? keyedLayout(face->layout, face->widthStep) : CardLayout();
}

// The editor's form of a face: one key names the module and the parameter.
CardLayout MacroFaceLayoutSource::keyedLayout(CardLayout layout, double widthStep) {
    forEachParamItem(layout, [](CardParamItem& item) {
        item.paramId = cardItemKey(item.node.value_or(juce::String()), item.paramId);
        item.node.reset();
    });
    layout.widthStep = widthStep;
    return layout;
}

std::optional<MacroFace> MacroFaceLayoutSource::faceFrom(const CardLayout& edited) const {
    auto* editor = graphEditor();
    if (editor == nullptr)
        return std::nullopt;
    auto layout = edited;
    // A control leaves with what shares its place: the Rate takes its Sync button and its note lengths along.
    std::set<juce::String> gone;
    if (!edited.hidden.isEmpty())
        for (const auto& member : faceMembers(*editor, id_))
            for (const auto& control : member.controls)
                if (edited.hidden.contains(cardItemKey(member.uuid, control.param->paramID)))
                    for (const auto& mate : member.controls)
                        if (mate.unit == control.unit)
                            gone.insert(cardItemKey(member.uuid, mate.param->paramID));
    for (auto& section : layout.sections) {
        auto& items = section.items;
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [&edited, &gone](const CardItem& item) {
                                       const auto* param = std::get_if<CardParamItem>(&item);
                                       return param == nullptr || edited.hidden.contains(param->paramId) ||
                                              gone.count(param->paramId) != 0;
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
    face.header = header(); // the layout has no say in the title strip's look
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
    face.header = header();
    face.retainNodes(faceNodes());
    write(face);
    return currentLayout();
}

MacroFaceHeader MacroFaceLayoutSource::header() const {
    const auto* m = macro();
    return m != nullptr && m->shownFace() != nullptr ? m->shownFace()->header : MacroFaceHeader();
}

void MacroFaceLayoutSource::setHeader(const MacroFaceHeader& header) {
    if (auto face = shownFace()) {
        face->header = header;
        write(*face);
    }
}

bool MacroFaceLayoutSource::headerKnobsAvailable() const {
    const auto face = shownFace();
    if (!face.has_value())
        return false;
    for (const auto& section : face->layout.sections)
        for (const auto& item : section.items)
            if (const auto* param = std::get_if<CardParamItem>(&item);
                param != nullptr && macroIndexOf(param->paramId) >= 0)
                return true;
    return false;
}

bool MacroFaceLayoutSource::headerWaveAvailable() const {
    const auto* m = macro();
    return m != nullptr && macro_face::firstAudioOutput(*m) != nullptr;
}

// The app's own picker, with its live preview and its one undo step per pick.
void MacroFaceLayoutSource::pickColour(juce::Rectangle<int> screenArea) {
    if (auto* editor = graphEditor())
        editor->promptRecolourMacro(id_, screenArea);
}

// Cancel gives the opening colour back, on the card and on the track that mirrors it.
void MacroFaceLayoutSource::restoreColour() {
    auto* editor = graphEditor();
    auto* m = editor->getMacros().find(id_);
    if (m == nullptr || m->colour == openingColour_)
        return;
    m->colour = openingColour_;
    if (const auto& make = editor->getMacroController().makeMacroColourMirror)
        if (const auto mirror = make(id_))
            mirror(openingColour_);
    editor->syncMacroCards();
    editor->repaint();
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
        restoreColour();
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
        openingBanks_.emplace_back(member.uuid, MacroBankSnapshot::capture(*bank));
    }
}

void MacroFaceLayoutSource::restoreBanks() {
    auto* editor = graphEditor();
    for (const auto& [uuid, snapshot] : openingBanks_)
        if (auto* bank = bankOf(uuid))
            snapshot.restore(*bank);
    std::vector<juce::AudioProcessorGraph::NodeID> added;
    for (const auto& uuid : addedBanks_)
        if (bankOf(uuid) != nullptr)
            added.push_back(editor->getMacroController().resolveMemberNodeId(uuid));
    // Not GraphEditor::removeNodesNow: its port sweeps would take the macro's uncabled jacks along.
    removeWithCardExit(*editor, added, [&] {
        if (!added.empty()) {
            editor->detachModuleComponentsFor(added);
            for (const auto node : added)
                editor->getAudioEngine().getGraph().removeNode(node);
        }
        editor->updateComponents();
    });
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
        for (size_t i = 0; i < member.controls.size();) {
            const auto* named = &member.controls[i]; // the place's first control that is not its Sync button
            bool shown = false;
            for (const int unit = named->unit; i < member.controls.size() && member.controls[i].unit == unit; ++i) {
                if (named->widget == CardWidget::Sync)
                    named = &member.controls[i];
                shown = shown || placed.count(cardItemKey(member.uuid, member.controls[i].param->paramID)) > 0;
            }
            if (!shown)
                controls.push_back({cardItemKey(member.uuid, named->param->paramID), named->name, member.title, !full});
        }
    AddableControl knob;
    knob.paramId = kNewKnobKey;
    knob.name = "+ New knob of your own";
    knob.enabled = !full;
    knob.alwaysListed = true;
    controls.push_back(knob);
    return controls;
}

// A control goes on the face with whatever shares its place: Rate brings its Sync button and its note lengths.
std::optional<CardLayout> MacroFaceLayoutSource::layoutWithAdded(const juce::String& key) {
    auto* editor = graphEditor();
    const auto face = shownFace();
    if (editor == nullptr || !face.has_value())
        return std::nullopt;
    const auto members = faceMembers(*editor, id_);
    for (const auto& member : members)
        for (size_t i = 0; member.uuid == cardItemKeyNode(key) && i < member.controls.size(); ++i)
            if (member.controls[i].param->paramID == cardItemKeyParam(key))
                return keyedLayout(withAddedToFace(face->layout, members, member, faceItemsFor(member, i)),
                                   face->widthStep);
    return std::nullopt;
}

bool MacroFaceLayoutSource::offersArrangements() const {
    auto* editor = graphEditor();
    return editor != nullptr && moduleCountOf(faceMembers(*editor, id_)) > 1;
}

std::optional<FaceArrangement> MacroFaceLayoutSource::arrangement() const {
    auto* editor = graphEditor();
    const auto face = shownFace();
    return editor != nullptr && face.has_value() ? arrangementOf(face->layout, faceMembers(*editor, id_))
                                                 : std::nullopt;
}

CardLayout MacroFaceLayoutSource::arrangedAs(FaceArrangement wanted) const {
    auto* editor = graphEditor();
    const auto face = shownFace();
    if (editor == nullptr || !face.has_value())
        return currentLayout();
    return keyedLayout(arrangedFaceLayout(face->layout, faceMembers(*editor, id_), wanted), face->widthStep);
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
