#include "MainComponentAISelection.h"
#include "AI/PartNames.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "Mixer/ChannelMacroLookup.h"
#include "Mixer/MixerModel/MixerModel.h"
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
#include "UI/MidiRemote/NodeParamMenu.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineSectionStrip/SelectedSections.h"
#include <algorithm>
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

juce::String trackName(const synth::TimelineDoc& doc, synth::TrackId id) {
    const auto* track = doc.getTrack(id);
    return track != nullptr ? track->name : juce::String();
}

// One thing of a part naming several, with the id it is pinned and told apart by.
Part itemOf(Kind kind, const juce::String& full, const juce::String& id) { return {kind, full, 0, {}, id}; }

std::optional<Part> withItems(std::optional<Part> part, std::vector<Part> items) {
    if (part)
        part->items = std::move(items);
    return part;
}

juce::String uuidOf(GraphEditor& graph, juce::uint32 uid) {
    const auto* node = graph.getAudioEngine().getGraph().getNodeForId(juce::AudioProcessorGraph::NodeID(uid));
    return node != nullptr ? node->properties["uuid"].toString() : juce::String();
}

std::optional<Part> cardsOf(GraphEditor& graph) {
    const auto selected = graph.getSelectedNodes();
    if (selected.empty())
        return std::nullopt;
    const auto all = cardNamesOf(graph);
    juce::StringArray names;
    std::vector<Part> items;
    for (const auto id : selected)
        for (const auto& [uid, name] : all)
            if (uid == id.uid) {
                names.add(name);
                const auto uuid = uuidOf(graph, uid);
                items.push_back(
                    itemOf(Kind::cards, oneLine(name), cardKey(uuid.isNotEmpty() ? uuid : juce::String((int)uid))));
                break;
            }
    return withItems(cardsPart(names), std::move(items));
}

std::optional<Part> clipPartOf(const synth::TimelineDoc& doc, synth::ClipId id, double beatsPerBar) {
    const auto* clip = doc.getClip(id);
    if (clip == nullptr)
        return std::nullopt;
    const auto* track = doc.getTrackForClip(id);
    auto part = clipsPart({{clip->name, track != nullptr ? track->name : juce::String(),
                            barSpan(clip->startBeat, clip->startBeat + clip->lengthBeats, beatsPerBar)}});
    if (part)
        part->id = clipKey(id.value);
    return part;
}

std::optional<Part> clipsOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc,
                            double beatsPerBar) {
    std::vector<Part> items;
    juce::StringArray each;
    for (const auto id : timeline.getClipSelection().getSelected())
        if (const auto one = clipPartOf(doc, id, beatsPerBar)) {
            items.push_back(*one);
            each.add(one->full);
        }
    if (items.empty())
        return std::nullopt;
    Part part{Kind::clips, each.joinIntoString("; ")};
    part.items = std::move(items);
    return part;
}

std::optional<Part> tracksOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc) {
    juce::StringArray names;
    std::vector<Part> items;
    for (const auto id : timeline.selectedTracks()) {
        names.add(trackName(doc, id));
        if (const auto name = oneLine(trackName(doc, id)); name.isNotEmpty())
            items.push_back(itemOf(Kind::tracks, name, trackKey(id.value)));
    }
    return withItems(tracksPart(names), std::move(items));
}

// "bars:<first>:<last>:<track ids>", so a pinned range follows its tracks' names.
std::optional<Part> barsPartOf(const synth::TimelineDoc& doc, std::pair<int, int> bars, const juce::StringArray& ids) {
    juce::StringArray names, kept;
    for (const auto& id : ids)
        if (const auto* track = doc.getTrack(synth::TrackId{id.getLargeIntValue()})) {
            names.add(track->name);
            kept.add(id);
        }
    if (kept.isEmpty() && !ids.isEmpty())
        return std::nullopt;
    auto part = barsPart(bars, names);
    part->id = "bars:" + juce::String(bars.first) + ":" + juce::String(bars.second) + ":" + ids.joinIntoString(",");
    return part;
}

std::optional<Part> barsOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc,
                           double beatsPerBar) {
    const auto span = timeline.getClipLaneArea().getRangeSpan();
    if (!span || span->endBeat <= span->startBeat)
        return std::nullopt;
    juce::StringArray ids;
    for (const auto id : span->tracks)
        ids.add(juce::String(id.value));
    return barsPartOf(doc, barSpan(span->startBeat, span->endBeat, beatsPerBar), ids);
}

// "notes:<clip>:<note ids>": the notes of the pin that are still in the clip.
std::optional<Part> notesPartOf(const synth::TimelineDoc& doc, synth::ClipId clipId, const juce::StringArray& ids) {
    const auto* clip = doc.getClip(clipId);
    if (clip == nullptr)
        return std::nullopt;
    int count = 0;
    juce::String pitch; // said when it is the only one
    for (const auto& note : clip->notes)
        if (ids.contains(juce::String(note.id.value))) {
            ++count;
            pitch = synth::noteNameWithOctave(note.pitch);
        }
    juce::String name = clip->name;
    if (name.isEmpty())
        if (const auto* track = doc.getTrackForClip(clipId))
            name = track->name;
    const auto id = "notes:" + juce::String(clipId.value) + ":" + ids.joinIntoString(",");
    auto part = notesPart(count, name, pitch, id);
    if (part)
        part->id = id; // several notes too: a pin finds them again by it
    return part;
}

std::optional<Part> notesOf(synth::ui::TimelinePanelComponent& timeline, const synth::TimelineDoc& doc) {
    auto& roll = timeline.getPianoRoll();
    if (!roll.isOpen() || roll.getSelectedNoteCount() <= 0)
        return std::nullopt;
    juce::StringArray ids;
    for (const auto id : roll.getSelectedNoteIds())
        ids.add(juce::String(id.value));
    return notesPartOf(doc, roll.getClipId(), ids);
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
    add(snapshot, cardsOf(graph));
    const auto clips = clipsOf(timeline, doc, beatsPerBar);
    const auto bars = barsOf(timeline, doc, beatsPerBar);
    add(snapshot, clips);
    add(snapshot, bars);
    if (!clips && !bars)
        add(snapshot, tracksOf(timeline, doc));
    add(snapshot, notesOf(timeline, doc));
    add(snapshot, pointsOf(timeline, doc, beatsPerBar));
    add(snapshot, sectionsOf(timeline, doc, beatsPerBar));
    return snapshot;
}

namespace {
using namespace synth::selectionctx;

// The selected things of `kind`, one part each: what "Ask Synthy about this" pins. Read by kind, so a card selected
// beside the clicked clip is not pinned with it.
std::vector<Part> selectedOfKind(const AISelectionSources& from, Kind kind) {
    const auto part = kind == Kind::cards    ? cardsOf(from.graph)
                      : kind == Kind::clips  ? clipsOf(from.timeline, from.doc, from.barLength())
                      : kind == Kind::tracks ? tracksOf(from.timeline, from.doc)
                      : kind == Kind::bars   ? barsOf(from.timeline, from.doc, from.barLength())
                      : kind == Kind::notes  ? notesOf(from.timeline, from.doc)
                                             : std::nullopt;
    if (!part)
        return {};
    return part->items.empty() ? std::vector<Part>{*part} : part->items;
}

juce::AudioProcessorGraph::Node* cardNode(const AISelectionSources& from, const juce::String& id) {
    for (auto* node : from.graph.getAudioEngine().getGraph().getNodes())
        if (cardKey(node->properties["uuid"].toString()) == id || cardKey(juce::String((int)node->nodeID.uid)) == id)
            return node;
    return nullptr;
}

std::optional<Part> cardPinOf(const AISelectionSources& from, const juce::AudioProcessorGraph::Node& node,
                              const juce::String& id) {
    for (const auto& [uid, name] : cardNamesOf(from.graph))
        if (uid == node.nodeID.uid) {
            auto part = cardsPart({name});
            if (part)
                part->id = id;
            return part;
        }
    return std::nullopt;
}

// A knob or other control by its ControlRef::id() ("card:12:cutoff", "strip:7:volume"), worded as it is now.
std::optional<Part> controlPinOf(const AISelectionSources& from, const Part& pin) {
    auto& graph = from.graph.getAudioEngine().getGraph();
    const auto rest = pin.id.fromFirstOccurrenceOf(":", false, false);
    const juce::AudioProcessorGraph::NodeID node((juce::uint32)rest.getLargeIntValue());
    if (node.uid != 0 && graph.getNodeForId(node) == nullptr)
        return std::nullopt;
    const auto control = rest.fromFirstOccurrenceOf(":", false, false);
    auto name = synth::ui::midilearn::paramNameNow(from.graph, node, control);
    juce::String owner;
    if (pin.id.startsWith("strip:")) {
        owner = synth::mixerStripName(graph, from.doc, from.graph.getMacros(), node);
        if (name.isEmpty()) // a strip's control with no parameter goes by its id
            name = control == "solo" ? juce::String("Solo") : control;
        if (owner.isEmpty())
            name = {};
    } else {
        owner = synth::ui::midilearn::nodeOwnerName(from.graph, node);
    }
    auto now = pin;
    if (name.isNotEmpty())
        now.full = oneLine(synth::ui::asksynthy::controlLabel(name, owner));
    return now;
}

// A pin as the project words it now, by the id it was made with; none once what it names is gone.
std::optional<Part> resolvePin(const AISelectionSources& from, const Part& pin) {
    if (pin.kind == Kind::marker) {
        const auto* marker = from.doc.getMarker(synth::MarkerId{pin.id.getLargeIntValue()});
        return marker != nullptr ? markerPart(marker->text, barOf(marker->beat, from.barLength()), pin.id)
                                 : std::nullopt;
    }
    juce::StringArray bits;
    bits.addTokens(pin.id, ":", "");
    const auto head = bits[0];
    if (head == "node") {
        const auto* node = cardNode(from, pin.id);
        return node != nullptr ? cardPinOf(from, *node, pin.id) : std::nullopt;
    }
    if (head == "clip")
        return clipPartOf(from.doc, synth::ClipId{bits[1].getLargeIntValue()}, from.barLength());
    if (head == "track") {
        const auto* track = from.doc.getTrack(synth::TrackId{bits[1].getLargeIntValue()});
        if (track == nullptr)
            return std::nullopt;
        auto part = tracksPart({track->name});
        if (part)
            part->id = pin.id;
        return part;
    }
    juce::StringArray list;
    list.addTokens(bits[head == "bars" ? 3 : 2], ",", "");
    list.removeEmptyStrings();
    if (head == "bars")
        return barsPartOf(from.doc, {bits[1].getIntValue(), bits[2].getIntValue()}, list);
    if (head == "notes")
        return notesPartOf(from.doc, synth::ClipId{bits[1].getLargeIntValue()}, list);
    if (head == "card" || head == "strip")
        return controlPinOf(from, pin);
    return pin;
}

std::optional<Part> pinForLink(const AISelectionSources& from, synth::namelinks::PartKind kind, std::int64_t id) {
    using synth::namelinks::PartKind;
    if (kind == PartKind::clip)
        return clipPartOf(from.doc, synth::ClipId{id}, from.barLength());
    if (kind == PartKind::track)
        return resolvePin(from, itemOf(Kind::tracks, {}, trackKey(id)));
    const auto* node =
        from.graph.getAudioEngine().getGraph().getNodeForId(juce::AudioProcessorGraph::NodeID((juce::uint32)id));
    if (node == nullptr)
        return std::nullopt;
    const auto uuid = node->properties["uuid"].toString();
    return cardPinOf(from, *node, cardKey(uuid.isNotEmpty() ? uuid : juce::String((int)id)));
}

// The pointer on a pin's chip lights its card, track or clip as a name in a reply does.
void lightPin(const AISelectionSources& from, const Part& pin, bool on) {
    using synth::namelinks::PartKind;
    const auto light = synth::namelinks::hooks().light;
    const auto head = pin.id.upToFirstOccurrenceOf(":", false, false);
    if (light == nullptr)
        return;
    if (head == "clip" || head == "track")
        light({head == "clip" ? PartKind::clip : PartKind::track, pin.id.fromFirstOccurrenceOf(":", false, false),
               pin.full},
              on);
    else if (head == "node")
        if (const auto* node = cardNode(from, pin.id))
            light({PartKind::card, juce::String((int)node->nodeID.uid), pin.full}, on);
}
} // namespace

namespace {

// The track a "track:<id>" or "clip:<id>" pin is about; null for another kind of pin and for one that is gone.
const synth::Track* trackOfPin(const synth::TimelineDoc& doc, const juce::String& pinId) {
    const auto head = pinId.upToFirstOccurrenceOf(":", false, false);
    const auto id = pinId.fromFirstOccurrenceOf(":", false, false).getLargeIntValue();
    if (head == "track")
        return doc.getTrack(synth::TrackId{id});
    return head == "clip" ? doc.getTrackForClip(synth::ClipId{id}) : nullptr;
}

// What a track plays: the modules of its channel, or without one those its Track In is wired to.
void addNodesOfTrack(GraphEditor& graph, const synth::Track& track,
                     std::vector<juce::AudioProcessorGraph::NodeID>& nodes) {
    auto& audio = graph.getAudioEngine().getGraph();
    const auto& source = track.bindingUuid;
    if (source.isEmpty())
        return;
    if (const auto* macro = synth::nearestChannelMacro(audio, graph.getMacros(), source)) {
        const auto inside = graph.getMacros().descendantMembers(macro->id);
        for (const auto* node : audio.getNodes())
            if (inside.count(node->properties["uuid"].toString()) != 0)
                nodes.push_back(node->nodeID);
        return;
    }
    for (const auto& cable : audio.getConnections())
        if (const auto* from = audio.getNodeForId(cable.source.nodeID);
            from != nullptr && from->properties["uuid"].toString() == source &&
            std::find(nodes.begin(), nodes.end(), cable.destination.nodeID) == nodes.end())
            nodes.push_back(cable.destination.nodeID);
}

} // namespace

std::vector<juce::AudioProcessorGraph::NodeID> aiScopeNodes(GraphEditor& graph, synth::AIChatComponent& chat,
                                                            const synth::TimelineDoc& doc) {
    auto nodes = graph.getSelectedNodes();
    const auto sent = chat.selectionChips().sentIds();
    for (const auto& id : sent) {
        if (const auto* track = trackOfPin(doc, id))
            addNodesOfTrack(graph, *track, nodes);
        const auto head = id.upToFirstOccurrenceOf(":", false, false);
        const auto rest = id.fromFirstOccurrenceOf(":", false, false);
        for (auto* node : graph.getAudioEngine().getGraph().getNodes()) {
            const bool card = head == "node" && cardKey(node->properties["uuid"].toString()) == id;
            const bool control = (head == "card" || head == "strip") &&
                                 rest.upToFirstOccurrenceOf(":", false, false) == juce::String((int)node->nodeID.uid);
            if (card || control)
                nodes.push_back(node->nodeID);
        }
    }
    return nodes;
}

void wireAskSynthyMenu(synth::AIChatComponent& chat, const ShortcutManager& shortcuts, AISelectionSources from,
                       std::function<void()> openPanel) {
    auto& hooks = chat.selectionChips().pins.hooks;
    hooks.resolve = [from](const Part& pin) { return resolvePin(from, pin); };
    hooks.forLink = [from](synth::namelinks::PartKind kind, std::int64_t id) { return pinForLink(from, kind, id); };
    hooks.light = [from](const Part& pin, bool on) { lightPin(from, pin, on); };
    hooks.notify = from.notify;
    synth::ui::asksynthy::setHandler(
        [&chat, from, openPanel = std::move(openPanel)](const synth::ui::asksynthy::Request& request) {
            if (openPanel)
                openPanel();
            std::vector<Part> pins;
            if (request.selected)
                pins = selectedOfKind(from, *request.selected);
            if (request.control)
                pins.push_back(*request.control);
            chat.askAboutSelection(pins);
        });
    // A timeline clip dragged onto the chat's field is pinned there; the lane then leaves it where it was.
    synth::ui::asksynthy::setClipDragHandler([&chat, from](std::optional<juce::Point<int>> screen, bool release) {
        const bool over = chat.selectionChips().dragOverField(screen);
        if (over && release) {
            chat.selectionChips().dragOverField(std::nullopt);
            chat.askAboutSelection(selectedOfKind(from, Kind::clips)); // the dragged clips are the selection
        }
        return over;
    });
    // Read when a menu is built, so a rebound key shows at once; drawn with the glyphs every other menu row uses.
    synth::ui::asksynthy::setKeyTextProvider([&shortcuts] {
        const auto key = shortcuts.getBinding(synth::AIChatTitleBar::kAskSelectionAction);
        return key.isValid() ? key.getTextDescriptionWithIcons() : juce::String();
    });
}

void toggleAISelectionContext(synth::AIChatComponent& chat, const std::optional<Part>& control, bool panelWasOpen) {
    chat.selectionChips().toggle(control, panelWasOpen);
}

std::optional<Part> focusedControlPin() {
    const auto control = synth::ui::asksynthy::controlAt(juce::Component::getCurrentlyFocusedComponent());
    auto pin = pinnedPart(control ? control->label() : juce::String());
    if (pin)
        pin->id = control->id();
    return pin;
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
