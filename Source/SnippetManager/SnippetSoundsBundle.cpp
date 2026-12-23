// SnippetSoundsBundle.cpp -- the one-file form of a snippet with recordings. Reading it trusts nothing: the entry
// names are matched against the snippet's own references, sizes are counted while unpacking (never taken from the
// zip's headers), and each recording must hash to the folder it claims.
#include "SnippetManager.h"
#include "SnippetManager/SnippetSounds.h"
#include "SnippetManager/SnippetSoundsInternal.h"
#include "SoundPacks/SoundPackChecksum.h"

namespace synth::snippet_bundle {

namespace {

namespace detail = snippet_sounds_detail;

constexpr const char* kManifestEntry = "snippet.json";
constexpr const char* kAudioPrefix = "audio/";
constexpr int kCopyBlock = 1 << 16;
constexpr int kDeflateLevel = 1; // audio barely compresses, so the fastest level

// Copies at most `limit` bytes; false when the entry holds more or cannot be written.
bool copyBounded(juce::InputStream& in, juce::OutputStream& out, juce::int64 limit, juce::int64& total) {
    juce::HeapBlock<char> block(kCopyBlock);
    while (!in.isExhausted()) {
        const int read = in.read(block.get(), kCopyBlock);
        if (read <= 0)
            break;
        total += read;
        if (total > limit || !out.write(block.get(), (size_t)read))
            return false;
    }
    return true;
}

bool unpack(juce::ZipFile& zip, int index, const juce::File& target, juce::int64 limit, juce::int64& total) {
    std::unique_ptr<juce::InputStream> in(zip.createStreamForEntry(index));
    if (in == nullptr || !target.getParentDirectory().createDirectory().wasOk())
        return false;
    juce::FileOutputStream out(target);
    return out.openedOk() && copyBounded(*in, out, limit, total);
}

juce::var refuse(juce::String& error, const juce::String& why) {
    error = why;
    return {};
}

juce::var readManifest(juce::ZipFile& zip, juce::String& error) {
    const int index = zip.getIndexOfFileName(kManifestEntry);
    std::unique_ptr<juce::InputStream> in(index >= 0 ? zip.createStreamForEntry(index) : nullptr);
    if (in == nullptr)
        return refuse(error, "That file is not a snippet this version can read.");
    juce::MemoryOutputStream text;
    juce::int64 total = 0;
    if (!copyBounded(*in, text, SnippetManager::kMaxImportBytes, total))
        return refuse(error, "That file is too large to be a snippet.");
    auto snippet = juce::JSON::parse(text.toString());
    if (!snippet.isObject())
        return refuse(error, "That file is not a snippet this version can read.");
    if (!SnippetSounds::isValid(snippet))
        return refuse(error, "That file is not a valid snippet.");
    return snippet;
}

} // namespace

bool isBundle(const juce::File& file) {
    juce::FileInputStream in(file);
    char magic[4] = {};
    return in.openedOk() && in.read(magic, 4) == 4 && magic[0] == 'P' && magic[1] == 'K' && magic[2] == 3 &&
           magic[3] == 4;
}

bool write(const juce::var& snippet, const juce::File& libraryDir, const juce::File& destination, juce::String& error) {
    juce::ZipFile::Builder builder;
    const auto manifest = juce::JSON::toString(snippet);
    builder.addEntry(
        std::make_unique<juce::MemoryInputStream>(manifest.toRawUTF8(), manifest.getNumBytesAsUTF8(), true),
        kDeflateLevel, kManifestEntry, juce::Time::getCurrentTime());
    for (const auto& entry : SnippetSounds::audioEntries(snippet)) {
        const auto file = detail::audioFile(libraryDir, entry.upToFirstOccurrenceOf("/", false, false),
                                            entry.fromFirstOccurrenceOf("/", false, false));
        if (!file.existsAsFile()) {
            error = file.getFileName() + " is missing from the library.";
            return false;
        }
        builder.addFile(file, kDeflateLevel, kAudioPrefix + entry);
    }
    // Written beside the destination and swapped in, so a failure never leaves half a file there.
    juce::TemporaryFile temp(destination);
    {
        juce::FileOutputStream out(temp.getFile());
        if (!out.openedOk() || !builder.writeToStream(out, nullptr)) {
            error = "The file could not be written.";
            return false;
        }
    }
    if (!temp.overwriteTargetFileWithTemporary()) {
        error = "The file could not be written.";
        return false;
    }
    return true;
}

juce::var read(const juce::File& bundle, const juce::File& stagingDir, juce::String& error) {
    juce::ZipFile zip(bundle);
    if (zip.getNumEntries() <= 0 || zip.getNumEntries() > SnippetSounds::kMaxRecordings + 1)
        return refuse(error, "That file is not a snippet this version can read.");
    const auto snippet = readManifest(zip, error);
    if (snippet.isVoid())
        return {};

    // Exactly the manifest and the recordings it refers to: any other name (a climbing path included) refuses all.
    juce::StringArray expected;
    for (const auto& entry : SnippetSounds::audioEntries(snippet))
        expected.add(kAudioPrefix + entry);
    juce::StringArray seen;
    for (int i = 0; i < zip.getNumEntries(); ++i) {
        const auto* entry = zip.getEntry(i);
        if (entry == nullptr || entry->isSymbolicLink || seen.contains(entry->filename) ||
            (entry->filename != kManifestEntry && !expected.contains(entry->filename)))
            return refuse(error, "That file holds something a snippet never does.");
        seen.add(entry->filename);
    }
    if (seen.size() != expected.size() + 1)
        return refuse(error, "Some of the snippet's recordings are not in the file.");

    juce::int64 total = 0;
    const std::atomic<bool> neverCancel{false};
    for (const auto& name : expected) {
        const auto target = stagingDir.getChildFile(name);
        if (!unpack(zip, zip.getIndexOfFileName(name), target, SnippetSounds::kMaxRecordingBytes, total))
            return refuse(error, "The recordings in that file are too large or damaged.");
        if (soundpacks::sha256Hex(target, neverCancel) != target.getParentDirectory().getFileName())
            return refuse(error, "A recording in that file is damaged.");
    }
    return snippet;
}

bool adopt(const juce::File& stagingDir, const juce::File& libraryDir) {
    for (const auto& file : stagingDir.getChildFile("audio").findChildFiles(juce::File::findFiles, true)) {
        const auto target = detail::audioFile(libraryDir, file.getParentDirectory().getFileName(), file.getFileName());
        if (!target.existsAsFile() &&
            !(target.getParentDirectory().createDirectory().wasOk() && file.moveFileTo(target)))
            return false;
    }
    return true;
}

} // namespace synth::snippet_bundle
