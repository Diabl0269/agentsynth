#include "ChannelStagingRun.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Transport/StemSession.h"

namespace synth::gainstaging {

namespace {
constexpr int kBlocksPerStep = 4;
constexpr int kTickMs = 8;
} // namespace

ChannelStagingRun::ChannelStagingRun(AudioEngine& live, const TimelineDoc& doc, std::set<NodeID> only)
    : only_(std::move(only))
    , folder_(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("agentsynth-gain-staging-" + juce::Uuid().toString())) {
    windows_ = planWindows(doc);
    if (windows_.empty())
        return;
    for (const auto id : channelStripIds(live.getGraph()))
        faders_[id] = faderDb(live.getGraph(), id);

    copy_ = std::make_unique<AudioEngine>(AudioEngine::HostMode::Hosted);
    copy_->initialise();
    copy_->prepareForHost(44100.0, 512, 2, 2);
    copy_->setMixerPanLaw(live.getMixerPanLaw());
    AIStateMapper::applyJSONToGraph(AIStateMapper::graphToJSON(live.getGraph()), copy_->getGraph(),
                                    /*clearExisting=*/true, /*trusted=*/true);
    copy_->getTransport().applyDocumentState(live.getTransport().getDocumentState());
    // The engine hears of its graph changes through a posted message; a finishNow() would render before it arrived.
    copy_->getGraph().dispatchPendingMessages();
    copy_->publishTimeline(doc);
}

ChannelStagingRun::~ChannelStagingRun() {
    stopTimer();
    session_.reset(); // before the engine it renders
    if (copy_ != nullptr) {
        copy_->releaseFromHost();
        copy_->shutdown();
    }
    folder_.deleteRecursively();
}

void ChannelStagingRun::start(Done done) {
    done_ = std::move(done);
    startTimer(kTickMs);
}

void ChannelStagingRun::finishNow() {
    stopTimer();
    while (!step(1.0e9)) {
    }
    deliver();
}

double ChannelStagingRun::progress() const noexcept {
    if (windows_.empty())
        return 1.0;
    const double inWindow = rendered_ ? 1.0 : (session_ != nullptr ? session_->getProgress() : 0.0);
    return juce::jlimit(0.0, 1.0, ((double)next_ + inWindow) / (double)windows_.size());
}

bool ChannelStagingRun::step(double budgetMs) {
    const double until = juce::Time::getMillisecondCounterHiRes() + budgetMs;
    while (next_ < windows_.size()) {
        if (rendered_) {
            accumulatePeak(*rendered_, reading_++, loudest_);
            if (reading_ >= rendered_->stemFiles.size()) {
                rendered_.reset();
                ++next_;
            }
        } else {
            if (session_ == nullptr)
                session_ = std::make_unique<StemSession>(*copy_, folder_.getChildFile(juce::String((int)next_)),
                                                         measureOptions(windows_[next_]));
            if (!session_->isRangeDone())
                session_->stepRange(kBlocksPerStep);
            else if (!session_->isTailDone())
                session_->stepTail(kBlocksPerStep);
            else {
                rendered_ = session_->finish();
                reading_ = 0;
                session_.reset();
            }
        }
        if (juce::Time::getMillisecondCounterHiRes() >= until)
            break;
    }
    return next_ >= windows_.size();
}

void ChannelStagingRun::timerCallback() {
    if (!step(kSliceMs))
        return;
    stopTimer();
    deliver();
}

void ChannelStagingRun::deliver() {
    std::vector<ChannelPeak> peaks;
    for (const auto& [strip, peak] : loudest_)
        peaks.push_back({strip, peak});
    auto trims = planTrims(peaks, only_, [this](NodeID id) { return faders_[id]; });
    // Moved out first: done may delete this run.
    if (const auto done = std::exchange(done_, {}))
        done(std::move(trims));
}

} // namespace synth::gainstaging
