#pragma once

// Private to the MainComponent.cpp / MainComponent*.cpp translation units (split of the
// former single MainComponent.cpp). Holds the handful of file-local anonymous-namespace helpers
// that are used by more than one of those units — everything used by only one unit stays in that
// unit's own anonymous namespace instead. Not part of the public API: nothing outside the
// MainComponent units should include this header. Assumes MainComponent.h is included first (for
// the JUCE module headers these declarations depend on).

#include "Modules/ModuleBase.h"
#include "ProjectBundle.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include <map>

class GraphEditor;
// Bulk duplicate (MainComponentTrackDuplicate.cpp): builds the cards of every copied node once, then glides each out
// of its original. `copies` maps an original's node uid to its copy.
void showDuplicatedTrackCards(GraphEditor& editor, const std::map<int, juce::AudioProcessorGraph::NodeID>& copies);

namespace detail {

// A clip's assetRef always names the .wav asset — chooseTakeFiles() is what establishes the
// pairing with its .agpk peaks sidecar: same stem, and either a sibling "Peaks/" directory (a saved
// bundle: "Audio/take-n.wav" <-> "Peaks/take-n.agpk") or the SAME "Recordings/" directory (an
// unsaved project, where chooseTakeFiles points audioDir and peaksDir at the same root). Returns
// the peaks SIDECAR'S ref, in the same bundle/root-relative form the streamer's own
// resolveAssetRef() understands — so that one function stays the single place a ref becomes a
// juce::File, for both the audio and the peaks half. Empty in, empty out. Used by
// MainComponentSetupTimeline.cpp (wireTimelineClipLaneCallbacks).
inline juce::String peaksRefForAssetRef(const juce::String& assetRef) {
    if (assetRef.isEmpty())
        return {};

    juce::String ref = assetRef;
    const juce::String audioPrefix = juce::String(synth::ProjectBundle::kAudioSubdirName) + "/";
    if (ref.startsWith(audioPrefix))
        ref = juce::String(synth::ProjectBundle::kPeaksSubdirName) + "/" + ref.substring(audioPrefix.length());

    return ref.upToLastOccurrenceOf(".", false, false) + ".agpk";
}

// Where an UNSAVED project's takes go, under <app data>/<settings folder>. Also the reserved
// prefix such a take's clip assetRef carries — see chooseTakeFiles and ProjectBundle's asset
// policy. Used by both MainComponentFileIO.cpp (saveToFile) and MainComponentTimeline.cpp
// (chooseTakeFiles, promptRelinkClipAsset, relinkClipAsset, importAudioFileToClip).
inline constexpr const char* kRecordingsFolderName = "Recordings";
// Floor on a committed audio clip's length, so a take stopped the instant it started still produces a clip the
// model accepts (addClip requires a strictly positive length). Same value and reasoning as
// synth::MidiRecorder::kMinNoteLengthBeats.
inline constexpr double kMinAudioClipLengthBeats = 1.0 / 32.0;

// The add-track flow's auto-wire target set: MIDI-DRIVEN INSTRUMENTS only.
//
// juce::AudioProcessor::acceptsMidi() cannot be the rule — ModuleBase overrides it to `true` for
// EVERY module in this app, so it would match a Reverb. The module type is the rule instead, and
// the set is isMidiInstrumentType(), the same predicate the AI auto-wire uses (it adds the ADSR
// and LFO modulators by name).
//
// MIDI *sources* are deliberately excluded: Track In itself, External MIDI and MIDI Keyboard
// generate notes, so wiring a new Track In into one of them is never what the user meant. Used by
// both MainComponentTimeline.cpp (createTrackInNode) and MainComponentTrackHeaderHost.cpp
// (getMidiDestinationOptions).
inline bool isMidiInstrumentNode(juce::AudioProcessor* processor) {
    auto* module = dynamic_cast<ModuleBase*>(processor);
    if (module == nullptr)
        return false;

    return isMidiInstrumentType(module->getModuleType());
}

// Subdirectories a saved bundle gets its exports/patch-only snapshots written into by default.
// Deliberately NOT reserved names on ProjectBundle: unlike Audio/Peaks they carry no
// asset-integrity contract and AssetManager::cleanUnusedAssets never looks past Audio/, so nesting
// them inside the bundle is safe - they are just a destination choice, not part of the bundle's
// asset policy.
inline constexpr const char* kExportsFolderName = "Exports";
// The folder a "Export Audio..." dialog starts in: <bundle>/<subFolderName>
// when a real bundle is open (created on demand), otherwise the same Music/AgentSynth root every
// other save/open dialog defaults to.
inline juce::File resolveExportSubdirectory(const juce::File& currentBundleDir, const char* subFolderName) {
    if (currentBundleDir != juce::File() && synth::ProjectBundle::isBundle(currentBundleDir)) {
        auto dir = currentBundleDir.getChildFile(subFolderName);
        dir.createDirectory();
        return dir;
    }
    return synth::ProjectBundle::getDefaultProjectsDirectory();
}

// A node's uuid, or a synthetic key from its graph id when it has none: macro port nodes are plain graph
// nodes and the track-ownership walk must pass through them whether or not they carry a uuid. The key the
// ownership maps (LaneHomeModel) are built with, so anything asking "who owns this node" must use it too.
inline juce::String ownershipKey(const juce::AudioProcessorGraph::Node& node) {
    const juce::String uuid = node.properties["uuid"].toString();
    return uuid.isNotEmpty() ? uuid : "node#" + juce::String(static_cast<int>(node.nodeID.uid));
}

// True when a lane made now should wait out of sight until it can be seen growing: the app is on screen and motion
// is on. The panel releases it (showLaneWhenSettled).
inline bool canHoldNewLane(const juce::Component& app) {
    return synth::ui::FadeVisibility::canAnimateIn(&app) && !synth::ui::prefersReducedMotion();
}

// Scrolls a lane's row into view once the Timeline has its settled size: a dock opened just now is still sliding, and
// the scroll aims at the view's height; a tab switch is waited out too. A dock closed again before the slide lands
// leaves nothing to scroll. `owner` guards the captured references.
template <class Slide, class Dock, class Panel>
void showLaneWhenSettled(Slide& slide, Dock& dock, Panel& panel, const bool& dockVisible, synth::LaneId lane,
                         juce::Component& owner) {
    slide.whenSettled([safe = juce::Component::SafePointer<juce::Component>(&owner), &dock, &panel, &dockVisible, lane,
                       sliding = slide.isMoving()] {
        if (safe == nullptr)
            return;
        // A Timeline tab switched to just now is still fading in.
        dock.whenTimelineShown([&panel, &dockVisible, lane, sliding] {
            if (!sliding || dockVisible)
                panel.showAutomationLane(lane);
            else
                panel.getAutomationLanes().revealLane(lane);
        });
    });
}

} // namespace detail
