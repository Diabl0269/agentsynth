// SnippetSoundsRestore.cpp -- loading and checking: a "sounds" object is untrusted input. Only known keys of the right
// shape are read, every path is built here from a pack's own folder or the library's audio folder, and the module's
// own state reader then clamps the rest.
#include "Modules/ModuleBase.h"
#include "Modules/ModuleFileStateKeys.h"
#include "Modules/Sampler/SoundPackLibrary.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "Modules/WavetableOscillatorModule/DrawnTable.h"
#include "SnippetManager/SnippetSounds.h"
#include "SnippetManager/SnippetSoundsInternal.h"
#include "SoundBrowser/SoundIndexScan.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace synth {

namespace {

namespace fk = module_file_keys;
namespace detail = snippet_sounds_detail;

constexpr int kMaxRegions = 4096;
constexpr int kMaxPadEntries = 32;
constexpr int kMaxNameChars = 128;
constexpr int kMaxPackIdChars = 64;
constexpr int kMaxInnerPathChars = 512;

bool isSimpleId(const juce::String& text) {
    return text.isNotEmpty() && text.length() <= kMaxPackIdChars && !text.startsWithChar('.') &&
           text.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-");
}

bool hasOnly(const juce::DynamicObject& obj, const juce::StringArray& keys) {
    for (const auto& property : obj.getProperties())
        if (!keys.contains(property.name.toString()))
            return false;
    return true;
}

bool isRef(const juce::var& ref) {
    if (ref.isString())
        return ref.toString().isEmpty(); // an empty slot in a list
    const auto* obj = ref.getDynamicObject();
    if (obj == nullptr)
        return false;
    if (obj->hasProperty("pack"))
        return hasOnly(*obj, {"pack", "path"}) && isSimpleId(obj->getProperty("pack").toString()) &&
               detail::isInnerPath(obj->getProperty("path").toString());
    return hasOnly(*obj, {"recording", "audio"}) && detail::isRecordingName(obj->getProperty("recording").toString()) &&
           (!obj->hasProperty("audio") || detail::isHash(obj->getProperty("audio").toString()));
}

bool isRefList(const juce::var& list, int most) {
    const auto* array = list.getArray();
    return array != nullptr && array->size() <= most &&
           std::all_of(array->begin(), array->end(), [](const juce::var& v) { return isRef(v); });
}

bool isObjectList(const juce::var& list, int most) {
    const auto* array = list.getArray();
    return array != nullptr && array->size() <= most &&
           std::all_of(array->begin(), array->end(),
                       [](const juce::var& v) { return v.getDynamicObject() != nullptr; });
}

bool isPackInstrument(const juce::String& value) {
    return value.containsChar('/') && isSimpleId(value.upToFirstOccurrenceOf("/", false, false)) &&
           isSimpleId(value.fromFirstOccurrenceOf("/", false, false));
}

bool isValidValue(const juce::String& key, const juce::var& value) {
    if (key == fk::kSampleFile || key == fk::kWavetableFile || key == fk::kInstrumentFolder)
        return isRef(value);
    if (key == fk::kWavetableFormula)
        return value.isString() && value.toString().length() <= shapes::ShapeFormula::kMaxLength;
    if (key == fk::kWavetableDrawn)
        return wavetable::DrawnTable::fromVar(value).has_value();
    if (key == fk::kInstrumentFiles)
        return isRefList(value, SnippetSounds::kMaxRecordings);
    if (key == fk::kPadFiles)
        return isRefList(value, kMaxPadEntries);
    if (key == fk::kInstrumentRegions)
        return isObjectList(value, kMaxRegions);
    if (key == "pads" || key == "modSlots")
        return isObjectList(value, kMaxPadEntries);
    if (key == "missing")
        return isObjectList(value, kMaxSavedSounds);
    if (key == fk::kInstrumentPack)
        return isPackInstrument(value.toString());
    if (key == fk::kInstrumentSfz)
        return detail::isInnerPath(value.toString()) && value.toString().endsWithIgnoreCase(".sfz");
    if (key == fk::kInstrumentName)
        return value.isString() && value.toString().length() <= kMaxNameChars;
    if (key == fk::kInstrumentGainDb || key == "padCount")
        return value.isInt() || value.isInt64() || value.isDouble();
    return key == "tuneScale" && value.getDynamicObject() != nullptr;
}

bool isValidSounds(const juce::String& type, const juce::var& sounds) {
    const auto* obj = sounds.getDynamicObject();
    if (obj == nullptr)
        return false;
    juce::StringArray allowed{"missing"};
    const juce::StringArray instrument{fk::kInstrumentPack, fk::kInstrumentGainDb, fk::kInstrumentFolder,
                                       fk::kInstrumentSfz,  fk::kInstrumentFiles,  fk::kInstrumentRegions,
                                       fk::kInstrumentName};
    if (type == fk::kSamplerType) {
        allowed.addArray(instrument);
        allowed.add(fk::kSampleFile);
    } else if (type == fk::kDrumKitType) {
        allowed.addArray(instrument);
        allowed.addArray({fk::kPadFiles, "padCount", "pads", "tuneScale", "modSlots"});
    } else if (type == fk::kWavetableType) {
        allowed.addArray({fk::kWavetableFile, fk::kWavetableFormula, fk::kWavetableDrawn});
    } else {
        return false;
    }
    for (const auto& property : obj->getProperties())
        if (!allowed.contains(property.name.toString()) || !isValidValue(property.name.toString(), property.value))
            return false;
    return true;
}

// Builds one module's state from a checked "sounds" object; what cannot be found is noted in `missing`.
class Resolver {
public:
    explicit Resolver(const juce::File& libraryDir)
        : libraryDir_(libraryDir)
        , packs_(soundbrowser::discoverPlaces(sampler::SoundPackLibrary::roots(), {})) {}

    std::vector<SavedSound> missing;

    // The absolute path a reference stands for, or empty (and a note of its name) when it is not here.
    juce::String path(const juce::var& ref, int slot, bool isFolder = false) {
        const auto* obj = ref.getDynamicObject();
        if (obj == nullptr)
            return {};
        if (obj->hasProperty("pack")) {
            const auto inner = obj->getProperty("path").toString();
            for (const auto& pack : packs_)
                if (pack.id == obj->getProperty("pack").toString()) {
                    const auto file = pack.root.getChildFile(inner);
                    if (file.isAChildOf(pack.root) && (isFolder ? file.isDirectory() : file.existsAsFile()))
                        return file.getFullPathName();
                }
            note(inner.fromLastOccurrenceOf("/", false, false), slot);
            return {};
        }
        const auto name = obj->getProperty("recording").toString();
        if (obj->hasProperty("audio")) {
            const auto file = detail::audioFile(libraryDir_, obj->getProperty("audio").toString(), name);
            if (file.existsAsFile())
                return file.getFullPathName();
        }
        note(name, slot);
        return {};
    }

    void note(const juce::String& name, int slot) {
        const auto safe = safeSoundName(name);
        const bool known = std::any_of(missing.begin(), missing.end(),
                                       [&](const SavedSound& s) { return s.name == safe && s.slot == slot; });
        if (safe.isNotEmpty() && !known && (int)missing.size() < kMaxSavedSounds)
            missing.push_back({safe, slot});
    }

private:
    juce::File libraryDir_;
    std::vector<soundbrowser::SoundPlace> packs_;
};

void resolveInstrument(const juce::DynamicObject& sounds, juce::DynamicObject& state, Resolver& resolver) {
    const auto pack = sounds.getProperty(fk::kInstrumentPack).toString();
    if (pack.isNotEmpty()) {
        state.setProperty(fk::kInstrumentPack, pack);
        if (sounds.hasProperty(fk::kInstrumentGainDb))
            state.setProperty(fk::kInstrumentGainDb, sounds.getProperty(fk::kInstrumentGainDb));
        // Kept in the state either way, so installing the pack later brings it back on the next open.
        const auto instrument = pack.fromFirstOccurrenceOf("/", false, false);
        if (!sampler::SoundPackLibrary::find(pack.upToFirstOccurrenceOf("/", false, false), instrument))
            resolver.note(instrument, -1);
    }
    if (sounds.hasProperty(fk::kInstrumentFolder)) {
        const auto folder = resolver.path(sounds.getProperty(fk::kInstrumentFolder), -1, /*isFolder=*/true);
        if (folder.isNotEmpty()) {
            state.setProperty(fk::kInstrumentFolder, folder);
            state.setProperty(fk::kInstrumentSfz, sounds.getProperty(fk::kInstrumentSfz));
        }
    }
    if (const auto* list = sounds.getProperty(fk::kInstrumentFiles).getArray()) {
        juce::Array<juce::var> files;
        bool any = false;
        for (const auto& ref : *list) {
            files.add(resolver.path(ref, -1));
            any = any || files.getLast().toString().isNotEmpty();
        }
        if (any) {
            state.setProperty(fk::kInstrumentFiles, files);
            state.setProperty(fk::kInstrumentRegions, sounds.getProperty(fk::kInstrumentRegions));
            state.setProperty(fk::kInstrumentName, sounds.getProperty(fk::kInstrumentName));
        }
    }
}

juce::var stateFor(const juce::DynamicObject& sounds, Resolver& resolver) {
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    for (const char* key : {fk::kSampleFile, fk::kWavetableFile})
        if (sounds.hasProperty(key))
            if (const auto path = resolver.path(sounds.getProperty(key), -1); path.isNotEmpty())
                state->setProperty(key, path);
    resolveInstrument(sounds, *state, resolver);
    for (const char* key : {fk::kWavetableFormula, fk::kWavetableDrawn, "padCount", "pads", "tuneScale", "modSlots"})
        if (sounds.hasProperty(key))
            state->setProperty(key, sounds.getProperty(key));
    if (const auto* list = sounds.getProperty(fk::kPadFiles).getArray()) {
        juce::Array<juce::var> files;
        for (int i = 0; i < list->size(); ++i)
            files.add(resolver.path((*list)[i], i));
        state->setProperty(fk::kPadFiles, files);
    }
    return state->getProperties().isEmpty() ? juce::var() : juce::var(state.get());
}

} // namespace

namespace snippet_sounds_detail {

bool isHash(const juce::String& text) { return text.length() == 64 && text.containsOnly("0123456789abcdef"); }

bool isRecordingName(const juce::String& name) {
    if (name.isEmpty() || name != safeSoundName(name) || !name.containsChar('.'))
        return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    return formats.findFormatForFileExtension(name.fromLastOccurrenceOf(".", true, false)) != nullptr;
}

bool isInnerPath(const juce::String& path) {
    if (path.isEmpty() || path.length() > kMaxInnerPathChars || path.startsWithChar('/') || path.containsChar('\\') ||
        path.containsChar(':'))
        return false;
    const auto parts = juce::StringArray::fromTokens(path, "/", "");
    return std::none_of(parts.begin(), parts.end(),
                        [](const juce::String& part) { return part.isEmpty() || part == "." || part == ".."; });
}

juce::File audioFile(const juce::File& libraryDir, const juce::String& hash, const juce::String& name) {
    return libraryDir.getChildFile(SnippetSounds::kAudioDirName).getChildFile(hash).getChildFile(name);
}

} // namespace snippet_sounds_detail

bool SnippetSounds::isValid(const juce::var& snippet) {
    if (const auto* nodes = snippet.getProperty("nodes", {}).getArray())
        for (const auto& node : *nodes)
            if (const auto* obj = node.getDynamicObject(); obj != nullptr && obj->hasProperty(kKey))
                if (!isValidSounds(obj->getProperty("type").toString(), obj->getProperty(kKey)))
                    return false;
    return true;
}

juce::StringArray SnippetSounds::audioEntries(const juce::var& snippet) {
    juce::StringArray entries;
    const auto add = [&entries](const juce::var& ref) {
        const auto hash = ref.getProperty("audio", {}).toString();
        const auto name = ref.getProperty("recording", {}).toString();
        if (detail::isHash(hash) && detail::isRecordingName(name))
            entries.addIfNotAlreadyThere(hash + "/" + name);
    };
    if (const auto* nodes = snippet.getProperty("nodes", {}).getArray())
        for (const auto& node : *nodes)
            if (const auto* sounds = node.getProperty(kKey, {}).getDynamicObject())
                for (const auto& property : sounds->getProperties()) {
                    if (const auto* list = property.value.getArray())
                        for (const auto& item : *list)
                            add(item);
                    else
                        add(property.value);
                }
    return entries;
}

juce::StringArray SnippetSounds::restore(const juce::var& snippet, juce::AudioProcessorGraph& graph,
                                         const std::map<int, NodeID>& copies, const juce::File& libraryDir) {
    juce::StringArray names;
    const auto* nodes = snippet.getProperty("nodes", {}).getArray();
    if (nodes == nullptr)
        return names;
    for (const auto& nodeVar : *nodes) {
        const auto* obj = nodeVar.getDynamicObject();
        if (obj == nullptr || !obj->hasProperty(kKey))
            continue;
        const auto copy = copies.find((int)obj->getProperty("id"));
        auto* node = copy != copies.end() ? graph.getNodeForId(copy->second) : nullptr;
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        const auto& sounds = obj->getProperty(kKey);
        if (module == nullptr || !isValidSounds(obj->getProperty("type").toString(), sounds))
            continue;
        Resolver resolver(libraryDir);
        for (const auto& saved : savedSoundsFromVar(sounds.getProperty("missing", {})))
            resolver.note(saved.name, saved.slot);
        if (const auto state = stateFor(*sounds.getDynamicObject(), resolver); !state.isVoid())
            module->setExtraState(state);
        if (!resolver.missing.empty()) {
            auto view = module->getCardViewState();
            view.savedWith = resolver.missing;
            module->setCardViewState(view);
        }
        for (const auto& saved : resolver.missing)
            names.addIfNotAlreadyThere(saved.name);
    }
    return names;
}

} // namespace synth
