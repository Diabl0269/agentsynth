// SnippetManagerShare.cpp -- Export and Import of a snippet file: the file leaves and enters the library untouched
// unless it fails the same checks a dropped snippet runs.
#include "SnippetManager.h"
#include "SnippetManager/SnippetSounds.h"
#include "SnippetManager/SnippetSoundsInternal.h"
#include <algorithm>

namespace synth {

namespace {

SnippetShareResult refused(const juce::String& why) {
    SnippetShareResult result;
    result.message = why + " Nothing was added.";
    return result;
}

// How many macro entries carry a face key, and how many of the macros an insert produced still do.
int facesInFile(const juce::var& snippet) {
    int count = 0;
    if (auto* obj = snippet.getDynamicObject())
        if (auto* macros = obj->getProperty("macros").getArray())
            for (const auto& macro : *macros)
                if (auto* macroObj = macro.getDynamicObject(); macroObj != nullptr && macroObj->hasProperty("face"))
                    ++count;
    return count;
}

void removeFaces(juce::var& snippet) {
    if (auto* obj = snippet.getDynamicObject())
        if (auto* macros = obj->getProperty("macros").getArray())
            for (auto& macro : *macros)
                if (auto* macroObj = macro.getDynamicObject())
                    macroObj->removeProperty("face");
}

// A folder for one import's unpacked recordings, gone again whatever the outcome.
struct StagingFolder {
    juce::File dir;
    explicit StagingFolder(const juce::File& libraryDir)
        : dir(libraryDir.getChildFile(".import-" + juce::Uuid().toString())) {}
    ~StagingFolder() { dir.deleteRecursively(); }
};

// A plain snippet file may only refer to recordings the library already holds.
bool recordingsAreHere(const juce::var& snippet, const juce::File& libraryDir) {
    const auto entries = SnippetSounds::audioEntries(snippet);
    return std::all_of(entries.begin(), entries.end(), [&libraryDir](const juce::String& entry) {
        return snippet_sounds_detail::audioFile(libraryDir, entry.upToFirstOccurrenceOf("/", false, false),
                                                entry.fromFirstOccurrenceOf("/", false, false))
            .existsAsFile();
    });
}

// The snippet `source` holds, a bundle's recordings unpacked into `staging`; void with `why` when it cannot be taken.
juce::var readSnippetFile(const juce::File& source, const juce::File& libraryDir, const juce::File& staging,
                          juce::String& why) {
    if (!source.existsAsFile()) {
        why = "That file could not be found.";
        return {};
    }
    const auto bytes = source.getSize();
    const bool bundle = bytes > 0 && snippet_bundle::isBundle(source);
    const auto limit =
        bundle ? SnippetSounds::kMaxRecordingBytes + SnippetManager::kMaxImportBytes : SnippetManager::kMaxImportBytes;
    if (bytes <= 0 || bytes > limit) {
        why = bytes <= 0 ? "That file is empty." : "That file is too large to be a snippet.";
        return {};
    }
    auto snippet = bundle ? snippet_bundle::read(source, staging, why) : juce::JSON::parse(source.loadFileAsString());
    if (why.isNotEmpty())
        return {};
    if (!snippet.isObject() || SnippetManager::getModuleCount(snippet) <= 0)
        why = "That file is not a snippet this version can read.";
    else if (!SnippetSounds::isValid(snippet))
        why = "That file is not a valid snippet.";
    else if (!bundle && !recordingsAreHere(snippet, libraryDir))
        why = "That file's recordings are not in it.";
    return why.isEmpty() ? snippet : juce::var();
}

// The untrusted insert path into a graph nobody sees: what a drop of this file would do, with no side effect.
std::vector<Macro> dryRunInsert(const juce::var& snippet, bool& rejected) {
    juce::AudioProcessorGraph scratch;
    std::vector<Macro> macros;
    const auto added = SnippetManager::insertSnippet(snippet, scratch, {0, 0}, /*includeExtraState=*/false, &macros,
                                                     /*trustedPayload=*/false);
    rejected = added.empty();
    return macros;
}

} // namespace

juce::String SnippetManager::uniqueName(const juce::File& dir, const juce::String& name) {
    const auto base = sanitiseName(name);
    if (!fileForName(dir, base).existsAsFile())
        return base;
    for (int n = 2;; ++n) {
        const auto suffix = " " + juce::String(n);
        const auto candidate = base.substring(0, kMaxNameLength - suffix.length()).trim() + suffix;
        if (!fileForName(dir, candidate).existsAsFile())
            return candidate;
    }
}

SnippetShareResult SnippetManager::exportSnippet(const juce::File& dir, const juce::String& name,
                                                 const juce::File& destination) {
    SnippetShareResult result;
    const auto source = fileForName(dir, name);
    if (destination == juce::File() || !source.existsAsFile()) {
        result.message = "Could not export \"" + name + "\".";
        return result;
    }
    const auto target =
        destination.hasFileExtension(kFileExtension) ? destination : destination.withFileExtension(kFileExtension);
    result.name = name;
    // A snippet with recordings leaves as one file holding them; any other leaves byte for byte.
    const auto snippet = loadSnippet(source);
    juce::String why;
    result.ok = SnippetSounds::audioEntries(snippet).isEmpty() ? source.copyFileTo(target)
                                                               : snippet_bundle::write(snippet, dir, target, why);
    result.message = result.ok ? "Exported snippet \"" + name + "\" to " + target.getFileName()
                               : "Could not export \"" + name + "\" to " + target.getFileName() + "." +
                                     (why.isEmpty() ? juce::String() : " " + why);
    return result;
}

SnippetShareResult SnippetManager::importSnippet(const juce::File& source, const juce::File& dir) {
    const StagingFolder staging(dir);
    juce::String why;
    auto snippet = readSnippetFile(source, dir, staging.dir, why);
    if (snippet.isVoid())
        return refused(why);

    bool rejected = false;
    const auto macros = dryRunInsert(snippet, rejected);
    if (rejected)
        return refused("That file is not a valid snippet.");

    SnippetShareResult result;
    const int facesWritten = facesInFile(snippet);
    const int facesKept =
        (int)std::count_if(macros.begin(), macros.end(), [](const Macro& m) { return m.face.has_value(); });
    result.faceDropped = facesKept < facesWritten;
    if (result.faceDropped)
        removeFaces(snippet);

    auto name = getSnippetName(snippet);
    if (sanitiseName(name).isEmpty())
        name = source.getFileNameWithoutExtension();
    result.name = uniqueName(dir, name);
    if (result.name.isEmpty() || !snippet_bundle::adopt(staging.dir, dir) || !saveSnippet(dir, result.name, snippet))
        return refused("The snippet could not be saved to the library.");

    result.ok = true;
    result.message = "Imported snippet \"" + result.name + "\"";
    if (result.faceDropped)
        result.message += ". The module's face could not be read, so it shows as a plain macro";
    return result;
}

} // namespace synth
