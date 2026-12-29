#include "LocalHistoryStore.h"
#include "../UserSettings.h"
#include "Project/SafeFileWrite.h"
#include <algorithm>

namespace synth {

namespace {

// juce::Time::fromISO8601() returns a default-constructed (epoch) Time on parse failure, which is
// indistinguishable from a genuinely epoch timestamp — but a real conversation's updatedAt is
// never actually 1970-01-01, so treating "parses to epoch" as "unparseable" is safe here. Pruning
// must treat an unparseable timestamp as "keep" (not "infinitely old"), or corrupt data quietly
// turns into data loss.
bool tryParseIso(const juce::String& iso, juce::Time& out) {
    if (iso.isEmpty())
        return false;
    auto parsed = juce::Time::fromISO8601(iso);
    if (parsed == juce::Time())
        return false;
    out = parsed;
    return true;
}

// How much of a file the list reads first: the header fields sit at its start, ahead of the (large) messages array.
constexpr int kHeadBytes = 8192;

juce::String readHead(const juce::File& file) {
    juce::FileInputStream in(file);
    if (!in.openedOk())
        return {};
    juce::MemoryBlock block;
    in.readIntoMemoryBlock(block, kHeadBytes);
    return juce::String::fromUTF8((const char*)block.getData(), (int)block.getSize());
}

// The fields a file saved before they existed lacks read as auto, unpinned, no project.
void readMetadata(const juce::DynamicObject& obj, juce::String& titleSource, bool& pinned, juce::String& projectName,
                  juce::String& projectPath) {
    titleSource = obj.getProperty("titleSource").toString() == "user" ? "user" : "auto";
    pinned = obj.hasProperty("pinned") && (bool)obj.getProperty("pinned");
    projectName = obj.getProperty("projectName").toString();
    projectPath = obj.getProperty("projectPath").toString();
}

// How much newer a server thread may be than this computer's record (clock difference) and still lose to it.
constexpr double kClockSlackSeconds = 120.0;

} // namespace

const juce::String LocalHistoryStore::kTitleAuto = "auto";
const juce::String LocalHistoryStore::kTitleUser = "user";

juce::File LocalHistoryStore::getDefaultHistoryDirectory() {
    juce::File folder = synth::userSettingsRootDirectory().getChildFile("History");

    if (!folder.exists())
        folder.createDirectory();

    return folder;
}

juce::String LocalHistoryStore::newConversationId() { return juce::Uuid().toString(); }

// ---------------------------------------------------------------------------------------
// Pure JSON transforms
// ---------------------------------------------------------------------------------------

namespace {

juce::var messageToVar(const LocalConversationMessage& m);
bool messageFromVar(const juce::var& mv, LocalConversationMessage& out);

juce::var messagesToVar(const std::vector<LocalConversationMessage>& messages) {
    juce::Array<juce::var> list;
    for (const auto& m : messages)
        list.add(messageToVar(m));
    return list;
}

juce::var messageToVar(const LocalConversationMessage& m) {
    juce::DynamicObject::Ptr mo = new juce::DynamicObject();
    mo->setProperty("role", m.role);
    mo->setProperty("content", m.content);
    mo->setProperty("createdAt", m.createdAt);
    if (!m.versions.empty()) {
        juce::Array<juce::var> versions;
        for (const auto& version : m.versions) {
            juce::DynamicObject::Ptr vo = new juce::DynamicObject();
            vo->setProperty("text", version.text);
            vo->setProperty("messages", messagesToVar(version.messages));
            versions.add(juce::var(vo.get()));
        }
        mo->setProperty("versions", versions);
        mo->setProperty("versionShown", m.versionShown);
    }
    return juce::var(mo.get());
}

void messagesFromVar(const juce::var& list, std::vector<LocalConversationMessage>& out) {
    if (auto* arr = list.getArray())
        for (const auto& mv : *arr) {
            LocalConversationMessage msg;
            if (messageFromVar(mv, msg))
                out.push_back(std::move(msg));
        }
}

bool messageFromVar(const juce::var& mv, LocalConversationMessage& out) {
    auto* mo = mv.getDynamicObject();
    if (mo == nullptr)
        return false;
    out.role = mo->hasProperty("role") ? mo->getProperty("role").toString() : juce::String();
    out.content = mo->hasProperty("content") ? mo->getProperty("content").toString() : juce::String();
    out.createdAt = mo->hasProperty("createdAt") ? mo->getProperty("createdAt").toString() : juce::String();
    if (auto* versions = mo->getProperty("versions").getArray())
        for (const auto& vv : *versions) {
            LocalVersion version;
            version.text = vv.getProperty("text", {}).toString();
            messagesFromVar(vv.getProperty("messages", {}), version.messages);
            out.versions.push_back(std::move(version));
        }
    out.versionShown =
        out.versions.empty() ? 0 : juce::jlimit(0, (int)out.versions.size() - 1, (int)mo->getProperty("versionShown"));
    return true;
}

} // namespace

juce::var LocalHistoryStore::conversationToVar(const LocalConversation& conversation) {
    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    root->setProperty("id", conversation.id);
    root->setProperty("title", conversation.title);
    root->setProperty("createdAt", conversation.createdAt);
    root->setProperty("updatedAt", conversation.updatedAt);
    // Written before "messages" so the list's header read (summaryFromHead) finds them without the message bodies.
    root->setProperty("titleSource", conversation.titleSource);
    root->setProperty("pinned", conversation.pinned);
    root->setProperty("projectName", conversation.projectName);
    root->setProperty("projectPath", conversation.projectPath);
    root->setProperty("cloudId", conversation.cloudId);
    root->setProperty("hasSong", conversation.hasSong);
    root->setProperty("hasVersions", conversation.hasVersions);
    root->setProperty("messages", messagesToVar(conversation.messages));

    return juce::var(root.get());
}

bool LocalHistoryStore::conversationFromVar(const juce::var& v, LocalConversation& out) {
    auto* obj = v.getDynamicObject();
    if (obj == nullptr || !obj->hasProperty("id"))
        return false;

    juce::String id = obj->getProperty("id").toString();
    if (id.isEmpty())
        return false;

    LocalConversation result;
    result.id = id;
    result.title = obj->hasProperty("title") ? obj->getProperty("title").toString() : juce::String();
    result.createdAt = obj->hasProperty("createdAt") ? obj->getProperty("createdAt").toString() : juce::String();
    result.updatedAt = obj->hasProperty("updatedAt") ? obj->getProperty("updatedAt").toString() : juce::String();
    readMetadata(*obj, result.titleSource, result.pinned, result.projectName, result.projectPath);
    result.cloudId = obj->getProperty("cloudId").toString();
    result.hasSong = (bool)obj->getProperty("hasSong");
    result.hasVersions = (bool)obj->getProperty("hasVersions");

    if (obj->hasProperty("messages"))
        messagesFromVar(obj->getProperty("messages"), result.messages);

    out = std::move(result);
    return true;
}

bool LocalHistoryStore::summaryFromVar(const juce::var& v, LocalConversationSummary& out) {
    auto* obj = v.getDynamicObject();
    if (obj == nullptr || !obj->hasProperty("id"))
        return false;

    juce::String id = obj->getProperty("id").toString();
    if (id.isEmpty())
        return false;

    LocalConversationSummary result;
    result.id = id;
    result.title = obj->hasProperty("title") ? obj->getProperty("title").toString() : juce::String();
    result.createdAt = obj->hasProperty("createdAt") ? obj->getProperty("createdAt").toString() : juce::String();
    result.updatedAt = obj->hasProperty("updatedAt") ? obj->getProperty("updatedAt").toString() : juce::String();
    readMetadata(*obj, result.titleSource, result.pinned, result.projectName, result.projectPath);
    result.cloudId = obj->getProperty("cloudId").toString();
    result.hasSong = (bool)obj->getProperty("hasSong");
    result.hasVersions = (bool)obj->getProperty("hasVersions");

    out = std::move(result);
    return true;
}

bool LocalHistoryStore::summaryFromHead(const juce::String& head, LocalConversationSummary& out) {
    // A tiny reader for the flat string fields before "messages": `{ "key": "value", ... "messages": [`. Anything
    // else (a non-string value, a key order that puts messages first, text that ends early) is "not found here", and
    // the caller parses the whole file instead.
    auto p = head.getCharPointer();
    const auto skipSpace = [&p] {
        while (!p.isEmpty() && p.isWhitespace())
            ++p;
    };
    // Reads a quoted string's raw body (escapes kept) and decodes it; false when it does not close.
    const auto readString = [&p](juce::String& decoded) {
        if (*p != '"')
            return false;
        ++p;
        juce::String raw;
        while (!p.isEmpty() && *p != '"') {
            if (*p == '\\') {
                raw += *p;
                ++p;
                if (p.isEmpty())
                    return false;
            }
            raw += *p;
            ++p;
        }
        if (p.isEmpty())
            return false;
        ++p;
        // The parser takes only an object or array at the top: decode the string inside a one-item array.
        const auto parsed = juce::JSON::parse("[\"" + raw + "\"]");
        if (auto* items = parsed.getArray(); items != nullptr && items->size() == 1)
            decoded = (*items)[0].toString();
        else
            return false;
        return true;
    };

    // Reads the literal true or false.
    const auto readBool = [&p](bool& value) {
        const auto matches = [&p](const char* word) {
            auto q = p;
            for (const char* c = word; *c != 0; ++c, ++q)
                if (*q != (juce::juce_wchar)*c)
                    return false;
            return true;
        };
        if (matches("true")) {
            p += 4;
            value = true;
            return true;
        }
        if (matches("false")) {
            p += 5;
            value = false;
            return true;
        }
        return false;
    };

    skipSpace();
    if (*p != '{')
        return false;
    ++p;

    LocalConversationSummary result;
    while (true) {
        skipSpace();
        juce::String key;
        if (!readString(key))
            return false;
        skipSpace();
        if (*p != ':')
            return false;
        ++p;
        skipSpace();
        if (key == "messages") {
            if (result.id.isEmpty())
                return false;
            out = std::move(result);
            return true;
        }
        juce::String value;
        if (key == "pinned" || key == "hasSong" || key == "hasVersions") { // the bools before "messages"
            bool isTrue = false;
            if (!readBool(isTrue))
                return false;
            (key == "pinned" ? result.pinned : key == "hasSong" ? result.hasSong : result.hasVersions) = isTrue;
        } else if (!readString(value)) {
            return false;
        } else if (key == "titleSource") {
            result.titleSource = value == "user" ? "user" : "auto";
        } else if (key == "projectName") {
            result.projectName = value;
        } else if (key == "projectPath") {
            result.projectPath = value;
        } else if (key == "cloudId") {
            result.cloudId = value;
        }
        if (key == "id")
            result.id = value;
        else if (key == "title")
            result.title = value;
        else if (key == "createdAt")
            result.createdAt = value;
        else if (key == "updatedAt")
            result.updatedAt = value;
        skipSpace();
        if (*p != ',')
            return false;
        ++p;
    }
}

// ---------------------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------------------

juce::File LocalHistoryStore::fileForId(const juce::File& dir, const juce::String& id) {
    auto safe = juce::File::createLegalFileName(id.trim());
    if (safe.isEmpty())
        return {};
    return dir.getChildFile(safe + ".json");
}

int LocalHistoryStore::sanitiseRetentionDays(int retentionDays) {
    switch (retentionDays) {
    case 30:
    case 90:
    case 180:
    case 365:
    case kRetainForever:
        return retentionDays;
    default:
        return kDefaultRetentionDays;
    }
}

bool LocalHistoryStore::save(const juce::File& dir, const LocalConversation& conversation, int retentionDays) {
    if (conversation.id.isEmpty())
        return false;

    if (!dir.exists() && !dir.createDirectory())
        return false;

    auto file = fileForId(dir, conversation.id);
    if (file == juce::File())
        return false;

    bool ok = writeTextSafely(file, juce::JSON::toString(conversationToVar(conversation)));
    if (ok)
        pruneOldConversations(dir, retentionDays);
    return ok;
}

std::vector<LocalConversationSummary> LocalHistoryStore::list(const juce::File& dir) {
    std::vector<LocalConversationSummary> result;
    if (!dir.isDirectory())
        return result;

    juce::Array<juce::File> files;
    dir.findChildFiles(files, juce::File::findFiles, false, "*.json");

    for (const auto& file : files) {
        LocalConversationSummary summary;
        // The header is all a list row needs: read the start of the file, and only when that cannot answer (an odd
        // key order, a very long title) parse the whole file.
        if (!summaryFromHead(readHead(file), summary)) {
            auto json = juce::JSON::parse(file.loadFileAsString());
            if (!summaryFromVar(json, summary))
                continue; // unreadable/corrupt file: skip it rather than surface a broken row
        }
        result.push_back(std::move(summary));
    }

    // ISO8601 timestamps sort lexicographically the same as chronologically, so a plain string
    // comparison is enough — no need to parse every timestamp just to order the list.
    std::sort(result.begin(), result.end(), [](const LocalConversationSummary& a, const LocalConversationSummary& b) {
        return a.updatedAt > b.updatedAt;
    });

    return result;
}

bool LocalHistoryStore::get(const juce::File& dir, const juce::String& id, LocalConversation& out) {
    auto file = fileForId(dir, id);
    if (file == juce::File() || !file.existsAsFile())
        return false;

    auto json = juce::JSON::parse(file.loadFileAsString());
    return conversationFromVar(json, out);
}

bool LocalHistoryStore::deleteOne(const juce::File& dir, const juce::String& id) {
    auto file = fileForId(dir, id);
    if (file == juce::File() || !file.existsAsFile())
        return false;
    return file.deleteFile();
}

// Rewrites one saved conversation with `change` applied, keeping its updatedAt and everything else. Age pruning is
// off for this write: a rename or a pin is no reason to delete other chats.
bool LocalHistoryStore::edit(const juce::File& dir, const juce::String& id,
                             const std::function<void(LocalConversation&)>& change) {
    LocalConversation conversation;
    if (!get(dir, id, conversation))
        return false;
    change(conversation);
    return save(dir, conversation, kRetainForever);
}

bool LocalHistoryStore::rename(const juce::File& dir, const juce::String& id, const juce::String& newTitle) {
    const auto title = newTitle.trim();
    if (title.isEmpty())
        return false;
    return edit(dir, id, [&title](LocalConversation& c) {
        c.title = title;
        c.titleSource = kTitleUser;
    });
}

bool LocalHistoryStore::setPinned(const juce::File& dir, const juce::String& id, bool pinned) {
    return edit(dir, id, [pinned](LocalConversation& c) { c.pinned = pinned; });
}

// ---------------------------------------------------------------------------------------
// Cloud rows: a local overlay
// ---------------------------------------------------------------------------------------

namespace {
// Not *.json: list() and deleteAll() work on conversation files only, and this file must never read as one.
juce::File overlayFile(const juce::File& dir) { return dir.getChildFile("cloud-overlay.overlay"); }
} // namespace

std::map<juce::String, LocalHistoryStore::OverlayEntry> LocalHistoryStore::loadOverlay(const juce::File& dir) {
    std::map<juce::String, OverlayEntry> overlay;
    const auto root = juce::JSON::parse(overlayFile(dir).loadFileAsString());
    auto* object = root.getDynamicObject();
    if (object == nullptr)
        return overlay;
    for (const auto& property : object->getProperties()) {
        auto* entry = property.value.getDynamicObject();
        if (entry == nullptr)
            continue;
        OverlayEntry value;
        value.title = entry->getProperty("title").toString();
        value.pinned = (bool)entry->getProperty("pinned");
        value.hidden = (bool)entry->getProperty("hidden");
        overlay[property.name.toString()] = std::move(value);
    }
    return overlay;
}

bool LocalHistoryStore::saveOverlay(const juce::File& dir, const std::map<juce::String, OverlayEntry>& overlay) {
    if (!dir.exists() && !dir.createDirectory())
        return false;
    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    for (const auto& [id, value] : overlay) {
        juce::DynamicObject::Ptr entry = new juce::DynamicObject();
        entry->setProperty("title", value.title);
        entry->setProperty("pinned", value.pinned);
        entry->setProperty("hidden", value.hidden);
        root->setProperty(juce::Identifier(id), juce::var(entry.get()));
    }
    return writeTextSafely(overlayFile(dir), juce::JSON::toString(juce::var(root.get())));
}

void LocalHistoryStore::applyOverlay(std::vector<LocalConversationSummary>& list,
                                     const std::map<juce::String, OverlayEntry>& overlay) {
    if (overlay.empty())
        return;
    for (auto& summary : list) {
        const auto found = overlay.find(summary.id);
        if (found == overlay.end())
            continue;
        if (found->second.title.isNotEmpty()) {
            summary.title = found->second.title;
            summary.titleSource = kTitleUser;
        }
        summary.pinned = found->second.pinned;
    }
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&overlay](const LocalConversationSummary& c) {
                                  const auto found = overlay.find(c.id);
                                  return found != overlay.end() && found->second.hidden;
                              }),
               list.end());
}

bool LocalHistoryStore::editOverlay(const juce::File& dir, const juce::String& id,
                                    const std::function<void(OverlayEntry&)>& change) {
    auto overlay = loadOverlay(dir);
    change(overlay[id]);
    return saveOverlay(dir, overlay);
}

std::vector<LocalConversationSummary>
LocalHistoryStore::mergeSongChats(std::vector<LocalConversationSummary> cloud,
                                  const std::vector<LocalConversationSummary>& local) {
    std::vector<LocalConversationSummary> onlyHere;
    for (const auto& record : local) { // newest first, so the newest record of a thread wins
        if (!record.hasSong && !record.hasVersions)
            continue; // what only this record keeps: a built song, an edited message's other versions
        const auto row = std::find_if(cloud.begin(), cloud.end(), [&record](const LocalConversationSummary& c) {
            return c.id == record.id || (record.cloudId.isNotEmpty() && c.id == record.cloudId);
        });
        if (row != cloud.end()) {
            juce::Time here, server;
            const bool serverNewer = tryParseIso(record.updatedAt, here) && tryParseIso(row->updatedAt, server) &&
                                     (server - here).inSeconds() > kClockSlackSeconds;
            if (!serverNewer && row->localId.isEmpty()) {
                row->localId = record.id;
                row->projectName = record.projectName;
                row->projectPath = record.projectPath;
            }
        } else if (record.cloudId.isEmpty()) { // a thread the server no longer lists stays gone
            onlyHere.push_back(record);
            onlyHere.back().localId = record.id;
            onlyHere.back().localOnly = true;
        }
    }
    if (onlyHere.empty())
        return cloud;
    cloud.insert(cloud.end(), onlyHere.begin(), onlyHere.end());
    // The two sides write their times in different zones: compare instants, not text.
    std::stable_sort(cloud.begin(), cloud.end(),
                     [](const LocalConversationSummary& a, const LocalConversationSummary& b) {
                         return juce::Time::fromISO8601(a.updatedAt) > juce::Time::fromISO8601(b.updatedAt);
                     });
    return cloud;
}

void LocalHistoryStore::clearOverlay(const juce::File& dir) { overlayFile(dir).deleteFile(); }

int LocalHistoryStore::deleteAll(const juce::File& dir) {
    if (!dir.isDirectory())
        return 0;

    juce::Array<juce::File> files;
    dir.findChildFiles(files, juce::File::findFiles, false, "*.json");

    int count = 0;
    for (auto& file : files)
        if (file.deleteFile())
            ++count;
    return count;
}

void LocalHistoryStore::pruneOldConversations(const juce::File& dir, int retentionDays) {
    const int days = sanitiseRetentionDays(retentionDays);

    if (days != kRetainForever) {
        const auto cutoff = juce::Time::getCurrentTime() - juce::RelativeTime::days((double)days);
        for (const auto& summary : list(dir)) {
            juce::Time updated;
            if (summary.pinned)
                continue; // a pinned chat is kept until the person deletes it
            if (!tryParseIso(summary.updatedAt, updated))
                continue; // corrupt/unparseable timestamp: keep the file, don't treat as ancient
            if (updated < cutoff)
                deleteOne(dir, summary.id);
        }
    }

    // Hard cap, independent of (and enforced after) the age-based rule above.
    // The list never holds more chats than there are files, so opening every file to sort them waits for that.
    if (dir.getNumberOfChildFiles(juce::File::findFiles, "*.json") <= kHardCapFiles)
        return;
    auto remaining = list(dir); // re-list: age pruning above may have removed files
    if ((int)remaining.size() > kHardCapFiles) {
        // remaining is sorted updatedAt descending (most recent first) — drop from the tail
        // (oldest) down to the cap.
        for (size_t i = (size_t)kHardCapFiles; i < remaining.size(); ++i)
            deleteOne(dir, remaining[i].id);
    }
}

} // namespace synth
