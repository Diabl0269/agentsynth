#include "MainComponentAISelection.h"
#include "AI/PartNames.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "Music/NoteNames.h"
#include "PresetManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "SoundBrowser/SoundIndex.h"
#include "SoundBrowser/SoundLists.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatTitleBar.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineSectionStrip/SelectedSections.h"
#include <set>

// Concern: reading the project's selection for the AI panel's chips (docs/ai/chat-component.md#selection-as-context).
// Only reads; the words are SelectionContext.h's, so they are tested without an app.

std::vector<std::pair<juce::uint32, juce::String>> cardNamesOf(GraphEditor& graph) {
    // Every card's title in graph order, so two cards that read alike are numbered the way the edit-plan rows number
    // them ("Bass 1", "Bass 2"); a card whose title is its own keeps it.
    auto& nodes = graph.getAudioEngine().getGraph();
    std::vector<std::pair<juce::String, juce::String>> all;
    std::set<juce::String> wanted;
    for (auto* node : nodes.getNodes()) {
        all.emplace_back(juce::String((int)node->nodeID.uid), synth::moduleTitle(*node));
        wanted.insert(all.back().first);
    }
    const auto numbered = synth::partnames::numbered(all, wanted);
    std::vector<std::pair<juce::uint32, juce::String>> names;
    for (auto* node : nodes.getNodes()) {
        const auto found = numbered.find(juce::String((int)node->nodeID.uid));
        names.emplace_back(node->nodeID.uid, found != numbered.end() ? found->second : synth::moduleTitle(*node));
    }
    return names;
}

namespace {
using namespace synth::selectionctx;

juce::StringArray cardNames(GraphEditor& graph) {
    const auto selected = graph.getSelectedNodes();
    if (selected.empty())
        return {};
    const auto all = cardNamesOf(graph);
    juce::StringArray names;
    for (const auto id : selected)
        for (const auto& [uid, name] : all)
            if (uid == id.uid) {
                names.add(name);
                break;
            }
    return names;
}

juce::String trackName(const synth::TimelineDoc& doc, synth::TrackId id) {
    const auto* track = doc.getTrack(id);
    return track != nullptr ? track->name : juce::String();
}

std::optional<Part> clipsOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc,
                            double beatsPerBar) {
    std::vector<ClipRef> clips;
    for (const auto id : timeline.getClipSelection().getSelected())
        if (const auto* clip = doc.getClip(id)) {
            const auto* track = doc.getTrackForClip(id);
            clips.push_back({clip->name, track != nullptr ? track->name : juce::String(),
                             barSpan(clip->startBeat, clip->startBeat + clip->lengthBeats, beatsPerBar)});
        }
    return clipsPart(clips);
}

std::optional<Part> barsOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc,
                           double beatsPerBar) {
    const auto span = timeline.getClipLaneArea().getRangeSpan();
    if (!span || span->endBeat <= span->startBeat)
        return std::nullopt;
    juce::StringArray tracks;
    for (const auto id : span->tracks)
        tracks.add(trackName(doc, id));
    return barsPart(barSpan(span->startBeat, span->endBeat, beatsPerBar), tracks);
}

std::optional<Part> notesOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc) {
    auto& roll = timeline.getPianoRoll();
    if (!roll.isOpen() || roll.getSelectedNoteCount() <= 0)
        return std::nullopt;
    const auto* clip = doc.getClip(roll.getClipId());
    juce::String name = clip != nullptr ? clip->name : juce::String();
    if (name.isEmpty())
        name = trackName(doc, [&] {
            const auto* track = doc.getTrackForClip(roll.getClipId());
            return track != nullptr ? track->id : synth::TrackId();
        }());
    const auto only = roll.getFocusedNote(); // the one selected note; invalid when there are several
    const auto* note = only.isValid() ? doc.getNote(only) : nullptr;
    return note == nullptr ? notesPart(roll.getSelectedNoteCount(), name)
                           : notesPart(1, name, synth::noteNameWithOctave(note->pitch), juce::String(only.value));
}

// The points selected in each automation lane that shows its curve, and where they lie.
std::optional<Part> pointsOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc,
                             double beatsPerBar) {
    juce::StringArray each;
    for (const auto& track : doc.getTracks())
        for (const auto& lane : track.lanes) {
            const auto* editor = timeline.getAutomationLanes().editorFor(lane.id);
            const auto beats = editor != nullptr ? editor->getPointSelection().getSelected() : std::vector<double>();
            if (!beats.empty())
                each.add(pointsText((int)beats.size(), timeline.getAutomationLanes().laneName(lane.id),
                                    {barOf(beats.front(), beatsPerBar), barOf(beats.back(), beatsPerBar)}));
        }
    return automationPart(each);
}

std::optional<Part> sectionsOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc,
                               double beatsPerBar) {
    std::vector<ClipRef> sections;
    for (const auto id : synth::ui::selectedSections(timeline.getSectionStrip()))
        if (const auto* placement = doc.getPlacement(id))
            if (const auto* section = doc.getSection(placement->section))
                sections.push_back(
                    {section->name,
                     {},
                     barSpan(placement->startBeat, placement->startBeat + section->lengthBeats, beatsPerBar)});
    return sectionsPart(sections);
}
} // namespace

synth::selectionctx::Snapshot readAISelection(GraphEditor& graph, synth::ui::TimelinePanelComponent& timeline,
                                              const synth::TimelineDoc& doc, double beatsPerBar) {
    using namespace synth::selectionctx;
    Snapshot snapshot;
    add(snapshot, cardsPart(cardNames(graph)));
    const auto clips = clipsOf(timeline, doc, beatsPerBar);
    const auto bars = barsOf(timeline, doc, beatsPerBar);
    add(snapshot, clips);
    add(snapshot, bars);
    if (!clips && !bars) {
        juce::StringArray tracks;
        for (const auto id : timeline.selectedTracks())
            tracks.add(trackName(doc, id));
        add(snapshot, tracksPart(tracks));
    }
    add(snapshot, notesOf(timeline, doc));
    add(snapshot, pointsOf(timeline, doc, beatsPerBar));
    add(snapshot, sectionsOf(timeline, doc, beatsPerBar));
    return snapshot;
}

void wireAskSynthyMenu(synth::AIChatComponent& chat, const ShortcutManager& shortcuts,
                       std::function<void()> openPanel) {
    synth::ui::asksynthy::setHandler(
        [&chat, openPanel = std::move(openPanel)](const synth::ui::asksynthy::Request& request) {
            if (openPanel)
                openPanel();
            chat.askAboutSelection(request.pinned);
        });
    // Read when a menu is built, so a rebound key shows at once; drawn with the glyphs every other menu row uses.
    synth::ui::asksynthy::setKeyTextProvider([&shortcuts] {
        const auto key = shortcuts.getBinding(synth::AIChatTitleBar::kAskSelectionAction);
        return key.isValid() ? key.getTextDescriptionWithIcons() : juce::String();
    });
}

void toggleAISelectionContext(synth::AIChatComponent& chat, const juce::String& control, bool panelWasOpen) {
    chat.selectionChips().toggle(synth::selectionctx::pinnedPart(control), panelWasOpen);
}

juce::String focusedControlLabel() {
    return synth::ui::asksynthy::controlLabelAt(juce::Component::getCurrentlyFocusedComponent());
}

// Concern: what the AI panel's + menu can offer from the app (docs/ai/chat-component.md#selection-as-context): the
// presets, the favourite sounds and the sound search. Only reads; the words are the chips' own.

namespace {
using synth::AIChatComponent;
using Sources = AIChatComponent::SelectionChips::ContextSources;
using Sidebar = std::function<synth::ui::LibrarySidebarViews*()>;
namespace sb = synth::soundbrowser;

constexpr int kMaxModules = 8;

// "modules: Oscillator, Filter, Reverb": the distinct cards of a preset in patch order, without the audio jacks.
juce::String modulesOf(int index) {
    const auto json = juce::JSON::parse(synth::PresetManager::getPresetJSON(index));
    juce::StringArray names;
    if (const auto* nodes = json.getProperty("nodes", {}).getArray())
        for (const auto& node : *nodes) {
            const auto type = node.getProperty("type", {}).toString();
            if (type.isNotEmpty() && type != "Audio Input" && type != "Audio Output")
                names.addIfNotAlreadyThere(type);
        }
    if (names.isEmpty())
        return {};
    names.removeRange(kMaxModules, names.size());
    return "modules: " + names.joinIntoString(", ");
}

juce::String kindWord(sb::SoundKind kind) {
    return kind == sb::SoundKind::Loop ? "loop" : kind == sb::SoundKind::Instrument ? "instrument" : "one-shot";
}

AIChatComponent::SelectionChips::SoundChoice choiceOf(const sb::SoundEntry& entry) {
    juce::StringArray facts{kindWord(entry.kind)};
    if (entry.kind != sb::SoundKind::Instrument && entry.lengthSeconds > 0.0)
        facts.add(juce::String(entry.lengthSeconds, 1) + " s");
    facts.addArray(entry.tags);
    return {juce::File(entry.path).getFileName(), facts.joinIntoString(", ")};
}
} // namespace

void wireAIContextSources(AIChatComponent& chat, Sidebar sidebar, std::function<void()> openSoundBrowser) {
    Sources sources;
    sources.presets = [] {
        std::vector<AIChatComponent::SelectionChips::PresetChoice> out;
        const auto list = synth::PresetManager::getPresetList();
        for (int i = 0; i < list.size(); ++i)
            out.push_back({list[i].name, list[i].category, modulesOf(i)});
        return out;
    };
    sources.favouriteSounds = [sidebar] {
        std::vector<AIChatComponent::SelectionChips::SoundChoice> out;
        if (auto* views = sidebar())
            for (const auto& path : views->getLists().favourites())
                if (const auto entry = views->getIndex().find(path))
                    out.push_back(choiceOf(*entry));
        return out;
    };
    sources.searchSounds = [sidebar](const juce::String& query, int limit) {
        std::vector<AIChatComponent::SelectionChips::SoundChoice> out;
        if (auto* views = sidebar())
            for (const auto& entry : views->getIndex().search(query)) {
                if ((int)out.size() >= limit)
                    break;
                out.push_back(choiceOf(entry));
            }
        return out;
    };
    sources.soundAt =
        [sidebar](const juce::String& path) -> std::optional<AIChatComponent::SelectionChips::SoundChoice> {
        if (auto* views = sidebar())
            if (const auto entry = views->getIndex().find(path))
                return choiceOf(*entry);
        return std::nullopt;
    };
    sources.openSoundBrowser = std::move(openSoundBrowser);
    chat.selectionChips().sources = std::move(sources);
}
