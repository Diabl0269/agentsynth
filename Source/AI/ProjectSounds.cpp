#include "AI/ProjectSounds.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "MacroFace.h"
#include "MacroSet.h"
#include "Mixer/MasterSplice.h"
#include "Modules/ModuleBase.h"
#include <algorithm>
#include <set>

namespace synth {

namespace {

using Graph = juce::AudioProcessorGraph;

bool isAmount(juce::AudioProcessor* processor) {
    const auto* module = dynamic_cast<ModuleBase*>(processor);
    return module != nullptr && module->getModuleType() == ModuleType::Attenuverter;
}

// Hands out names no earlier sound has, ignoring case: "Bass", then "Bass 2". A long name is cut so the number fits.
class NameBook {
public:
    juce::String take(const juce::String& wanted) {
        const auto base = wanted.trim().isEmpty() ? juce::String("Sound") : wanted.trim();
        for (int n = 1;; ++n) {
            const auto suffix = n == 1 ? juce::String() : " " + juce::String(n);
            const auto name = base.substring(0, ProjectSound::kMaxName - suffix.length()).trimEnd() + suffix;
            if (used_.insert(name.toLowerCase()).second)
                return name;
        }
    }

private:
    std::set<juce::String> used_;
};

NameBook bookWithMacroNames(const MacroSet& macros, std::map<juce::String, juce::String>& names) {
    NameBook book;
    for (const auto& macro : macros.getAll())
        names[macro.id] = book.take(macro.name);
    return book;
}

// The modules in no macro and the cables between them. A hidden modulation amount is walked through, never listed.
class LooseModules {
public:
    LooseModules(const Graph& graph, const MacroSet& macros) {
        std::set<juce::String> owned;
        for (const auto& macro : macros.getAll())
            owned.insert(macro.members.begin(), macro.members.end());
        std::set<juce::uint32> passable;
        for (auto* node : graph.getNodes()) {
            if (owned.count(AIStateMapper::ensureNodeUuid(node)) != 0)
                continue;
            const bool sound = isSoundModule(node->getProcessor());
            if (sound)
                modules_.push_back(node->nodeID.uid);
            if (sound || isAmount(node->getProcessor()))
                passable.insert(node->nodeID.uid);
        }
        for (const auto& c : graph.getConnections()) {
            const auto from = c.source.nodeID.uid, to = c.destination.nodeID.uid;
            wired_.insert({from, to});
            if (passable.count(from) != 0 && passable.count(to) != 0) {
                next_[from].insert(to);
                next_[to].insert(from);
            }
        }
    }

    const std::vector<juce::uint32>& modules() const { return modules_; }
    bool hasCable(juce::uint32 uid) const { return wired_.count(uid) != 0; }

    // In graph order, so one project always lists the same ids the same way.
    std::vector<juce::uint32> around(juce::uint32 from) const {
        if (std::find(modules_.begin(), modules_.end(), from) == modules_.end())
            return {};
        std::set<juce::uint32> seen{from};
        std::vector<juce::uint32> pending{from};
        while (!pending.empty()) {
            const auto found = next_.find(pending.back());
            pending.pop_back();
            if (found == next_.end())
                continue;
            for (const auto uid : found->second)
                if (seen.insert(uid).second)
                    pending.push_back(uid);
        }
        std::vector<juce::uint32> out;
        std::copy_if(modules_.begin(), modules_.end(), std::back_inserter(out),
                     [&seen](auto uid) { return seen.count(uid) != 0; });
        return out;
    }

private:
    std::vector<juce::uint32> modules_;
    std::map<juce::uint32, std::set<juce::uint32>> next_;
    std::set<juce::uint32> wired_;
};

bool makesSound(juce::AudioProcessor* processor) {
    const auto* module = dynamic_cast<ModuleBase*>(processor);
    if (module == nullptr)
        return false;
    switch (module->getModuleType()) {
    case ModuleType::Oscillator:
    case ModuleType::Wavetable:
    case ModuleType::Sampler:
    case ModuleType::DrumKit:
    case ModuleType::Pluck:
    case ModuleType::Mallet:
    case ModuleType::Noise:
    case ModuleType::HostedPlugin:
        return true;
    default:
        return false;
    }
}

// Modules in no macro have no name together: the card title the user gave the source, else "Oscillator sound" (just
// "Oscillator" when it is alone).
juce::String looseName(const Graph& graph, const std::vector<juce::uint32>& nodes) {
    const Graph::Node* lead = nullptr;
    for (const auto uid : nodes)
        if (const auto* node = graph.getNodeForId(Graph::NodeID(uid)))
            if (lead == nullptr || (makesSound(node->getProcessor()) && !makesSound(lead->getProcessor())))
                lead = node;
    if (lead == nullptr)
        return {};
    if (const auto title = lead->properties["displayName"].toString(); title.trim().isNotEmpty())
        return title;
    const auto type = AIStateMapper::getFactoryTypeName(lead->getProcessor());
    return nodes.size() == 1 ? type : type + " sound";
}

// The macro a selection stands in: the innermost one that holds all of it, so a module picked inside a nested macro
// means that macro and a whole folded card means the card's own.
juce::String macroAround(const MacroSet& macros, const std::set<juce::String>& uuids) {
    const auto* owner = uuids.empty() ? nullptr : macros.findByMember(*uuids.begin());
    if (owner == nullptr)
        return {};
    auto chain = macros.ancestorChain(owner->id);
    chain.insert(chain.begin(), owner->id);
    for (const auto& id : chain) {
        const auto inside = macros.descendantMembers(id);
        if (std::includes(inside.begin(), inside.end(), uuids.begin(), uuids.end()))
            return id;
    }
    return {};
}

struct Selection {
    std::set<juce::String> macros; // the macro each selected part of the canvas stands in
    std::set<juce::uint32> loose;
};

Selection sortSelection(const Graph& graph, const MacroSet& macros, const std::vector<Graph::NodeID>& selected) {
    Selection out;
    std::map<juce::String, std::set<juce::String>> byOutermost;
    for (const auto id : selected) {
        auto* node = graph.getNodeForId(id);
        if (node == nullptr)
            continue;
        const auto uuid = AIStateMapper::ensureNodeUuid(node);
        if (const auto top = macros.outermostOf(uuid); top.isNotEmpty())
            byOutermost[top].insert(uuid);
        else if (isSoundModule(node->getProcessor()))
            out.loose.insert(id.uid);
    }
    for (const auto& [top, uuids] : byOutermost)
        out.macros.insert(macroAround(macros, uuids));
    return out;
}

void addMacroSounds(std::vector<ProjectSound>& out, const Graph& graph, const MacroSet& macros,
                    const Selection& selection, const juce::String& request,
                    const std::map<juce::String, juce::String>& names) {
    for (const auto& macro : macros.getAll()) {
        const auto& name = names.at(macro.id);
        const bool selected = selection.macros.count(macro.id) != 0;
        // A macro inside another is part of that sound, unless the user points at it.
        if (macro.parentId.isNotEmpty() && !selected && !requestNamesSound(request, name))
            continue;
        ProjectSound sound{name, macro.id, soundNodesOfMacro(graph, macros, macro.id), selected};
        if (!sound.nodes.empty() && sound.nodes.size() <= (size_t)ProjectSound::kMaxNodes)
            out.push_back(std::move(sound));
    }
}

void addLooseSounds(std::vector<ProjectSound>& out, const Graph& graph, const MacroSet& macros,
                    const Selection& selection, NameBook& book) {
    const LooseModules loose(graph, macros);
    std::set<juce::uint32> done;
    for (const auto uid : loose.modules()) {
        if (done.count(uid) != 0)
            continue;
        auto nodes = loose.around(uid);
        done.insert(nodes.begin(), nodes.end());
        std::vector<juce::uint32> chosen;
        std::copy_if(nodes.begin(), nodes.end(), std::back_inserter(chosen),
                     [&](auto node) { return selection.loose.count(node) != 0; });
        // A module with no cable plays nothing, so it is no sound unless the user points at it.
        if (chosen.empty() && nodes.size() == 1 && !loose.hasCable(uid))
            continue;
        const bool selected = !chosen.empty();
        if (chosen.size() > 1) // several picked modules are the sound themselves; one stands for all it plays with
            nodes = std::move(chosen);
        if (nodes.size() <= (size_t)ProjectSound::kMaxNodes)
            out.push_back({book.take(looseName(graph, nodes)), {}, nodes, selected});
    }
}

// All three words, defaults too: only a custom module has a header, and the model is told what it is now.
juce::var headerOf(const Macro& macro) {
    const auto header = macro.face ? macro.face->header : MacroFaceHeader();
    auto* words = new juce::DynamicObject();
    words->setProperty("icon", MacroFaceHeader::iconWords()[(int)header.icon]);
    words->setProperty("title", MacroFaceHeader::titleWords()[(int)header.title]);
    words->setProperty("between", MacroFaceHeader::betweenWords()[(int)header.between]);
    return juce::var(words);
}

juce::Array<juce::var> frontOf(const Macro& macro, const std::vector<juce::uint32>& nodes,
                               const std::map<juce::String, juce::uint32>& idOfUuid) {
    juce::Array<juce::var> front;
    if (!macro.face)
        return front;
    const auto add = [&](const juce::String& uuid, const juce::String& param) {
        const auto found = idOfUuid.find(uuid);
        if (found == idOfUuid.end() || std::find(nodes.begin(), nodes.end(), found->second) == nodes.end() ||
            param.isEmpty() || param.length() > 128 || front.size() >= ProjectSound::kMaxFront)
            return;
        auto* item = new juce::DynamicObject();
        item->setProperty("node", (int)found->second);
        item->setProperty("param", param);
        front.add(juce::var(item));
    };
    for (const auto& section : macro.face->layout.sections)
        for (const auto& item : section.items)
            if (const auto* param = std::get_if<CardParamItem>(&item); param != nullptr && param->node) {
                add(*param->node, param->paramId);
                if (param->yParamId)
                    add(*param->node, *param->yParamId);
            }
    return front;
}

} // namespace

bool isSoundModule(juce::AudioProcessor* processor) {
    const auto* module = dynamic_cast<ModuleBase*>(processor);
    if (module == nullptr || isOutputDockProcessor(processor))
        return false;
    switch (module->getModuleType()) {
    case ModuleType::MacroInlet:
    case ModuleType::MacroOutlet:
    case ModuleType::MacroMidiInlet:
    case ModuleType::MacroMidiOutlet:
    case ModuleType::MacroSnapshots:
    case ModuleType::Attenuverter:
    case ModuleType::ChannelStrip:
    case ModuleType::TimelineMidiSource:
    case ModuleType::TimelineAudioSource:
    case ModuleType::AudioInput:
    case ModuleType::MidiKeyboard:
    case ModuleType::ExternalMidi:
        return false;
    default:
        return true;
    }
}

std::map<juce::String, juce::String> soundNamesOfMacros(const MacroSet& macros) {
    std::map<juce::String, juce::String> names;
    bookWithMacroNames(macros, names);
    return names;
}

std::vector<juce::uint32> soundNodesOfMacro(const Graph& graph, const MacroSet& macros, const juce::String& macroId) {
    const auto inside = macros.descendantMembers(macroId);
    std::vector<juce::uint32> nodes;
    for (auto* node : graph.getNodes())
        if (inside.count(AIStateMapper::ensureNodeUuid(node)) != 0 && isSoundModule(node->getProcessor()))
            nodes.push_back(node->nodeID.uid);
    return nodes;
}

std::vector<juce::uint32> looseSoundAround(const Graph& graph, const MacroSet& macros, juce::uint32 from) {
    return LooseModules(graph, macros).around(from);
}

std::vector<ProjectSound> listProjectSounds(const Graph& graph, const MacroSet& macros,
                                            const std::vector<Graph::NodeID>& selected, const juce::String& request) {
    std::map<juce::String, juce::String> names;
    auto book = bookWithMacroNames(macros, names);
    const auto selection = sortSelection(graph, macros, selected);
    std::vector<ProjectSound> sounds;
    addMacroSounds(sounds, graph, macros, selection, request, names);
    addLooseSounds(sounds, graph, macros, selection, book);
    if (sounds.size() > (size_t)ProjectSound::kMaxSounds) {
        std::stable_partition(sounds.begin(), sounds.end(), [&request](const ProjectSound& sound) {
            return sound.selected || requestNamesSound(request, sound.name);
        });
        sounds.resize((size_t)ProjectSound::kMaxSounds);
    }
    return sounds;
}

juce::var projectSoundsToVar(const std::vector<ProjectSound>& sounds, const Graph& graph, const MacroSet& macros) {
    std::map<juce::String, juce::uint32> idOfUuid;
    for (auto* node : graph.getNodes())
        idOfUuid[AIStateMapper::ensureNodeUuid(node)] = node->nodeID.uid;
    juce::Array<juce::var> list;
    for (const auto& sound : sounds) {
        auto* entry = new juce::DynamicObject();
        entry->setProperty("name", sound.name);
        juce::Array<juce::var> nodes;
        for (const auto uid : sound.nodes)
            nodes.add((int)uid);
        entry->setProperty("nodes", nodes);
        if (sound.selected)
            entry->setProperty("selected", true);
        if (const auto* macro = macros.find(sound.macroId)) {
            entry->setProperty("header", headerOf(*macro));
            if (const auto front = frontOf(*macro, sound.nodes, idOfUuid); !front.isEmpty())
                entry->setProperty("front", front);
        }
        list.add(juce::var(entry));
    }
    return list;
}

namespace {

// Where `name` stands in `request` as whole words, or -1.
int indexOfName(const juce::String& request, const juce::String& name) {
    const auto wordAt = [&request](int at) {
        return at >= 0 && at < request.length() && juce::CharacterFunctions::isLetterOrDigit(request[at]);
    };
    const auto wanted = name.trim();
    if (wanted.isEmpty())
        return -1;
    for (int at = request.indexOfIgnoreCase(0, wanted); at >= 0; at = request.indexOfIgnoreCase(at + 1, wanted))
        if (!wordAt(at - 1) && !wordAt(at + wanted.length()))
            return at;
    return -1;
}

} // namespace

bool requestNamesSound(const juce::String& request, const juce::String& name) {
    return indexOfName(request, name) >= 0;
}

juce::String withoutSoundName(const juce::String& request, const juce::String& name) {
    auto text = request;
    for (int at = indexOfName(text, name); at >= 0; at = indexOfName(text, name))
        text = text.replaceSection(at, name.trim().length(), " ");
    return text;
}

} // namespace synth
