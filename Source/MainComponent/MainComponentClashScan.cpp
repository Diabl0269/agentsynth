// MainComponentClashScan.cpp -- the whole-song clash scan's life in the app. Unlike an export it has no modal window,
// so the app stays usable while the render owns the engine: whatever the user does next ends the scan first, through
// the two hooks installed while one runs (any undoable edit, any transport command) and the calls into cancel() that
// close a window, a project or the app. endRender() is the one way out, whichever of them came.
#include "MainComponentClashScan.h"

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "AudioEngine/Listening/ClashScanResult.h"
#include "AudioEngine/Listening/ListenPointLookup.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/ModuleBase.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TrackFolders.h"
#include "Transport/ClashScanRunner.h"
#include "Transport/TransportNudge.h"

#include <algorithm>
#include <map>
#include <optional>

namespace {
constexpr int kBlockSize = 512;
constexpr const char* kSoloNote = "Solo is on: only soloed tracks were scanned";

/** The parts of the transport's document that decide what a render sounds like; the loop and the punch range do not. */
synth::TransportDoc withoutRanges(synth::TransportDoc doc) {
    const synth::TransportDoc none;
    doc.loopStartBeat = none.loopStartBeat;
    doc.loopEndBeat = none.loopEndBeat;
    doc.loopEnabled = none.loopEnabled;
    doc.punchStartBeat = none.punchStartBeat;
    doc.punchEndBeat = none.punchEndBeat;
    doc.punchEnabled = none.punchEnabled;
    return doc;
}

bool anyTrackSoloed(const synth::TimelineDoc& doc) {
    const auto& tracks = doc.getTracks();
    return std::any_of(tracks.begin(), tracks.end(), [&doc](const synth::Track& track) {
        return (track.kind == synth::TrackKind::Midi || track.kind == synth::TrackKind::Audio) &&
               synth::isSoloedWithFolder(doc, track);
    });
}

// A track with a mixer channel is soloed there, not in the document.
bool anyStripSoloed(const juce::AudioProcessorGraph& graph) {
    const auto& nodes = graph.getNodes();
    return std::any_of(nodes.begin(), nodes.end(), [](const auto* node) {
        const auto* strip = dynamic_cast<const ChannelStripModule*>(node->getProcessor());
        return strip != nullptr && strip->isSoloed();
    });
}

class MainComponentClashScan : public synth::ui::EqClashScan {
public:
    explicit MainComponentClashScan(ClashScanHost host)
        : host_(std::move(host)) {}
    ~MainComponentClashScan() override { endRender(); }

    State state() const override {
        if (runner_ != nullptr)
            return State::Scanning;
        if (!result_)
            return State::Idle;
        return host_.undo.getSoundSerial() == result_->soundSerial && songTransport() == result_->transport
                   ? State::Done
                   : State::Stale;
    }
    double progress() const override { return runner_ != nullptr ? runner_->getProgress() : 0.0; }

    juce::String problem() const override {
        if (runner_ != nullptr)
            return {};
        if (host_.engine.isHosted())
            return "The plugin cannot scan the song. Scan it in the app.";
        if (host_.isRecording())
            return "Stop recording to scan the song";
        if (host_.renderInProgress)
            return "Wait for the export or render that is running";
        if (!(host_.doc.getArrangementEndBeat() > 0.0))
            return "Nothing to scan: the song is empty";
        return {};
    }
    juce::String note() const override { return result_ && result_->soloed ? kSoloNote : juce::String(); }

    void start() override;
    void cancel() override {
        // An automated knob moves its control while the render plays it, which can look like an edit.
        if (runner_ == nullptr || runner_->isRendering())
            return;
        endRender();
        sendChangeMessage();
    }

    bool scannedEq(const juce::String& eq) const override { return result_ && result_->scan.hasEq(eq); }
    bool wasSilent(const juce::String& eq) const override {
        return scannedEq(eq) && !result_->scan.sounded(result_->scan.eqPoints, eq);
    }
    std::vector<synth::ClashPlace> placesFor(const juce::String& eq, const juce::String& strip) const override {
        if (!result_)
            return {};
        const auto [at, isNew] = result_->places.try_emplace({eq, strip});
        if (isNew)
            at->second = result_->scan.placesFor(eq, strip);
        return at->second;
    }
    const synth::TempoMapData* scannedMap() const override {
        return result_ ? result_->scan.readings.map.get() : nullptr;
    }
    double scannedEndBeat() const override { return result_ ? result_->scan.readings.endBeat : 0.0; }

    void goTo(const synth::ClashPlace& place) override {
        cancel();
        auto& transport = host_.engine.getTransport();
        if (transport.refusesUser())
            return;
        transport.setLoop(place.startBeat, place.endBeat, true);
        synth::locateTransportTracked(transport, host_.nudge, place.startBeat);
        wentTo_ = place;
        host_.loopMoved();
        sendChangeMessage();
    }
    bool isAt(const synth::ClashPlace& place) const override {
        const auto& doc = host_.engine.getTransport().getDocumentState();
        return wentTo_ == place && doc.loopEnabled && doc.loopStartBeat == place.startBeat &&
               doc.loopEndBeat == place.endBeat;
    }
    double playheadBeat() const override { return host_.engine.getTransport().getDisplaySnapshot().ppq; }

    void closeForAnotherProject() override {
        endRender();
        result_.reset();
        wentTo_.reset();
        sendChangeMessage();
    }
    void refresh() override {
        Shown now{state(), juce::roundToInt(progress() * 100.0), problem(), wentTo_ && isAt(*wentTo_)};
        if (now == shown_)
            return;
        shown_ = std::move(now);
        sendChangeMessage();
    }

private:
    struct Result {
        synth::ClashScanResult scan;
        bool soloed = false;
        int soundSerial = 0;
        synth::TransportDoc transport; // withoutRanges()
        mutable std::map<std::pair<juce::String, juce::String>, std::vector<synth::ClashPlace>> places; // asked for
    };
    struct Shown {
        State state = State::Idle;
        int percent = 0;
        juce::String problem;
        bool atPlace = false;
        bool operator==(const Shown&) const = default;
    };

    synth::TransportDoc songTransport() const { return withoutRanges(host_.engine.getTransport().getDocumentState()); }
    std::vector<std::shared_ptr<synth::ListenTap>> pointsOf(synth::ClashScanResult& scan) const;
    void endRender();

    ClashScanHost host_;
    std::unique_ptr<synth::ClashScanRunner> runner_;
    std::optional<Result> result_;
    std::optional<synth::ClashPlace> wentTo_;
    Shown shown_;
};

// Every EQ and every channel, so another EQ opened later needs no second scan. Several EQs of one channel share a
// point.
std::vector<std::shared_ptr<synth::ListenTap>> MainComponentClashScan::pointsOf(synth::ClashScanResult& scan) const {
    auto& graph = host_.engine.getGraph();
    const synth::ConnectionIndex cables(graph);
    const bool soloed = anyStripSoloed(graph);
    std::vector<std::shared_ptr<synth::ListenTap>> taps;
    const auto add = [&taps](std::map<juce::String, std::size_t>& points, const juce::AudioProcessorGraph::Node& node,
                             const std::shared_ptr<synth::ListenTap>& tap) {
        if (tap == nullptr)
            return;
        const auto found = std::find(taps.begin(), taps.end(), tap);
        points[node.properties["uuid"].toString()] = (std::size_t)(found - taps.begin());
        if (found == taps.end())
            taps.push_back(tap);
    };
    for (const auto* node : graph.getNodes()) {
        const auto* module = dynamic_cast<const ModuleBase*>(node->getProcessor());
        if (module != nullptr && module->getModuleType() == ModuleType::ParametricEQ)
            add(scan.eqPoints, *node, synth::findEditedListenPoint(graph, cables, node->nodeID).tap);
        else if (const auto* strip = dynamic_cast<const ChannelStripModule*>(node->getProcessor())) {
            const auto tap = synth::listenTapOf(graph, node->nodeID);
            add(scan.stripPoints, *node, tap);
            // The tap is ahead of the solo gate, so it hears a channel the mix does not.
            if (tap != nullptr && soloed && !strip->isSoloed() && (strip->getSoloAudibleMask() & 1u) == 0)
                scan.silencedPoints.insert(scan.stripPoints[node->properties["uuid"].toString()]);
        }
    }
    return taps;
}

void MainComponentClashScan::start() {
    if (runner_ != nullptr || problem().isNotEmpty())
        return;
    // Before the render, not during it: a tempo or loop edit still waiting for its debounce would land after the scan
    // as a step of its own and make the new result look old.
    host_.settle();

    auto next = std::make_shared<Result>();
    next->soloed = anyTrackSoloed(host_.doc) || anyStripSoloed(host_.engine.getGraph());
    next->soundSerial = host_.undo.getSoundSerial();
    next->transport = songTransport();
    const auto taps = pointsOf(next->scan);

    auto& transport = host_.engine.getTransport();
    synth::ClashScanOptions options;
    options.endBeat = host_.doc.getArrangementEndBeat();
    options.blockSize = kBlockSize;
    if (const double rate = host_.engine.getGraph().getSampleRate(); rate > 0.0)
        options.sampleRate = rate;

    host_.renderInProgress = true;
    transport.holdDisplaySnapshot();
    runner_ = std::make_unique<synth::ClashScanRunner>(host_.engine, taps, options,
                                                       [this, next](bool finished, synth::ScanReadings readings) {
                                                           endRender();
                                                           if (finished) {
                                                               next->scan.readings = std::move(readings);
                                                               result_ = std::move(*next);
                                                               wentTo_.reset();
                                                           }
                                                           sendChangeMessage();
                                                       });
    // Last: the session steers the transport itself while it is built.
    transport.setGiveWay([this] { cancel(); });
    host_.undo.setBeforeEdit([this] { cancel(); });
    sendChangeMessage();
}

// The hooks go first: putting the transport back uses the very commands that call them. The runner leaves its member
// before it dies, so nothing its restore reaches can find it and end it a second time.
void MainComponentClashScan::endRender() {
    if (runner_ == nullptr)
        return;
    auto& transport = host_.engine.getTransport();
    transport.setGiveWay(nullptr);
    host_.undo.setBeforeEdit(nullptr);
    auto ending = std::move(runner_);
    ending.reset();
    transport.releaseDisplaySnapshot();
    host_.renderInProgress = false;
}
} // namespace

std::unique_ptr<synth::ui::EqClashScan> makeMainComponentClashScan(ClashScanHost host) {
    return std::make_unique<MainComponentClashScan>(std::move(host));
}
