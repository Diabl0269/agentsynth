#include "MainComponentAISelection.h"
#include "AI/PartNames.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Assistant/AIChatComponent/AIChatTitleBar.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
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
    return notesPart(roll.getSelectedNoteCount(), name);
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

juce::String focusedControlLabel() {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (const auto card = synth::ui::asksynthy::cardControlLabel(focused); card.isNotEmpty())
        return card;
    return synth::ui::asksynthy::mixerControlLabel(focused);
}
