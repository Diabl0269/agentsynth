// MacroFaceSuggestion.cpp -- reading a macro's members for its face: what each card offers and which come first.

#include "MacroFaceSuggestion.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroPortRepair.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include <algorithm>
#include <map>
#include <set>

namespace synth::ui {

namespace {

bool drawable(const juce::RangedAudioParameter& param, const ModuleBase& module) {
    if (param.paramID == "poly" || !cardBodyKindFor(param, CardWidget::Auto).has_value())
        return false;
    // A Macros module has 16 knobs' worth of parameters; only the ones it shows are controls.
    if (const auto* macros = dynamic_cast<const MacroControlModule*>(&module)) {
        const int index = macroIndexOf(param.paramID);
        return index >= 0 && index < macros->getMacroCount();
    }
    return true;
}

std::vector<FaceControl> controlsOf(const ModuleComponent* card, ModuleBase& module) {
    std::vector<FaceControl> controls;
    const auto* body = card != nullptr ? card->getCardBody() : nullptr;
    if (body != nullptr && !body->getPlan().items.empty()) {
        std::vector<std::pair<int, FaceControl>> bySection;
        for (const auto& item : body->getPlan().items) {
            if (item.param == nullptr || item.consumed || item.widgetAsked == CardWidget::Sync ||
                !drawable(*item.param, module))
                continue;
            FaceControl control;
            control.param = item.param;
            control.name = item.captionText();
            if (item.widgetAsked != CardWidget::XYPad)
                control.widget = item.widgetAsked;
            if (!dynamic_cast<const MacroControlModule*>(&module))
                control.label = item.caption;
            // A control the card hides right now (an inactive mode's) is not one of its main ones.
            control.main = item.section >= 0 && (item.widget == nullptr || item.widget->isVisible());
            bySection.emplace_back(item.section < 0 ? 1000 : item.section, std::move(control));
        }
        std::stable_sort(bySection.begin(), bySection.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        for (auto& entry : bySection)
            controls.push_back(std::move(entry.second));
    } else {
        for (auto* parameter : module.getParameters())
            if (auto* param = dynamic_cast<juce::RangedAudioParameter*>(parameter);
                param != nullptr && drawable(*param, module))
                controls.push_back({param, param->getName(100), CardWidget::Auto, std::nullopt, true});
    }
    return controls;
}

// How far down the signal each member sits: one more than the furthest member feeding it, wires through ports and
// other nodes counted as one hop.
std::map<juce::uint32, int> signalDepths(juce::AudioProcessorGraph& graph, const std::vector<FaceMember>& members) {
    std::set<juce::uint32> wanted;
    for (const auto& member : members)
        wanted.insert(member.node.uid);
    std::multimap<juce::uint32, juce::uint32> out;
    for (const auto& connection : graph.getConnections())
        out.emplace(connection.source.nodeID.uid, connection.destination.nodeID.uid);

    std::map<juce::uint32, std::set<juce::uint32>> feeds; // member -> members it reaches without passing another
    for (const auto from : wanted) {
        std::vector<juce::uint32> stack{from};
        std::set<juce::uint32> seen{from};
        while (!stack.empty()) {
            const auto at = stack.back();
            stack.pop_back();
            for (auto [it, end] = out.equal_range(at); it != end; ++it) {
                if (!seen.insert(it->second).second)
                    continue;
                if (wanted.count(it->second) > 0)
                    feeds[from].insert(it->second);
                else
                    stack.push_back(it->second);
            }
        }
    }
    std::map<juce::uint32, int> depth;
    // Bounded passes, so a feedback loop cannot run forever.
    for (size_t pass = 0; pass < members.size(); ++pass)
        for (const auto& [from, targets] : feeds)
            for (const auto to : targets)
                depth[to] = std::min((int)members.size(), std::max(depth[to], depth[from] + 1));
    return depth;
}

} // namespace

std::vector<FaceMember> faceMembers(GraphEditor& editor, const juce::String& macroId) {
    std::vector<FaceMember> members;
    auto& macros = editor.getMacros();
    auto& graph = editor.getAudioEngine().getGraph();
    std::map<juce::uint32, juce::Point<int>> places;
    for (const auto& uuid : macros.descendantMembers(macroId)) {
        const auto* holder = macros.findByMember(uuid);
        if (holder == nullptr || holder->memberIsPort(uuid))
            continue;
        const auto nodeId = editor.getMacroController().resolveMemberNodeId(uuid);
        auto* node = graph.getNodeForId(nodeId);
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (module == nullptr || module->getModuleType() == ModuleType::HostedPlugin || isMacroPortModule(module))
            continue;
        const ModuleComponent* card = nullptr;
        for (auto* comp : editor.getModuleComponents())
            if (comp != nullptr && comp->getNodeId() == nodeId)
                card = comp;
        FaceMember member{uuid, nodeId, module, card != nullptr ? card->cardTitle() : module->getName(),
                          controlsOf(card, *module)};
        places[nodeId.uid] = {(int)node->properties["x"], (int)node->properties["y"]};
        if (!member.controls.empty())
            members.push_back(std::move(member));
    }
    const auto depth = signalDepths(graph, members);
    const auto order = [&](const FaceMember& m) {
        const auto found = depth.find(m.node.uid);
        const bool bank = m.module->getModuleType() == ModuleType::MacroControl;
        return std::make_tuple(bank ? 0 : 1, found != depth.end() ? found->second : 0, places[m.node.uid].x,
                               places[m.node.uid].y, (int)m.node.uid);
    };
    std::sort(members.begin(), members.end(),
              [&order](const FaceMember& a, const FaceMember& b) { return order(a) < order(b); });
    return members;
}

MacroFace suggestedFace(const std::vector<FaceMember>& members) {
    // The user's own knobs take their places first; the rest is shared one control a member at a time, so a long first
    // module does not fill the face.
    std::vector<size_t> take(members.size(), 0);
    int left = kSuggestedControls;
    const auto isBank = [](const FaceMember& m) { return m.module->getModuleType() == ModuleType::MacroControl; };
    const auto mainCount = [](const FaceMember& m) {
        return (size_t)std::count_if(m.controls.begin(), m.controls.end(), [](const auto& c) { return c.main; });
    };
    for (size_t i = 0; i < members.size(); ++i)
        if (isBank(members[i])) {
            take[i] = std::min(mainCount(members[i]), (size_t)left);
            left -= (int)take[i];
        }
    for (bool took = true; took && left > 0;) {
        took = false;
        for (size_t i = 0; i < members.size() && left > 0; ++i)
            if (!isBank(members[i]) && take[i] < mainCount(members[i])) {
                ++take[i];
                --left;
                took = true;
            }
    }

    CardSection section;
    section.id = kFaceSectionId;
    for (size_t i = 0; i < members.size(); ++i) {
        size_t used = 0;
        for (const auto& control : members[i].controls) {
            if (!control.main || used == take[i])
                continue;
            ++used;
            CardParamItem item;
            item.paramId = control.param->paramID;
            item.node = members[i].uuid;
            item.widget = control.widget;
            if (control.label.has_value())
                item.label = control.label->substring(0, MacroFace::kMaxTextLength);
            section.items.emplace_back(std::move(item));
        }
    }
    MacroFace face;
    face.layout.sections.push_back(std::move(section));
    return face;
}

} // namespace synth::ui
