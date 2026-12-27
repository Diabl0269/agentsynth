#include "Project/ProjectTemplates.h"

#include "Project/SafeFileWrite.h"
#include "Timeline/AssetManager.h"
#include "UserSettings.h"
#include <algorithm>

namespace synth {

namespace {

constexpr const char* kSavingMarker = ".saving-";

// Sets `key` to an empty array on `obj` when it holds one.
void emptyArray(juce::DynamicObject& obj, const char* key) {
    if (obj.hasProperty(key))
        obj.setProperty(key, juce::Array<juce::var>());
}

void stripTrack(juce::DynamicObject& track, bool keepClips) {
    track.setProperty("soloed", false);
    track.setProperty("armed", false);
    track.removeProperty("takeSets");
    track.removeProperty("takeLanes");
    track.removeProperty("soloLane");
    track.removeProperty("freeze");
    if (!keepClips)
        emptyArray(track, "clips");
    if (keepClips)
        return;
    if (auto* lanes = track.getProperty("lanes").getArray())
        for (auto& lane : *lanes)
            if (auto* laneObj = lane.getDynamicObject())
                emptyArray(*laneObj, "points");
}

// Replaces the folder `target` with the finished `built` one. The old template goes only once the new one is whole.
bool moveIntoPlace(const juce::File& built, const juce::File& target) {
    if (target.exists() && !target.deleteRecursively())
        return false;
    return built.moveFileTo(target);
}

// "solo" on a Channel Strip would silence a project that starts from the template (the same scrub a track preset gets).
// False when the file could not be written.
bool scrubSolo(const juce::File& projectJson) {
    auto root = juce::JSON::parse(projectJson);
    if (auto* nodes = root.getProperty("nodes", {}).getArray())
        for (auto& node : *nodes)
            if (auto* nodeObj = node.getDynamicObject())
                if (auto* state = nodeObj->getProperty("state").getDynamicObject())
                    state->removeProperty("solo");
    return writeTextSafely(projectJson, juce::JSON::toString(root));
}

} // namespace

juce::File ProjectTemplates::getDefaultTemplatesDirectory() {
    auto folder = synth::userSettingsRootDirectory().getChildFile(kFolderName);
    if (!folder.exists())
        folder.createDirectory();
    return folder;
}

juce::String ProjectTemplates::sanitiseName(const juce::String& raw) {
    auto cleaned = juce::File::createLegalFileName(raw.trim());
    while (cleaned.startsWithChar('.'))
        cleaned = cleaned.substring(1);
    cleaned = cleaned.trim();
    if (cleaned.length() > kMaxNameLength)
        cleaned = cleaned.substring(0, kMaxNameLength).trim();
    return cleaned;
}

juce::File ProjectTemplates::fileForName(const juce::File& dir, const juce::String& name) {
    const auto safe = sanitiseName(name);
    if (safe.isEmpty())
        return {};
    return dir.getChildFile(safe + ProjectBundle::kBundleExtension);
}

bool ProjectTemplates::exists(const juce::File& dir, const juce::String& name) {
    const auto file = fileForName(dir, name);
    return file != juce::File() && file.exists();
}

juce::Array<TemplateInfo> ProjectTemplates::list(const juce::File& dir) {
    juce::Array<TemplateInfo> out;
    for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "*", juce::File::findDirectories)) {
        const auto bundle = entry.getFile();
        if (!ProjectBundle::isBundle(bundle))
            continue;
        TemplateInfo info;
        info.name = bundle.getFileNameWithoutExtension();
        info.dir = bundle;
        const auto root = juce::JSON::parse(bundle.getChildFile(ProjectBundle::kProjectFileName));
        if (auto* tracks = root.getProperty("timeline", {}).getProperty("tracks", {}).getArray()) {
            info.trackCount = tracks->size();
            for (const auto& track : *tracks)
                if (auto* clips = track.getProperty("clips", {}).getArray(); clips != nullptr && !clips->isEmpty())
                    info.hasClips = true;
        }
        info.bpm = (double)root.getProperty("transport", {}).getProperty("bpm", 0.0);
        out.add(info);
    }
    std::sort(out.begin(), out.end(),
              [](const TemplateInfo& a, const TemplateInfo& b) { return a.name.compareIgnoreCase(b.name) < 0; });
    return out;
}

juce::var ProjectTemplates::templateTimelineVar(const TimelineDoc& timeline, bool keepClips) {
    auto state = timeline.toVar();
    auto* root = state.getDynamicObject();
    if (root == nullptr)
        return state;
    if (auto* tracks = root->getProperty("tracks").getArray())
        for (auto& track : *tracks)
            if (auto* trackObj = track.getDynamicObject())
                stripTrack(*trackObj, keepClips);
    if (!keepClips) {
        emptyArray(*root, "markers");
        root->removeProperty("sections");
        root->removeProperty("nextSectionId");
    }
    return state;
}

TemplateSaveResult ProjectTemplates::save(const juce::File& dir, const juce::String& rawName, bool keepClips,
                                          bool replace, const TemplateSource& source) {
    TemplateSaveResult result;
    result.name = sanitiseName(rawName);
    if (result.name.isEmpty()) {
        result.status = TemplateSaveStatus::InvalidName;
        result.message = "The name is empty or cannot be used";
        return result;
    }
    const auto target = fileForName(dir, result.name);
    if (target.exists() && !replace) {
        result.status = TemplateSaveStatus::NameTaken;
        result.message = "A template with this name already exists";
        return result;
    }
    if (!dir.exists() && !dir.createDirectory()) {
        result.message = "The templates folder could not be created";
        return result;
    }

    TimelineDoc work;
    if (!work.fromVar(templateTimelineVar(source.timeline, keepClips))) {
        result.message = "The timeline could not be copied";
        return result;
    }

    const auto building = dir.getChildFile(juce::String(kSavingMarker) + result.name);
    building.deleteRecursively();
    // Audio goes in first: the copies rewrite the clips of `work` (never the open project's) to the template's Audio/.
    // The project's own files before the recordings: once adopted, a recording reads like one of them.
    if (keepClips) {
        const auto assetRoot = building;
        assetRoot.createDirectory();
        AssetManager::carryAssetsToBundle(work, source.sourceBundleDir, assetRoot);
        AssetManager::adoptRecordingsAssets(work, source.recordingsRoot, assetRoot);
    }

    const auto saved =
        ProjectBundle::save(building, source.graph, work, source.patchDocument, source.macros, source.midiRemote,
                            source.panLaw, source.mixerView, source.transport, source.view, source.knowledge);
    if (!saved.ok) {
        building.deleteRecursively();
        result.message = saved.message;
        return result;
    }
    if (!scrubSolo(building.getChildFile(ProjectBundle::kProjectFileName))) {
        building.deleteRecursively();
        result.message = "The template could not be written";
        return result;
    }

    if (!moveIntoPlace(building, target)) {
        building.deleteRecursively();
        result.message = "The template could not be moved into the templates folder";
        return result;
    }
    result.status = TemplateSaveStatus::Ok;
    return result;
}

int ProjectTemplates::stageClipAudio(TimelineDoc& timeline, const juce::File& templateDir,
                                     const juce::File& recordingsRoot) {
    return AssetManager::carryAssetsToRecordings(timeline, templateDir, recordingsRoot);
}

} // namespace synth
