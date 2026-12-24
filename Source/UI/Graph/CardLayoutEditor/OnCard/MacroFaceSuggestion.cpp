// MacroFaceSuggestion.cpp -- reading a macro's members for its face: what each card offers and which come first.

#include "MacroFaceSuggestion.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroFaceArrangement.h"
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

// Whether the member's card shows this control now, or would in its place show the one it trades with. Read from the
// parameters: a folded macro's cards are hidden and their widgets keep whatever visibility they last had.
bool holdsNow(const CardBodyPlan& plan, const CardBodyItem& item, ModuleBase& module) {
    if (item.section < 0)
        return false;
    const auto& section = plan.sections[(size_t)item.section];
    if (section.visibleWhen.has_value() && !cardConditionHolds(*section.visibleWhen, module))
        return false;
    if (item.when.has_value() && item.when->effect == CardConditionEffect::Show)
        return cardConditionHolds(*item.when, module);
    return item.shown;
}

struct Listed {
    int section = 0;
    bool toggle = false;
    std::vector<FaceControl> unit;
};

// A module's main control comes before its switches, though its card draws the switches in a row above it: the first
// switches wait until a section has given a control of another kind.
std::vector<Listed> switchesAfterMain(std::vector<Listed> units) {
    std::vector<Listed> out, waiting;
    for (size_t i = 0; i < units.size();) {
        const int section = units[i].section;
        bool gave = false;
        std::vector<Listed> switches;
        for (; i < units.size() && units[i].section == section; ++i) {
            auto& target = units[i].toggle ? switches : out;
            gave = gave || (!units[i].toggle && !waiting.empty());
            target.push_back(std::move(units[i]));
        }
        if (gave)
            out.insert(out.end(), std::make_move_iterator(waiting.begin()), std::make_move_iterator(waiting.end()));
        if (gave)
            waiting.clear();
        waiting.insert(waiting.end(), std::make_move_iterator(switches.begin()),
                       std::make_move_iterator(switches.end()));
    }
    out.insert(out.end(), std::make_move_iterator(waiting.begin()), std::make_move_iterator(waiting.end()));
    return out;
}

FaceControl faceControlOf(const CardBodyPlan& plan, const CardBodyItem& item, ModuleBase& module) {
    FaceControl control;
    control.param = item.param;
    control.name = item.captionText();
    if (item.widgetAsked != CardWidget::XYPad)
        control.widget = item.widgetAsked;
    // Side by side with other modules' controls a choice is a dropdown: a row of its values fills a whole column.
    if (control.widget == CardWidget::Segmented)
        control.widget = CardWidget::Choice;
    if (!dynamic_cast<const MacroControlModule*>(&module))
        control.label = item.caption;
    control.when = item.when;
    control.main = holdsNow(plan, item, module);
    return control;
}

std::vector<FaceControl> controlsOf(const ModuleComponent* card, ModuleBase& module) {
    std::vector<FaceControl> controls;
    const auto* body = card != nullptr ? card->getCardBody() : nullptr;
    if (body == nullptr || body->getPlan().items.empty()) {
        for (auto* parameter : module.getParameters())
            if (auto* param = dynamic_cast<juce::RangedAudioParameter*>(parameter);
                param != nullptr && drawable(*param, module))
                controls.push_back({param, param->getName(100), CardWidget::Auto, std::nullopt, true, std::nullopt,
                                    (int)controls.size()});
        return controls;
    }
    const auto& plan = body->getPlan();
    std::vector<Listed> units;
    std::map<int, size_t> unitOfSwap;
    for (const auto& item : plan.items) {
        if (item.param == nullptr || item.consumed || item.isLaneSync(plan) || !drawable(*item.param, module))
            continue;
        const auto swap = item.swapGroup >= 0 ? unitOfSwap.find(item.swapGroup) : unitOfSwap.end();
        if (swap != unitOfSwap.end()) {
            units[swap->second].unit.push_back(faceControlOf(plan, item, module));
            continue;
        }
        if (item.swapGroup >= 0)
            unitOfSwap[item.swapGroup] = units.size();
        Listed listed{item.section < 0 ? 1000 : item.section, item.kind == CardBodyItem::Kind::Toggle, {}};
        listed.unit.push_back(faceControlOf(plan, item, module));
        units.push_back(std::move(listed));
    }
    // The Sync button at the end of a caption goes where its control goes, ahead of it as in the card's layout.
    for (const auto& item : plan.items) {
        if (item.param == nullptr || item.consumed || !item.isLaneSync(plan))
            continue;
        const auto* host = plan.items[(size_t)item.syncHosts.front()].param;
        for (auto& listed : units)
            if (std::any_of(listed.unit.begin(), listed.unit.end(), [host](const auto& c) { return c.param == host; }))
                listed.unit.insert(listed.unit.begin(), faceControlOf(plan, item, module));
    }
    std::stable_sort(units.begin(), units.end(),
                     [](const Listed& a, const Listed& b) { return a.section < b.section; });
    int unit = 0;
    for (auto& listed : switchesAfterMain(std::move(units))) {
        for (auto& control : listed.unit) {
            control.unit = unit;
            controls.push_back(std::move(control));
        }
        ++unit;
    }
    return controls;
}

// Two modules of one kind: the second is "Oscillator 2".
void numberTwins(std::vector<FaceMember>& members) {
    std::map<juce::String, int> seen;
    for (auto& member : members)
        if (const int count = ++seen[member.title]; count > 1)
            member.title << " " << count;
}

// The places a member's main controls take, as the index of each one's first control.
std::vector<size_t> mainUnits(const FaceMember& member) {
    std::vector<size_t> units;
    for (size_t i = 0; i < member.controls.size();) {
        const int unit = member.controls[i].unit;
        const size_t first = i;
        bool main = false;
        for (; i < member.controls.size() && member.controls[i].unit == unit; ++i)
            main = main || (member.controls[i].main && member.controls[i].widget != CardWidget::Sync);
        if (main)
            units.push_back(first);
    }
    return units;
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

// A module that shapes the others rather than carrying the sound: it comes after them, however early its cable enters.
bool isModulator(const ModuleBase& module) {
    const auto type = module.getModuleType();
    return type == ModuleType::LFO || type == ModuleType::ADSR || type == ModuleType::EnvelopeFollower;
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
        return std::make_tuple(bank                     ? 0
                               : isModulator(*m.module) ? 2
                                                        : 1,
                               found != depth.end() ? found->second : 0, places[m.node.uid].x, places[m.node.uid].y,
                               (int)m.node.uid);
    };
    std::sort(members.begin(), members.end(),
              [&order](const FaceMember& a, const FaceMember& b) { return order(a) < order(b); });
    numberTwins(members);
    return members;
}

MacroFace suggestedFace(const std::vector<FaceMember>& members) {
    // The user's own knobs take their places first; the rest is shared one control a member at a time, so a long first
    // module does not fill the face.
    std::vector<size_t> take(members.size(), 0);
    int left = kSuggestedControls;
    const auto isBank = [](const FaceMember& m) { return m.module->getModuleType() == ModuleType::MacroControl; };
    std::vector<std::vector<size_t>> mains;
    for (const auto& member : members)
        mains.push_back(mainUnits(member));
    for (size_t i = 0; i < members.size(); ++i)
        if (isBank(members[i])) {
            take[i] = std::min(mains[i].size(), (size_t)left);
            left -= (int)take[i];
        }
    for (bool took = true; took && left > 0;) {
        took = false;
        for (size_t i = 0; i < members.size() && left > 0; ++i)
            if (!isBank(members[i]) && take[i] < mains[i].size()) {
                ++take[i];
                --left;
                took = true;
            }
    }

    CardSection taken;
    for (size_t i = 0; i < members.size(); ++i)
        for (size_t t = 0; t < take[i]; ++t)
            for (auto& item : faceItemsFor(members[i], mains[i][t]))
                taken.items.push_back(std::move(item));
    CardLayout layout;
    layout.sections.push_back(std::move(taken));
    MacroFace face;
    face.layout = arrangedFaceLayout(layout, members, FaceArrangement::Columns);
    for (auto& section : face.layout.sections)
        dropTitleFromCaptions(section, members);
    face.widthStep = openingWidthStep(face.layout);
    return face;
}

} // namespace synth::ui
