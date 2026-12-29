#include "EQCompareModel.h"
#include <algorithm>

namespace synth::ui {

EQCompareModel::EQCompareModel(EqCompareSource& source, juce::String eqUuid)
    : source_(&source)
    , eq_(std::move(eqUuid))
    , channels_(source.channelsFor(eq_))
    , listener_(source.hub()) {
    source.addChangeListener(this);
}

EQCompareModel::~EQCompareModel() {
    if (source_ != nullptr)
        source_->removeChangeListener(this);
}

const synth::CompareRow* EQCompareModel::track(const juce::String& strip) const {
    const auto found = std::find_if(channels_.tracks.begin(), channels_.tracks.end(),
                                    [&strip](const synth::CompareRow& row) { return row.id == strip; });
    return found == channels_.tracks.end() ? nullptr : &*found;
}

bool EQCompareModel::isTicked(const juce::String& strip) const {
    return std::find(ticked_->begin(), ticked_->end(), strip) != ticked_->end();
}

void EQCompareModel::shareTicks(std::shared_ptr<std::vector<juce::String>> ticks) {
    ticked_ = std::move(ticks);
    listen();
    listeners_.call([](Listener& l) { l.compareChanged(); });
}

void EQCompareModel::refresh() {
    auto now = source_ != nullptr ? source_->channelsFor(eq_) : synth::CompareChannels();
    const bool changed = !(now == channels_);
    channels_ = std::move(now);
    listen(); // also when the rows are the same: a restored channel has a new tap
    if (changed)
        listeners_.call([](Listener& l) { l.compareChanged(); });
}

EQCompareModel::Tick EQCompareModel::tickOf(const std::vector<juce::String>& strips) const {
    const auto on = std::count_if(strips.begin(), strips.end(), [this](const auto& id) { return isTicked(id); });
    return on == 0 ? Tick::Off : on == (std::ptrdiff_t)strips.size() ? Tick::On : Tick::Mixed;
}

void EQCompareModel::toggle(const std::vector<juce::String>& strips) {
    if (!strips.empty())
        setTicks(strips, tickOf(strips) != Tick::On);
}

void EQCompareModel::untick(const std::vector<juce::String>& strips) { setTicks(strips, false); }

void EQCompareModel::setTicks(const std::vector<juce::String>& strips, bool on) {
    for (const auto& id : strips)
        if (!on)
            std::erase(*ticked_, id);
        else if (!isTicked(id))
            ticked_->push_back(id);
    listen();
    listeners_.call([](Listener& l) { l.compareChanged(); });
}

void EQCompareModel::togglePlayingTogether() {
    refresh();
    toggle(channels_.playingTogether);
}

std::vector<juce::String> EQCompareModel::compared() const {
    std::vector<juce::String> result;
    for (const auto& row : channels_.tracks)
        if (isTicked(row.id))
            result.push_back(row.id);
    return result;
}

std::vector<juce::String> EQCompareModel::comparedInTickOrder() const {
    std::vector<juce::String> result;
    for (const auto& id : *ticked_)
        if (track(id) != nullptr)
            result.push_back(id);
    return result;
}

void EQCompareModel::setActive(bool active) {
    if (active == active_)
        return;
    active_ = active;
    listen();
}

// Hands the listener the wanted set, only when it differs from the one it has: every hand-over costs it its frame.
void EQCompareModel::listen() {
    const auto wanted = active_ && source_ != nullptr ? compared() : std::vector<juce::String>();
    EqCompareSource::Taps taps;
    if (!wanted.empty())
        taps = source_->tapsFor(eq_, wanted);
    decltype(listening_) next;
    if (taps.edited.tap != nullptr && !taps.compared.empty()) {
        next.emplace_back(taps.edited.id, taps.edited.tap);
        for (const auto& channel : taps.compared)
            next.emplace_back(channel.id, channel.tap);
    }
    if (next == listening_)
        return;
    listening_ = std::move(next);
    lookedForClosed_ = false;
    ++setChanges_;
    if (listening_.empty()) {
        listener_.stop();
        frame_ = nullptr;
    } else {
        listener_.setChannels(std::move(taps.edited), std::move(taps.compared));
    }
}

bool EQCompareModel::poll() {
    const auto newest = listener_.latest();
    if (newest == nullptr || newest == frame_ || listening_.empty())
        return false;
    frame_ = newest;
    const bool closed = newest->edited.closed || std::any_of(newest->compared.begin(), newest->compared.end(),
                                                             [](const auto& channel) { return channel.closed; });
    if (closed && !lookedForClosed_) {
        lookedForClosed_ = true;
        refresh();
    }
    return true;
}

} // namespace synth::ui
