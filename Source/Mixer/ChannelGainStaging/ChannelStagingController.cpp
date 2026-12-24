#include "ChannelStagingController.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include <algorithm>
#include <utility>

namespace synth::gainstaging {

struct ChannelStagingController::Build {
    juce::AudioProcessorGraph& graph;
    std::vector<Trim> trims;  // empty until the measurement lands
    bool inProject = true;    // false while the build is undone
    juce::var snapshot;       // noteBuildSnapshot
    int stepId = 0;           // the build's row in the undo history
    std::set<int> staleSteps; // steps recorded while measuring: their snapshots hold the untrimmed faders
    std::set<int> doneSteps;  // the history's done rows as last seen

    void setFader(NodeID strip, double db) const {
        auto* node = graph.getNodeForId(strip);
        if (node == nullptr)
            return;
        for (auto* param : node->getProcessor()->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
                ranged != nullptr && ranged->paramID == "gain")
                ranged->setValueNotifyingHost(ranged->convertTo0to1((float)db));
    }
};

namespace {

// The build's own fader move. It joins the build's transaction before the trims are known, so it does nothing until
// they land. Undone first and redone last, around the snapshot that removes or brings back the channels.
class StagedTrimAction : public juce::UndoableAction {
public:
    explicit StagedTrimAction(std::shared_ptr<ChannelStagingController::Build> build)
        : build_(std::move(build)) {}
    bool perform() override {
        build_->inProject = true;
        for (const auto& trim : build_->trims)
            build_->setFader(trim.strip, trim.toDb);
        return true;
    }
    bool undo() override {
        build_->inProject = false;
        for (const auto& trim : build_->trims)
            build_->setFader(trim.strip, trim.fromDb);
        return true;
    }

private:
    std::shared_ptr<ChannelStagingController::Build> build_;
};

std::set<int> idsOf(const std::vector<AppUndoManager::HistoryStep>& steps) {
    std::set<int> ids;
    for (const auto& step : steps)
        ids.insert(step.id);
    return ids;
}

void writeFader(const juce::var& snapshot, const juce::var& live, NodeID strip) {
    const auto nodeIn = [strip](const juce::var& graph) -> juce::var {
        if (const auto* nodes = graph.getProperty("nodes", {}).getArray())
            for (const auto& node : *nodes)
                if ((juce::int64)node.getProperty("id", -1) == (juce::int64)strip.uid)
                    return node;
        return {};
    };
    const auto from = nodeIn(live).getProperty("params", {});
    if (auto* params = nodeIn(snapshot).getProperty("params", {}).getDynamicObject())
        if (from.hasProperty("gain"))
            params->setProperty("gain", from.getProperty("gain", {}));
}

} // namespace

ChannelStagingController::ChannelStagingController(AudioEngine& engine, AppUndoManager& undo,
                                                   std::function<void(const juce::String&)> status)
    : engine_(engine)
    , undo_(undo)
    , status_(std::move(status)) {
    restoreHook_ = undo_.addRestoreSettledHook([this] { afterRestore(); });
}

ChannelStagingController::~ChannelStagingController() { stopTimer(); }

void ChannelStagingController::stage(const TimelineDoc& doc, const std::set<NodeID>& added) {
    awaitingSnapshot_.reset();
    if (added.empty() || planWindows(doc).empty())
        return;
    auto build = std::make_shared<Build>(Build{engine_.getGraph(), {}, true, {}, 0, {}, {}});
    undo_.recordUiAction(std::make_unique<StagedTrimAction>(build));
    if (const auto history = undo_.getHistory(); !history.done.empty())
        build->stepId = history.done.back().id;
    awaitingSnapshot_ = build;
    jobs_.push_back({std::make_unique<ChannelStagingRun>(engine_, doc, added), build});
    if (jobs_.size() == 1)
        startNext();
}

void ChannelStagingController::noteBuildSnapshot(const juce::var& graph) {
    if (auto build = std::exchange(awaitingSnapshot_, {}).lock())
        build->snapshot = graph;
}

void ChannelStagingController::startNext() {
    if (jobs_.empty()) {
        stopTimer();
        return;
    }
    jobs_.front().run->start([this](std::vector<Trim> trims) { land(std::move(trims)); });
    startTimer(500);
    timerCallback();
}

void ChannelStagingController::finishNow() {
    while (!jobs_.empty())
        jobs_.front().run->finishNow();
}

void ChannelStagingController::timerCallback() {
    if (!jobs_.empty())
        status_("Balancing channel levels... " + juce::String(juce::roundToInt(jobs_.front().run->progress() * 100.0)) +
                "%");
}

void ChannelStagingController::land(std::vector<Trim> trims) {
    const auto build = jobs_.front().build.lock();
    jobs_.erase(jobs_.begin()); // the run that called us; nothing below touches it
    if (build != nullptr) {
        // A fader the user moved while we measured is theirs.
        trims.erase(std::remove_if(trims.begin(), trims.end(),
                                   [&](const Trim& trim) {
                                       return build->inProject &&
                                              std::abs(faderDb(build->graph, trim.strip) - trim.fromDb) > 0.05;
                                   }),
                    trims.end());
        build->trims = std::move(trims);
        const auto history = undo_.getHistory();
        bool after = false;
        for (const auto* list : {&history.done, &history.undone})
            for (const auto& step : *list) {
                if (after)
                    build->staleSteps.insert(step.id);
                after = after || step.id == build->stepId;
            }
        build->doneSteps = idsOf(history.done);
        if (build->inProject && !build->trims.empty()) {
            for (const auto& trim : build->trims)
                build->setFader(trim.strip, trim.toDb);
            if (!build->snapshot.isVoid()) {
                const auto live = AIStateMapper::graphToJSON(build->graph);
                for (const auto& trim : build->trims)
                    writeFader(build->snapshot, live, trim.strip);
            }
            undo_.noteDeferredEdit();
        }
        landed_.push_back(build);
    }
    status_(build != nullptr && !build->trims.empty() ? "Channel levels balanced" : "Channel levels checked");
    startNext();
}

// A step recorded while we measured restores the faders as they were then; put the trim back on those.
void ChannelStagingController::afterRestore() {
    for (const auto& weak : landed_) {
        const auto build = weak.lock();
        if (build == nullptr)
            continue;
        const auto done = idsOf(undo_.getHistory().done);
        const bool movedStale = std::any_of(build->staleSteps.begin(), build->staleSteps.end(),
                                            [&](int id) { return done.count(id) != build->doneSteps.count(id); });
        build->doneSteps = done;
        if (!build->inProject || !movedStale)
            continue;
        for (const auto& trim : build->trims)
            if (std::abs(faderDb(build->graph, trim.strip) - trim.fromDb) < 0.05)
                build->setFader(trim.strip, trim.toDb);
    }
    landed_.erase(std::remove_if(landed_.begin(), landed_.end(), [](const auto& weak) { return weak.expired(); }),
                  landed_.end());
}

} // namespace synth::gainstaging
