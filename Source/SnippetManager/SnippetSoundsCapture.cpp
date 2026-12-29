// SnippetSoundsCapture.cpp -- saving: each module's file state becomes a "sounds" object with references in place of
// paths, and the user's recordings are copied beside the library when asked for.
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/ModuleFileStateKeys.h"
#include "Modules/Sampler/SamplerInstrumentSlot.h"
#include "Modules/Sampler/SoundPackLibrary.h"
#include "Modules/SamplerModule.h"
#include "Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include "SnippetManager/SnippetSounds.h"
#include "SnippetManager/SnippetSoundsInternal.h"
#include "SoundBrowser/SoundIndexScan.h"
#include "SoundPacks/SoundPackChecksum.h"
#include <set>

namespace synth {

namespace {

namespace fk = module_file_keys;
namespace detail = snippet_sounds_detail;

// Turns file paths into references. With no library folder it only counts the recordings.
class Referrer {
public:
    Referrer(juce::File libraryDir, bool include)
        : libraryDir_(std::move(libraryDir))
        , include_(include)
        , packs_(soundbrowser::discoverPlaces(sampler::SoundPackLibrary::roots(), {})) {}

    // A pack sound as {pack, path}, anything else as a recording; void for an empty path.
    juce::var refFor(const juce::String& path) {
        if (path.isEmpty())
            return juce::var("");
        const juce::File file(path);
        juce::DynamicObject::Ptr ref = new juce::DynamicObject();
        for (const auto& pack : packs_)
            if (file.isAChildOf(pack.root)) {
                ref->setProperty("pack", pack.id);
                ref->setProperty("path", file.getRelativePathFrom(pack.root).replaceCharacter('\\', '/'));
                return juce::var(ref.get());
            }
        const auto name = safeSoundName(file.getFileName());
        ref->setProperty("recording", name);
        if (!file.existsAsFile() || !detail::isRecordingName(name))
            return juce::var(ref.get());
        if (found_.insert(path).second)
            bytes_ += file.getSize();
        if (include_)
            if (const auto hash = store(file, name); hash.isNotEmpty())
                ref->setProperty("audio", hash);
        return juce::var(ref.get());
    }

    bool isInPack(const juce::File& file) const {
        return std::any_of(packs_.begin(), packs_.end(),
                           [&file](const auto& pack) { return file.isAChildOf(pack.root); });
    }

    SnippetRecordings recordings() const { return {(int)found_.size(), bytes_}; }
    const juce::String& error() const { return error_; }

private:
    // Copies `file` to Audio/<its hash>/<name>; a copy already there is the same bytes and is kept.
    juce::String store(const juce::File& file, const juce::String& name) {
        const std::atomic<bool> neverCancel{false};
        const auto hash = soundpacks::sha256Hex(file, neverCancel);
        const auto target = hash.isEmpty() ? juce::File() : detail::audioFile(libraryDir_, hash, name);
        if (target != juce::File() &&
            (target.existsAsFile() ||
             (target.getParentDirectory().createDirectory().wasOk() && file.copyFileTo(target))))
            return hash;
        error_ = "Could not copy " + name + " into the snippet.";
        return {};
    }

    juce::File libraryDir_;
    bool include_;
    std::vector<soundbrowser::SoundPlace> packs_;
    std::set<juce::String> found_;
    juce::int64 bytes_ = 0;
    juce::String error_;
};

// An SFZ outside the packs cannot travel as a folder: it becomes the list of recordings it plays, placement and all.
void flattenUserSfz(juce::DynamicObject& state, const sampler::InstrumentSource::Kind kind, const Referrer& refs) {
    const auto source = sampler::readInstrumentState(state);
    if (kind != sampler::InstrumentSource::Kind::Sfz || refs.isInPack(source.sfzFolder))
        return;
    const auto loaded = sampler::decodeInstrument(source);
    state.removeProperty(fk::kInstrumentFolder);
    state.removeProperty(fk::kInstrumentSfz);
    if (loaded.instrument == nullptr)
        return;
    std::vector<sampler::RegionSpec> specs(loaded.instrument->regions.begin(), loaded.instrument->regions.end());
    sampler::writeInstrumentState(sampler::sourceFromSpecs(specs, loaded.instrument->name), state);
}

void referFile(juce::DynamicObject& state, const char* key, juce::DynamicObject& sounds, Referrer& refs) {
    const auto value = state.getProperty(key).toString();
    if (value.isNotEmpty())
        sounds.setProperty(key, refs.refFor(value));
}

void referList(juce::DynamicObject& state, const char* key, juce::DynamicObject& sounds, Referrer& refs) {
    const auto* list = state.getProperty(key).getArray();
    if (list == nullptr)
        return;
    juce::Array<juce::var> out;
    bool any = false;
    for (const auto& item : *list) {
        out.add(refs.refFor(item.toString()));
        any = any || item.toString().isNotEmpty();
    }
    if (any)
        sounds.setProperty(key, out);
}

// The instrument keys a Sampler and a recorded Drum Kit share.
void referInstrument(juce::DynamicObject& state, juce::DynamicObject& sounds, Referrer& refs) {
    flattenUserSfz(state, sampler::readInstrumentState(state).kind, refs);
    if (state.hasProperty(fk::kInstrumentPack)) {
        sounds.setProperty(fk::kInstrumentPack, state.getProperty(fk::kInstrumentPack));
        if (state.hasProperty(fk::kInstrumentGainDb))
            sounds.setProperty(fk::kInstrumentGainDb, state.getProperty(fk::kInstrumentGainDb));
    }
    if (state.hasProperty(fk::kInstrumentFolder)) {
        referFile(state, fk::kInstrumentFolder, sounds, refs);
        sounds.setProperty(fk::kInstrumentSfz, state.getProperty(fk::kInstrumentSfz));
    }
    referList(state, fk::kInstrumentFiles, sounds, refs);
    if (sounds.hasProperty(fk::kInstrumentFiles)) {
        sounds.setProperty(fk::kInstrumentRegions, state.getProperty(fk::kInstrumentRegions));
        sounds.setProperty(fk::kInstrumentName, state.getProperty(fk::kInstrumentName).toString());
    }
}

// A pad that plays another module points at it by id, which a snippet cannot keep: it goes out as its built-in drum.
juce::var padsWithoutLinks(const juce::var& pads) {
    auto copy = juce::JSON::parse(juce::JSON::toString(pads));
    if (auto* list = copy.getArray())
        for (auto& pad : *list)
            if (auto* obj = pad.getDynamicObject(); obj != nullptr && obj->hasProperty("instrument")) {
                obj->removeProperty("instrument");
                obj->removeProperty("pitch");
                obj->setProperty("kind", "builtIn");
            }
    return copy;
}

// A Drum Kit's sounds need its pad table: which pad plays which file.
void referPads(juce::DynamicObject& state, juce::DynamicObject& sounds, Referrer& refs) {
    referList(state, fk::kPadFiles, sounds, refs);
    if (sounds.getProperties().isEmpty() || !state.hasProperty("pads"))
        return;
    sounds.setProperty("padCount", state.getProperty("padCount"));
    sounds.setProperty("pads", padsWithoutLinks(state.getProperty("pads")));
    for (const char* key : {"tuneScale", "modSlots"})
        if (state.hasProperty(key))
            sounds.setProperty(key, state.getProperty(key));
}

// Whether the place `saved` belonged to still has nothing in it. A file still decoding counts as there.
bool slotIsEmpty(const ModuleBase& module, const SavedSound& saved) {
    if (const auto* sampler = dynamic_cast<const SamplerModule*>(&module)) {
        const auto* mode = dynamic_cast<const juce::AudioParameterChoice*>(
            findParameterByID(const_cast<SamplerModule*>(sampler), "playMode"));
        if (mode != nullptr && mode->getIndex() == SamplerModule::kModeInstrument)
            return !sampler->isInstrumentLoadPending() &&
                   sampler->getInstrumentKind() == sampler::InstrumentSource::Kind::None;
        return !sampler->isSampleLoadPending() && sampler->getSampleName().isEmpty();
    }
    // A pad left without its file plays its built-in drum, which a Kit pad with no recording for it does too; a kit
    // recording or an instrument picked on it replaces the file.
    if (const auto* kit = dynamic_cast<const DrumKitModule*>(&module)) {
        if (saved.slot < 0)
            return !kit->hasRecordedKit() && !kit->isInstrumentLoadPending();
        const auto kind = kit->pad(saved.slot).kind;
        return kind == drums::PadKind::BuiltIn ||
               (kind == drums::PadKind::Kit && !kit->isInstrumentLoadPending() && !kit->padPlaysRecording(saved.slot));
    }
    // A table file sounds only while Table is "Loaded File": picking a built-in table replaces it.
    if (const auto* table = dynamic_cast<const WavetableOscillatorModule*>(&module)) {
        const auto* choice = dynamic_cast<const juce::AudioParameterChoice*>(
            findParameterByID(const_cast<WavetableOscillatorModule*>(table), "table"));
        return (choice == nullptr || choice->getIndex() == WavetableOscillatorModule::kLoadedTableChoice) &&
               table->getWavetableFile() == juce::File() && table->getFormulaText().isEmpty() &&
               table->getDrawnTable() == nullptr;
    }
    return false;
}

bool isSoundModule(const juce::String& type) {
    return type == fk::kSamplerType || type == fk::kDrumKitType || type == fk::kWavetableType;
}

juce::var soundsOf(const juce::String& type, const ModuleBase& module, Referrer& refs) {
    juce::DynamicObject::Ptr sounds = new juce::DynamicObject();
    auto extra = module.getExtraState();
    if (auto* state = extra.getDynamicObject()) {
        if (type == fk::kSamplerType) {
            referFile(*state, fk::kSampleFile, *sounds, refs);
            referInstrument(*state, *sounds, refs);
        } else if (type == fk::kWavetableType) {
            referFile(*state, fk::kWavetableFile, *sounds, refs);
            for (const char* key : {fk::kWavetableFormula, fk::kWavetableDrawn})
                if (state->hasProperty(key))
                    sounds->setProperty(key, state->getProperty(key));
        } else {
            referInstrument(*state, *sounds, refs);
            referPads(*state, *sounds, refs);
        }
    }
    // What this module was itself saved without stays named, so saving it again loses nothing.
    if (const auto missing = SnippetSounds::stillMissing(module); !missing.empty())
        sounds->setProperty("missing", savedSoundsToVar(missing));
    return sounds->getProperties().isEmpty() ? juce::var() : juce::var(sounds.get());
}

template <typename Visit>
void forEachSoundModule(const juce::var& snippet, juce::AudioProcessorGraph& graph, Visit&& visit) {
    const auto* nodes = snippet.getProperty("nodes", {}).getArray();
    if (nodes == nullptr)
        return;
    for (const auto& nodeVar : *nodes) {
        const auto type = nodeVar.getProperty("type", {}).toString();
        auto* node = graph.getNodeForId(SnippetSounds::NodeID((juce::uint32)(int)nodeVar.getProperty("id", 0)));
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (module != nullptr && isSoundModule(type))
            visit(*nodeVar.getDynamicObject(), type, *module);
    }
}

} // namespace

std::vector<SavedSound> SnippetSounds::stillMissing(const ModuleBase& module) {
    std::vector<SavedSound> out;
    for (const auto& saved : module.getCardViewState().savedWith)
        if (slotIsEmpty(module, saved))
            out.push_back(saved);
    return out;
}

bool SnippetRecordings::tooLarge() const noexcept {
    return bytes > SnippetSounds::kMaxRecordingBytes || count > SnippetSounds::kMaxRecordings;
}

SnippetRecordings SnippetSounds::findRecordings(const juce::var& snippet, juce::AudioProcessorGraph& graph) {
    Referrer refs({}, false);
    forEachSoundModule(snippet, graph, [&refs](juce::DynamicObject&, const juce::String& type, ModuleBase& module) {
        soundsOf(type, module, refs);
    });
    return refs.recordings();
}

bool SnippetSounds::attach(juce::var& snippet, juce::AudioProcessorGraph& graph, const juce::File& libraryDir,
                           bool includeRecordings, juce::String& error) {
    if (includeRecordings && findRecordings(snippet, graph).tooLarge()) {
        error = "The recordings are too large to include.";
        return false;
    }
    Referrer refs(libraryDir, includeRecordings);
    forEachSoundModule(snippet, graph,
                       [&refs](juce::DynamicObject& node, const juce::String& type, ModuleBase& module) {
                           if (auto sounds = soundsOf(type, module, refs); !sounds.isVoid())
                               node.setProperty(kKey, sounds);
                       });
    error = refs.error();
    return error.isEmpty();
}

} // namespace synth
