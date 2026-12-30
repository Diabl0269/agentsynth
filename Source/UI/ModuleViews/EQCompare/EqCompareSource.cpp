#include "EqCompareSource.h"

#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "AudioEngine/Listening/ListenHub.h"
#include "AudioEngine/Listening/ListenPointLookup.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <map>

namespace synth::ui {

namespace {
// Holds no node and no module: every answer looks its uuids up again, so a deleted and restored track is found anew.
class EqCompareProjectSource
    : public EqCompareSource
    , private synth::TimelineDoc::Listener {
public:
    EqCompareProjectSource(AudioEngine& engine, synth::TimelineDoc& doc, const synth::MacroSet& macros)
        : engine_(engine)
        , doc_(doc)
        , macros_(macros) {
        doc_.addListener(this);
    }
    ~EqCompareProjectSource() override { doc_.removeListener(this); }

    synth::CompareChannels channelsFor(const juce::String& eq) override {
        return synth::findCompareChannels(engine_.getGraph(), doc_, macros_, nodeFor(eq),
                                          synth::setLocators(engine_.getTransport().getDocumentState()));
    }

    Taps tapsFor(const juce::String& eq, const std::vector<juce::String>& strips) override {
        auto& graph = engine_.getGraph();
        std::map<juce::String, juce::AudioProcessorGraph::NodeID> nodes;
        for (auto* node : graph.getNodes())
            nodes[node->properties["uuid"].toString()] = node->nodeID;
        Taps taps;
        if (const auto at = nodes.find(eq); at != nodes.end())
            taps.edited = {eq, synth::findEditedListenPoint(graph, synth::ConnectionIndex(graph), at->second).tap};
        for (const auto& strip : strips)
            if (const auto at = nodes.find(strip); at != nodes.end())
                if (auto tap = synth::listenTapOf(graph, at->second))
                    taps.compared.push_back({strip, std::move(tap)});
        return taps;
    }

    std::shared_ptr<synth::ListenTap> outputTapFor(const juce::String& eq) override {
        return synth::listenTapOf(engine_.getGraph(), nodeFor(eq));
    }

    const synth::TimelineDoc* document() const override { return &doc_; }
    bool isPlugin() const override { return engine_.isHosted(); }
    std::shared_ptr<synth::ListenHub> hub() const override { return synth::ListenHub::shared(); }

private:
    void timelineChanged(const synth::TimelineDoc&) override { sendChangeMessage(); }

    juce::AudioProcessorGraph::NodeID nodeFor(const juce::String& uuid) const {
        for (auto* node : engine_.getGraph().getNodes())
            if (node->properties["uuid"].toString() == uuid)
                return node->nodeID;
        return {};
    }

    AudioEngine& engine_;
    synth::TimelineDoc& doc_;
    const synth::MacroSet& macros_;
};
} // namespace

std::unique_ptr<EqCompareSource> makeEqCompareProjectSource(AudioEngine& engine, synth::TimelineDoc& doc,
                                                            const synth::MacroSet& macros) {
    return std::make_unique<EqCompareProjectSource>(engine, doc, macros);
}

} // namespace synth::ui
