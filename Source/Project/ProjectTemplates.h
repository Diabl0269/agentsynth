#pragma once

// ProjectTemplates.h -- project templates: a saved starting point for new projects (docs/architecture/project-bundle.md
// "Project templates"). A template is an ordinary .agsproj bundle kept in the app's own ProjectTemplates folder, next
// to the track presets, so everything that reads a bundle reads a template. Headless and message-thread only.
#include "AI/KnowledgeProjectDoc.h"
#include "Mixer/MixerPanLaw.h"
#include "ProjectBundle.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>

namespace synth {

/** One saved template as a list shows it. */
struct TemplateInfo {
    juce::String name; ///< the file name without its extension
    juce::File dir;    ///< the bundle folder
    int trackCount = 0;
    double bpm = 0.0;      ///< 0 when the file does not say
    bool hasClips = false; ///< saved with "Keep clips"
};

/** Everything a template is cut from: the live project's parts, read and never written. */
struct TemplateSource {
    juce::AudioProcessorGraph& graph;
    const TimelineDoc& timeline;
    PatchDocument& patchDocument;
    const MacroSet& macros;
    const MidiRemoteProjectDoc& midiRemote;
    MixerPanLaw panLaw = MixerPanLaw::Balance;
    const MixerViewDoc* mixerView = nullptr;
    const TransportDoc* transport = nullptr;
    const ViewDoc* view = nullptr;
    const KnowledgeProjectDoc* knowledge = nullptr;
    /** The open project's bundle (audio clips resolve against its Audio/); empty for a project never saved. */
    juce::File sourceBundleDir;
    /** `<app data>/Recordings`, where the takes of a project never saved live. */
    juce::File recordingsRoot;
};

enum class TemplateSaveStatus { Ok, InvalidName, NameTaken, Failed };

struct TemplateSaveResult {
    TemplateSaveStatus status = TemplateSaveStatus::Failed;
    juce::String name;    ///< the name as stored (sanitised)
    juce::String message; ///< why it failed, in plain words
    bool ok() const noexcept { return status == TemplateSaveStatus::Ok; }
};

class ProjectTemplates {
public:
    /** `<app data>/ProjectTemplates`, created on demand, beside `TrackPresets`. */
    static constexpr const char* kFolderName = "ProjectTemplates";
    static juce::File getDefaultTemplatesDirectory();

    /** The name as it is stored: no path characters, no leading dots, trimmed, at most kMaxNameLength characters.
     *  Empty means the name is refused. */
    static constexpr int kMaxNameLength = 64;
    static juce::String sanitiseName(const juce::String& raw);

    /** `dir/<sanitised name>.agsproj`; an empty File when the name is refused. */
    static juce::File fileForName(const juce::File& dir, const juce::String& name);
    static bool exists(const juce::File& dir, const juce::String& name);

    /** Every readable template in `dir`, by name (case-insensitive). Anything that is not a bundle is skipped. */
    static juce::Array<TemplateInfo> list(const juce::File& dir);

    /** The timeline of a template: every track with its kind, name, colour, input and automation lanes, but no clips,
     *  take lanes, frozen audio, automation points, markers or sections (the song's own timed content), and nothing
     *  soloed or armed. With `keepClips` the clips, points, markers and sections stay. */
    static juce::var templateTimelineVar(const TimelineDoc& timeline, bool keepClips);

    /** Cuts a template named `rawName` from `source` into `dir`, whole or not at all: the bundle is built beside it and
     *  moved into place, so a failure leaves the old template (or none). `replace` allows overwriting a template of
     * that name; without it the call returns NameTaken. With `keepClips` the audio files the clips play are copied into
     *  the template's own Audio/ (never moved), so a template never points into another project. */
    static TemplateSaveResult save(const juce::File& dir, const juce::String& rawName, bool keepClips, bool replace,
                                   const TemplateSource& source);

    /** After a template has been loaded as a new project: points every audio clip at a copy under `recordingsRoot`
     *  (ref `Recordings/<name>`), so the untitled project plays them and its first save adopts them like a take. */
    static int stageClipAudio(TimelineDoc& timeline, const juce::File& templateDir, const juce::File& recordingsRoot);
};

} // namespace synth
