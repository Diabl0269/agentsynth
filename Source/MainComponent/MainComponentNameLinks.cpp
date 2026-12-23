#include "MainComponentNameLinks.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponentAISelection.h"
#include "MainComponentPoint.h"
#include "Project/ViewDoc.h"
#include "TestMode/TestModeStateProvider.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Assistant/PartLitWash.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"

// Concern: what a name in a reply means in the app -- the parts it can name, how each is lit, selected and shown.
// Hover never moves a view; a click moves it only for a part that is off screen; a double click always centres.

namespace {
using synth::namelinks::PartKind;
using synth::namelinks::PartRef;

constexpr float kRevealZoom = 1.0f; // a shown card is at least this large

juce::String idOf(juce::int64 value) { return juce::String(value); }
juce::int64 numberOf(const PartRef& part) { return part.id.getLargeIntValue(); }

ModuleComponent* cardOf(GraphEditor& graph, juce::uint32 uid) {
    for (auto* module : graph.getModuleComponents())
        if (module != nullptr && module->getNodeId().uid == uid)
            return module;
    return nullptr;
}

// `rect` of `inside` in `host`'s coordinates, cut to what every parent between them shows; empty when none is.
juce::Rectangle<int> shownIn(juce::Component& host, juce::Component& inside, juce::Rectangle<int> rect) {
    if (!host.isParentOf(&inside)) // a canvas in its own window is not under the main window: nothing to light
        return {};
    auto area = host.getLocalArea(&inside, rect);
    for (auto* c = &inside; c != nullptr && c != &host; c = c->getParentComponent()) {
        area = area.getIntersection(host.getLocalArea(c, c->getLocalBounds()));
        if (!c->isVisible())
            return {};
    }
    return area;
}

class ProbeComponent : public juce::Component {
public:
    ProbeComponent() {
        setInterceptsMouseClicks(false, false);
        setComponentID("aiNameLinks");
        setSize(1, 1);
    }
};
} // namespace

MainComponentNameLinks::MainComponentNameLinks(GraphEditor& graphEditor,
                                               synth::ui::TimelinePanelComponent& timelinePanel,
                                               const synth::TimelineDoc& timelineDoc, juce::Component& hostComponent,
                                               Views v)
    : graph(graphEditor)
    , timeline(timelinePanel)
    , doc(timelineDoc)
    , host(hostComponent)
    , views(std::move(v))
    , wash_(std::make_unique<synth::ui::PartLitWash>())
    , probe_(std::make_unique<ProbeComponent>()) {
    host.addChildComponent(*wash_);
    host.addAndMakeVisible(*probe_);
    synth::testmode::setStateProvider(*probe_, [this](juce::DynamicObject& into) {
        juce::StringArray cards;
        const auto names = cardNamesOf(graph);
        for (const auto id : graph.getSelectedNodes())
            for (const auto& [uid, name] : names)
                if (uid == id.uid)
                    cards.add(name);
        into.setProperty("links", synth::namelinks::probe().links);
        into.setProperty("litPart", wash_->litName());
        into.setProperty("selectedCards", cards.joinIntoString(", "));
        into.setProperty("viewZoom", juce::String(graph.getViewDoc().zoom, 3));
        into.setProperty("focusedLink", synth::namelinks::probe().focused);
    });
}

MainComponentNameLinks::~MainComponentNameLinks() {
    point_.reset(); // before the hooks and the wash it lights with go
    synth::namelinks::setAppLit(std::nullopt);
    synth::namelinks::setHooks({});
    synth::namelinks::probe() = {};
}

synth::ui::PartLitWash& MainComponentNameLinks::wash() { return *wash_; }

std::vector<PartRef> MainComponentNameLinks::parts() {
    std::vector<PartRef> all;
    for (const auto& [uid, name] : cardNamesOf(graph))
        all.push_back({PartKind::card, idOf(uid), name});
    for (const auto& track : doc.getTracks()) {
        all.push_back({PartKind::track, idOf(track.id.value), track.name});
        for (const auto& clip : track.clips)
            all.push_back({PartKind::clip, idOf(clip.id.value), clip.name});
    }
    return all;
}

juce::Rectangle<int> MainComponentNameLinks::areaOf(const PartRef& part) {
    if (part.kind == PartKind::point)
        return point_->areaOf((int)numberOf(part));
    if (part.kind == PartKind::card) {
        auto* module = cardOf(graph, (juce::uint32)numberOf(part));
        if (module == nullptr)
            return {};
        return shownIn(host, *module, module->getLocalBounds())
            .getIntersection(host.getLocalArea(&graph, graph.getLocalBounds()));
    }
    if (part.kind == PartKind::track) {
        for (int i = 0; i < timeline.getTrackHeaderCount(); ++i)
            if (auto* header = timeline.getTrackHeaderAt(i);
                header != nullptr && header->getTrackId().value == numberOf(part))
                return shownIn(host, *header, header->getLocalBounds());
        return {};
    }
    auto& lanes = timeline.getClipLaneArea();
    return shownIn(host, lanes, lanes.getClipRect({numberOf(part)}));
}

void MainComponentNameLinks::light(const PartRef& part, bool on) {
    if (part.kind == PartKind::point) {
        point_->light((int)numberOf(part), on);
        return;
    }
    if (on)
        wash_->lightUp(areaOf(part), part.name);
    else
        wash_->lightOff(part.name);
}

void MainComponentNameLinks::select(const PartRef& part, bool additive) {
    if (part.kind == PartKind::point) {
        point_->select((int)numberOf(part), additive);
        return;
    }
    // The selection now marks the part, and the view may move under the wash: it goes, so it never stays where the
    // part was before the view moved.
    wash_->lightOff(part.name);
    if (part.kind == PartKind::card) {
        const juce::AudioProcessorGraph::NodeID id{(juce::uint32)numberOf(part)};
        if (views.showCanvas)
            views.showCanvas();
        if (!additive || !graph.isNodeSelected(id)) // Cmd adds; it does not take a selected card out again
            graph.selectModule(id, additive);
        if (auto* module = cardOf(graph, id.uid);
            module != nullptr && !graph.getVisibleCanvasRect().contains(module->getBounds().toFloat()))
            graph.flyViewTo(module->getBounds().toFloat().getCentre());
        return;
    }
    if (views.showTimeline)
        views.showTimeline();
    if (part.kind == PartKind::track) {
        const synth::TrackId id{numberOf(part)};
        if (doc.getTrack(id) == nullptr)
            return;
        if (additive && !timeline.isTrackSelected(id))
            timeline.selectTrackFromMixer(id, juce::ModifierKeys(juce::ModifierKeys::commandModifier));
        else if (!additive)
            timeline.selectTrackFromMixer(id, {});
        timeline.revealTrack(id);
        return;
    }
    const synth::ClipId id{numberOf(part)};
    auto before = timeline.getClipSelection().getSelected();
    if (!timeline.revealClip(id)) // selects it alone and scrolls only when it is off screen
        return;
    if (additive) {
        before.push_back(id);
        timeline.getClipSelection().setSelection(before);
        timeline.getClipLaneArea().repaint();
    }
}

void MainComponentNameLinks::revealClipView(synth::ClipId id) {
    const auto* clip = doc.getClip(id);
    auto& view = timeline.getViewState();
    const int width = timeline.getClipLaneArea().getWidth();
    if (clip == nullptr || width <= 0 || view.pixelsPerBeat <= 0.0 || clip->lengthBeats <= 0.0)
        return;
    // The clip's middle to the middle of the lanes, then zoomed (around that middle) so it fills about two thirds.
    const double middle = clip->startBeat + clip->lengthBeats * 0.5;
    view.firstVisibleBeat = std::max(0.0, middle - ((double)width / view.pixelsPerBeat) * 0.5);
    timeline.zoomTimelineHorizontal(
        juce::jlimit(0.25, 8.0, (double)width * 0.66 / (clip->lengthBeats * view.pixelsPerBeat)));
}

void MainComponentNameLinks::reveal(const PartRef& part) {
    if (part.kind == PartKind::point) {
        point_->select((int)numberOf(part), false);
        return;
    }
    if (part.kind == PartKind::card) {
        select(part, false);
        auto* module = cardOf(graph, (juce::uint32)numberOf(part));
        if (module == nullptr)
            return;
        // Zoom in around what the view shows now, then glide the card to the middle, so the zoom is the only jump.
        auto view = graph.getViewDoc();
        const float zoom = std::min(synth::ViewDoc::kMaxZoom, std::max(view.zoom, kRevealZoom));
        if (zoom != view.zoom) {
            const auto centre = graph.getVisibleCanvasRect().getCentre();
            view.zoom = zoom;
            view.panX = (float)graph.getWidth() * 0.5f - centre.x * zoom;
            view.panY = (float)graph.getHeight() * 0.5f - centre.y * zoom;
            graph.applyViewDoc(view);
        }
        graph.flyViewTo(module->getBounds().toFloat().getCentre());
        return;
    }
    select(part, false);
    if (part.kind == PartKind::clip)
        revealClipView({numberOf(part)});
}

std::unique_ptr<MainComponentNameLinks> wireNameLinks(GraphEditor& graph, synth::ui::TimelinePanelComponent& timeline,
                                                      const synth::TimelineDoc& doc, juce::Component& host,
                                                      MainComponentNameLinks::Views views) {
    auto links = std::make_unique<MainComponentNameLinks>(graph, timeline, doc, host, std::move(views));
    auto* self = links.get();
    synth::namelinks::Hooks hooks;
    hooks.parts = [self] { return self->parts(); };
    hooks.light = [self](const PartRef& part, bool on) { self->light(part, on); };
    hooks.select = [self](const PartRef& part, bool additive) { self->select(part, additive); };
    hooks.reveal = [self](const PartRef& part) { self->reveal(part); };
    hooks.points = [self] { return self->point_->liveNumbers(); };
    links->point_ = std::make_unique<MainComponentPoint>(*links, links->views.workArea);
    synth::namelinks::setHooks(std::move(hooks));
    return links;
}
