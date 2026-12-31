#include "ProjectBundle.h"

#include "AI/KnowledgeProjectDoc.h"
#include "Branding.h"
#include "MacroPortRepair.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Project/ModuleFileRefs.h"
#include "Project/SafeFileWrite.h"
#include "Timeline/TimelineReconciler.h"
#include "UI/Layout/LayoutUtil.h"
#include "UserSettings.h"
#include <algorithm>
#include <utility>
#include <vector>

namespace synth {

namespace {
constexpr const char* kTimelineKey = "timeline";
constexpr const char* kMacrosKey = "macros";
constexpr const char* kMidiRemoteKey = "midiRemote";
constexpr const char* kMixerPanLawKey = "mixerPanLaw";
constexpr const char* kMixerViewKey = "mixerView";
constexpr const char* kTransportKey = "transport";
constexpr const char* kViewKey = "view";
constexpr const char* kKnowledgeKey = "knowledge";

// Takes the "knowledge" key out of the project object so the patch validator never sees it (void when absent).
juce::var detachKnowledge(juce::DynamicObject& root) {
    const auto value = root.getProperty(kKnowledgeKey);
    root.removeProperty(kKnowledgeKey);
    return value;
}

// A missing or malformed value reads as the default: a note list never blocks opening a project.
KnowledgeProjectDoc readKnowledge(const juce::var& value) {
    KnowledgeProjectDoc doc;
    if (!doc.fromVar(value))
        doc = KnowledgeProjectDoc();
    return doc;
}
} // namespace

// Nothing may sit left of or above the canvas origin (the wall): a card there is unpainted and unclickable. A project
// saved by an older build can hold such a card (a Poly MIDI placed a layer gap left of a card at the wall), so a load
// slides the WHOLE patch right by the overshoot plus LayoutUtil::kWallCableRoom (so the furthest-left card has its
// input cables visible, not a jack on the wall) and down by the overshoot, keeping every card's place relative to the
// others. The saved view is not panned with it: the slid patch shows from its left edge, the card that was past the
// wall included. A collapsed macro's card counts; an expanded macro's stored bounds mean nothing and only move along.
juce::Point<int> ProjectBundle::moveOntoCanvas(juce::AudioProcessorGraph& graph, MacroSet& macros) {
    int minX = 0;
    int minY = 0;
    for (auto* node : graph.getNodes()) {
        if (node->properties.contains("x"))
            minX = std::min(minX, (int)node->properties["x"]);
        if (node->properties.contains("y"))
            minY = std::min(minY, (int)node->properties["y"]);
    }
    for (const auto& macro : macros.getAll())
        if (macro.collapsed) {
            minX = std::min(minX, macro.bounds.getX());
            minY = std::min(minY, macro.bounds.getY());
        }
    // A patch already on the canvas (x >= 0) is left exactly where it was, even a card hand-dragged to the wall.
    const juce::Point<int> shift(minX < 0 ? synth::LayoutUtil::kWallCableRoom - minX : 0, -minY);
    if (shift.isOrigin())
        return shift;
    for (auto* node : graph.getNodes()) {
        if (node->properties.contains("x"))
            node->properties.set("x", (int)node->properties["x"] + shift.x);
        if (node->properties.contains("y"))
            node->properties.set("y", (int)node->properties["y"] + shift.y);
    }
    for (const auto& macro : macros.getAll())
        if (auto* live = macros.find(macro.id))
            live->bounds.translate(shift.x, shift.y);
    return shift;
}

bool ProjectBundle::isBundle(const juce::File& dir) {
    if (!dir.isDirectory())
        return false;
    if (!dir.getFileName().endsWithIgnoreCase(kBundleExtension))
        return false;
    return dir.getChildFile(kProjectFileName).existsAsFile();
}

juce::var ProjectBundle::buildProjectJson(const juce::File& bundleDir, juce::AudioProcessorGraph& graph,
                                          const TimelineDoc& timeline, PatchDocument& patchDocument,
                                          const MacroSet& macros, const MidiRemoteProjectDoc& midiRemote,
                                          MixerPanLaw panLaw, const MixerViewDoc* mixerView,
                                          const TransportDoc* transport, const ViewDoc* view,
                                          const KnowledgeProjectDoc* knowledge) {
    auto json = AIStateMapper::graphToJSON(graph);
    // Module files already inside this bundle are written bundle-relative, so the project keeps
    // working after it is moved, renamed or unzipped elsewhere; outside files stay absolute.
    ModuleFileRefs::relativizeForSave(json, bundleDir);
    // Re-merge whatever unknown top-level keys were stashed on this bundle's last load — mirrors
    // GraphEditor::savePreset. A stale "timeline" among them (e.g. this document started life as a
    // plain .json that already carried one) is overwritten below: the live TimelineDoc is
    // authoritative on save, not whatever happened to be stashed.
    json = patchDocument.toVar(json);

    auto* rootObj = json.getDynamicObject();
    if (rootObj != nullptr) {
        // Set LAST so a fresh timeline/macros/midiRemote always wins over a stashed one.
        // "midiRemote" is set LAST OF ALL THREE (write-last is load-bearing — see the class
        // comment's key-order proof). "mixerPanLaw" is a plain scalar with no doc of its
        // own to go stale in the stash, but it goes last too, for the same "the live value always
        // wins" reasoning.
        rootObj->setProperty(kTimelineKey, timeline.toVar());
        rootObj->setProperty(kMacrosKey, macros.toVar());
        rootObj->setProperty(kMidiRemoteKey, midiRemote.toVar());
        rootObj->setProperty(kMixerPanLawKey, mixerPanLawToString(panLaw));
        // Written only when the caller has a view document; the live one is authoritative over any stash.
        if (mixerView != nullptr)
            rootObj->setProperty(kMixerViewKey, mixerView->toVar());
        if (transport != nullptr)
            rootObj->setProperty(kTransportKey, transport->toVar());
        if (view != nullptr)
            rootObj->setProperty(kViewKey, view->toVar());
        if (knowledge != nullptr)
            rootObj->setProperty(kKnowledgeKey, knowledge->toVar());
    }

    return json;
}

ProjectLoadResult ProjectBundle::save(const juce::File& bundleDir, juce::AudioProcessorGraph& graph,
                                      const TimelineDoc& timeline, PatchDocument& patchDocument, const MacroSet& macros,
                                      const MidiRemoteProjectDoc& midiRemote, MixerPanLaw panLaw,
                                      const MixerViewDoc* mixerView, const TransportDoc* transport, const ViewDoc* view,
                                      const KnowledgeProjectDoc* knowledge) {
    if (!bundleDir.exists() && !bundleDir.createDirectory())
        return {false, "io: could not create bundle directory \"" + bundleDir.getFullPathName() + "\"."};

    auto audioDir = bundleDir.getChildFile(kAudioSubdirName);
    if (!audioDir.exists() && !audioDir.createDirectory())
        return {false, "io: could not create \"" + audioDir.getFullPathName() + "\"."};

    auto peaksDir = bundleDir.getChildFile(kPeaksSubdirName);
    if (!peaksDir.exists() && !peaksDir.createDirectory())
        return {false, "io: could not create \"" + peaksDir.getFullPathName() + "\"."};

    auto json = buildProjectJson(bundleDir, graph, timeline, patchDocument, macros, midiRemote, panLaw, mixerView,
                                 transport, view, knowledge);
    if (json.getDynamicObject() == nullptr)
        return {false, "io: graphToJSON did not produce a JSON object."};

    auto projectFile = bundleDir.getChildFile(kProjectFileName);
    if (!writeTextSafely(projectFile, juce::JSON::toString(json)))
        return {false, "io: could not write \"" + projectFile.getFullPathName() + "\"."};

    return {true, {}};
}

void ProjectBundle::rotateAutosaveBackups(const juce::File& bundleDir, int maxBackups) {
    if (maxBackups <= 0)
        return;

    auto autosaveFile = bundleDir.getChildFile(kAutosaveFileName);
    if (!autosaveFile.existsAsFile())
        return; // nothing to rotate yet - this is the first autosave for this bundle.

    // Evict the oldest backup first so the shift loop below never collides with a file it's about
    // to move into.
    auto oldestFile = bundleDir.getChildFile("autosave-" + juce::String(maxBackups) + ".json");
    if (oldestFile.existsAsFile())
        oldestFile.deleteFile();

    for (int k = maxBackups - 1; k >= 1; --k) {
        auto from = bundleDir.getChildFile("autosave-" + juce::String(k) + ".json");
        if (!from.existsAsFile())
            continue;
        auto to = bundleDir.getChildFile("autosave-" + juce::String(k + 1) + ".json");
        from.moveFileTo(to);
    }

    autosaveFile.moveFileTo(bundleDir.getChildFile("autosave-1.json"));
}

ProjectLoadResult ProjectBundle::saveAutosave(const juce::File& bundleDir, juce::AudioProcessorGraph& graph,
                                              const TimelineDoc& timeline, PatchDocument& patchDocument,
                                              const MacroSet& macros, int maxBackups,
                                              const MidiRemoteProjectDoc& midiRemote, MixerPanLaw panLaw,
                                              const MixerViewDoc* mixerView, const TransportDoc* transport,
                                              const ViewDoc* view, const KnowledgeProjectDoc* knowledge) {
    // No Audio/Peaks directory creation, and no touching project.json — an autosave is a sidecar
    // only. bundleDir itself must already exist (a project with no bundle yet has nowhere to put
    // the sidecar; MainComponent's autosave gate requires ProjectBundle::isBundle(currentBundleDir_)
    // before ever calling this, so that case never reaches here).
    if (!bundleDir.isDirectory())
        return {false, "io: \"" + bundleDir.getFullPathName() + "\" is not a bundle directory."};

    auto json = buildProjectJson(bundleDir, graph, timeline, patchDocument, macros, midiRemote, panLaw, mixerView,
                                 transport, view, knowledge);
    if (json.getDynamicObject() == nullptr)
        return {false, "io: graphToJSON did not produce a JSON object."};

    // The PREVIOUS sidecar moves into the numbered history only once the new one is complete on disk, so a failed
    // autosave leaves the last good one where recovery looks for it.
    auto autosaveFile = bundleDir.getChildFile(kAutosaveFileName);
    const bool rotates = maxBackups > 0 && autosaveFile.existsAsFile();
    if (!writeTextSafely(autosaveFile, juce::JSON::toString(json),
                         [&] { rotateAutosaveBackups(bundleDir, maxBackups); })) {
        if (rotates && !autosaveFile.existsAsFile())
            bundleDir.getChildFile("autosave-1.json").moveFileTo(autosaveFile);
        return {false, "io: could not write \"" + autosaveFile.getFullPathName() + "\"."};
    }

    return {true, {}};
}

bool ProjectBundle::hasAutosave(const juce::File& bundleDir) {
    return bundleDir.getChildFile(kAutosaveFileName).existsAsFile();
}

ProjectLoadResult ProjectBundle::loadAutosave(const juce::File& bundleDir, juce::AudioProcessorGraph& graph,
                                              TimelineDoc& timeline, PatchDocument& patchDocument, MacroSet& macros,
                                              MidiRemoteProjectDoc& midiRemote, MixerPanLaw* outPanLaw,
                                              MixerViewDoc* outMixerView, TransportDoc* outTransport, ViewDoc* outView,
                                              KnowledgeProjectDoc* outKnowledge) {
    return loadFromFile(bundleDir.getChildFile(kAutosaveFileName), graph, timeline, patchDocument, macros, midiRemote,
                        outPanLaw, outMixerView, outTransport, outView, outKnowledge);
}

void ProjectBundle::discardAutosave(const juce::File& bundleDir) {
    auto autosaveFile = bundleDir.getChildFile(kAutosaveFileName);
    if (autosaveFile.existsAsFile())
        autosaveFile.deleteFile();
}

ProjectLoadResult ProjectBundle::load(const juce::File& bundleDir, juce::AudioProcessorGraph& graph,
                                      TimelineDoc& timeline, PatchDocument& patchDocument, MacroSet& macros,
                                      MidiRemoteProjectDoc& midiRemote, MixerPanLaw* outPanLaw,
                                      MixerViewDoc* outMixerView, TransportDoc* outTransport, ViewDoc* outView,
                                      KnowledgeProjectDoc* outKnowledge) {
    return loadFromFile(bundleDir.getChildFile(kProjectFileName), graph, timeline, patchDocument, macros, midiRemote,
                        outPanLaw, outMixerView, outTransport, outView, outKnowledge);
}

ProjectLoadResult ProjectBundle::loadFromFile(const juce::File& projectFile, juce::AudioProcessorGraph& graph,
                                              TimelineDoc& timeline, PatchDocument& patchDocument, MacroSet& macros,
                                              MidiRemoteProjectDoc& midiRemote, MixerPanLaw* outPanLaw,
                                              MixerViewDoc* outMixerView, TransportDoc* outTransport, ViewDoc* outView,
                                              KnowledgeProjectDoc* outKnowledge) {
    if (!projectFile.existsAsFile())
        return {false, "io: \"" + projectFile.getFullPathName() + "\" does not exist."};

    auto json = juce::JSON::parse(projectFile);
    auto* rootObj = json.getDynamicObject();
    if (!json.isObject() || rootObj == nullptr)
        return {false, "parse: \"" + projectFile.getFullPathName() + "\" is not a JSON object."};

    // Detach "timeline" from the root BEFORE the untrusted gate below. validatePatch(trusted=false)
    // refuses a patch carrying a "timeline" key outright (PatchValidationError::TimelineNotAllowed)
    // — that check exists to stop provider-authored output from smuggling timeline/automation data
    // in. A .agsproj's "timeline" is this format's own dialect, not provider output, so it is pulled
    // out first and validated on its own terms below rather than tripping a check meant for a
    // different threat.
    const bool hasTimelineKey = rootObj->hasProperty(kTimelineKey);
    juce::var detachedTimelineVar;
    if (hasTimelineKey) {
        detachedTimelineVar = rootObj->getProperty(kTimelineKey);
        rootObj->removeProperty(kTimelineKey);
    }

    // "macros" gets the identical treatment, for the identical reason: validatePatch
    // refuses any patch carrying it, and a .agsproj's "macros" is this format's own dialect, not
    // provider output.
    const bool hasMacrosKey = rootObj->hasProperty(kMacrosKey);
    juce::var detachedMacrosVar;
    if (hasMacrosKey) {
        detachedMacrosVar = rootObj->getProperty(kMacrosKey);
        rootObj->removeProperty(kMacrosKey);
    }

    // "midiRemote" gets the identical treatment, for the identical reason: validatePatch
    // refuses any patch carrying it, and a .agsproj's "midiRemote" is this format's own dialect,
    // not provider output (docs/control/midi-remote.md#persistence-and-the-trust-boundary).
    const bool hasMidiRemoteKey = rootObj->hasProperty(kMidiRemoteKey);
    juce::var detachedMidiRemoteVar;
    if (hasMidiRemoteKey) {
        detachedMidiRemoteVar = rootObj->getProperty(kMidiRemoteKey);
        rootObj->removeProperty(kMidiRemoteKey);
    }
    // "mixerPanLaw" is a plain scalar with no doc of its own, so it needs no local-var
    // validation step like the three above — just detach it (same untrusted-gate reasoning) and
    // read it straight into `outPanLaw` once the rest has all passed. An unrecognised string reads
    // as Balance via mixerPanLawFromString rather than rejecting the whole file, deliberately more
    // forgiving than the other three keys since a garbled scalar can never corrupt the graph.
    const bool hasMixerPanLawKey = rootObj->hasProperty(kMixerPanLawKey);
    juce::String mixerPanLawText;
    if (hasMixerPanLawKey) {
        mixerPanLawText = rootObj->getProperty(kMixerPanLawKey).toString();
        rootObj->removeProperty(kMixerPanLawKey);
    }
    // "mixerView" is detached for the same reason and validated into a LOCAL doc below, but a malformed
    // one reads as empty rather than rejecting the file: it only says which columns are pinned or hidden.
    const bool hasMixerViewKey = rootObj->hasProperty(kMixerViewKey);
    juce::var detachedMixerViewVar;
    if (hasMixerViewKey) {
        detachedMixerViewVar = rootObj->getProperty(kMixerViewKey);
        rootObj->removeProperty(kMixerViewKey);
    }
    // "transport" is detached for the same reason; unlike mixerView a malformed one rejects the file (below).
    const bool hasTransportKey = rootObj->hasProperty(kTransportKey);
    juce::var detachedTransportVar;
    if (hasTransportKey) {
        detachedTransportVar = rootObj->getProperty(kTransportKey);
        rootObj->removeProperty(kTransportKey);
    }
    // "view" is detached for the same reason and rejects the file when malformed, like "transport" (below).
    const bool hasViewKey = rootObj->hasProperty(kViewKey);
    juce::var detachedViewVar;
    if (hasViewKey) {
        detachedViewVar = rootObj->getProperty(kViewKey);
        rootObj->removeProperty(kViewKey);
    }
    const juce::var detachedKnowledgeVar = detachKnowledge(*rootObj); // applied below once the rest has passed
    // From here on `json`/`rootObj` is "the patch" — timeline-, macros-, midiRemote-, mixerPanLaw-,
    // mixerView-, transport- and view-stripped.

    // Bundle-relative module file refs become absolute paths in this bundle before anything reads
    // them; a ref that escapes the bundle is dropped here (see ModuleFileRefs::resolveOnLoad).
    ModuleFileRefs::resolveOnLoad(json, projectFile.getParentDirectory());

    // Step 1: the untrusted gate. project.json is a file on disk, hand-editable exactly like a
    // preset or a snippet — a malformed patch is rejected whole, never partially applied.
    // allowInternalModuleTypes: a bundle we wrote contains internal nodes by construction (an
    // Attenuverter per mod routing, a Track In per timeline track), and this gate is about
    // structural tampering, not about who was allowed to author the patch.
    auto validation = AIStateMapper::validatePatch(json, graph, /*clearExisting=*/true, /*trusted=*/false,
                                                   /*allowInternalModuleTypes=*/true);
    if (!validation.ok)
        return {false, "patch validation failed: " + validation.message};

    // Step 2: validate the timeline into a LOCAL doc — nothing has been touched yet. A missing key
    // is not an error (a plain patch being opened/upgraded into a bundle starts with an empty
    // timeline); a present-but-malformed one is rejected whole, same as the patch above.
    TimelineDoc localTimeline;
    if (hasTimelineKey && !localTimeline.fromVar(detachedTimelineVar))
        return {false,
                "timeline validation failed: malformed \"timeline\" in \"" + projectFile.getFullPathName() + "\"."};

    // Step 2b: validate "macros" into a LOCAL MacroSet, same all-or-nothing rule.
    MacroSet localMacros;
    if (hasMacrosKey && !localMacros.fromVar(detachedMacrosVar))
        return {false, "macros validation failed: malformed \"macros\" in \"" + projectFile.getFullPathName() + "\"."};

    // Step 2c: validate "midiRemote" into a LOCAL MidiRemoteProjectDoc, same all-or-nothing rule.
    // Deliberately NO reconcile-against-graph-nodes pass here — that is RemoteEngine's runtime
    // job, not this load path's.
    MidiRemoteProjectDoc localMidiRemote;
    if (hasMidiRemoteKey && !localMidiRemote.fromVar(detachedMidiRemoteVar))
        return {false,
                "midiRemote validation failed: malformed \"midiRemote\" in \"" + projectFile.getFullPathName() + "\"."};

    // Step 2d: "transport" into a LOCAL doc, same all-or-nothing rule as the timeline.
    TransportDoc localTransport;
    if (hasTransportKey && !localTransport.fromVar(detachedTransportVar))
        return {false,
                "transport validation failed: malformed \"transport\" in \"" + projectFile.getFullPathName() + "\"."};

    // Step 2e: "view" into a LOCAL doc, same all-or-nothing rule.
    ViewDoc localView;
    if (hasViewKey && !localView.fromVar(detachedViewVar))
        return {false, "view validation failed: malformed \"view\" in \"" + projectFile.getFullPathName() + "\"."};

    // All validations passed — only now does anything mutate.
    if (!AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/true))
        return {false, "io: applyJSONToGraph rejected a patch that had already passed validation."};

    // The timeline-, macros- and midiRemote-stripped root, so none of the three keys is ever
    // double-stored in the stash.
    patchDocument.loadFromVar(json);

    // Move the pre-validated timeline state into the live doc. fromVar is all-or-nothing and this
    // exact var was already proven valid against `localTimeline` above, so this cannot fail.
    if (hasTimelineKey)
        timeline.fromVar(detachedTimelineVar);
    else
        timeline.clear();

    // Same move for macros — `localMacros` was already proven valid above, so this cannot fail.
    macros = hasMacrosKey ? std::move(localMacros) : MacroSet();

    // Same move for midiRemote — `localMidiRemote` was already proven valid above, so this
    // cannot fail. No reconcile pass follows (see the step-2c comment above).
    midiRemote = hasMidiRemoteKey ? std::move(localMidiRemote) : MidiRemoteProjectDoc();

    // A track's bindingUuid or a lane's nodeUuid that no longer resolves to any live node's
    // "uuid" is retained and flagged `orphaned`, never deleted.
    TimelineReconciler::reconcile(timeline, graph);

    // A macro member uuid that doesn't resolve to any live node is dropped outright (macros are
    // pure presentation, unlike a timeline binding — there's no "orphaned but visible" state
    // worth keeping); a macro left with none is dissolved.
    {
        std::vector<juce::String> aliveUuids;
        for (auto* node : graph.getNodes()) {
            const juce::String uuid = node->properties["uuid"].toString();
            if (uuid.isNotEmpty())
                aliveUuids.push_back(uuid);
        }
        macros.retainOnly(aliveUuids);
    }
    // A port module no macro lists (an older save can hold one) goes back to the one macro its cables meet.
    adoptStrayMacroPorts(graph, macros);
    syncMacroSnapshots(graph, macros); // a macro that lost a module, or a hidden node its macro

    if (outMixerView != nullptr) {
        MixerViewDoc localView;
        if (!hasMixerViewKey || !localView.fromVar(detachedMixerViewVar))
            localView = MixerViewDoc();
        std::vector<juce::String> alive;
        for (auto* node : graph.getNodes()) {
            const juce::String uuid = node->properties["uuid"].toString();
            if (uuid.isNotEmpty())
                alive.push_back(uuid);
        }
        localView.retainOnly(alive);
        *outMixerView = std::move(localView);
    }

    if (outKnowledge != nullptr)
        *outKnowledge = readKnowledge(detachedKnowledgeVar);

    if (outTransport != nullptr)
        *outTransport = localTransport;
    // Only written when the file has a view, so a caller that seeds `*outView` with the current view keeps it
    // for a project that never saved one.
    moveOntoCanvas(graph, macros);
    if (outView != nullptr && hasViewKey)
        *outView = localView;

    if (outPanLaw != nullptr)
        *outPanLaw = hasMixerPanLawKey ? mixerPanLawFromString(mixerPanLawText) : MixerPanLaw::Balance;

    return {true, {}};
}

juce::File ProjectBundle::getDefaultProjectsDirectory() {
    // An automation launch keeps even this folder under its own settings directory.
    juce::File folder = synth::automationUserFolders()
                            ? synth::userSettingsRootDirectory().getChildFile(branding::kProjectsFolderName)
                            : juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                                  .getChildFile(branding::kProjectsFolderName);

    if (!folder.exists())
        folder.createDirectory();

    return folder;
}

} // namespace synth
