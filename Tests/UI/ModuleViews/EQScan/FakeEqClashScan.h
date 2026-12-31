// The app's side of "Scan song" with no engine: a test sets the answers and reads what the window asked for.
#pragma once

#include "Transport/TempoMap.h"
#include "UI/ModuleViews/EQScan/EqClashScan.h"
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace synth::test {

class FakeEqClashScan : public synth::ui::EqClashScan {
public:
    /** Bars `first` to `last` of a song in the fake's own map. */
    synth::ClashPlace place(std::int64_t first, std::int64_t last, float hz = 1000.0f, float strength = 0.8f) const {
        return {first, last, map.beatOfBar(first - 1), map.beatOfBar(last), hz, strength};
    }
    void add(const juce::String& eq, const juce::String& strip, const std::vector<synth::ClashPlace>& found) {
        eqs.insert(eq);
        places[{eq, strip}] = found;
    }
    void change(State newState) {
        stale = newState == State::Stale || (newState == State::Scanning && stale);
        shownState = newState;
        sendSynchronousChangeMessage();
    }

    State state() const override { return shownState; }
    double progress() const override { return shownProgress; }
    void start() override {
        ++starts;
        if (shownState != State::Scanning && refusal.isEmpty())
            change(State::Scanning);
    }
    void cancel() override {
        ++cancels;
        if (shownState == State::Scanning)
            change(eqs.empty() ? State::Idle : stale ? State::Stale : State::Done);
    }
    juce::String problem() const override { return refusal; }
    juce::String note() const override { return shownNote; }

    bool scannedEq(const juce::String& eq) const override { return eqs.count(eq) != 0; }
    bool wasSilent(const juce::String& eq) const override { return silent.count(eq) != 0; }
    std::vector<synth::ClashPlace> placesFor(const juce::String& eq, const juce::String& strip) const override {
        const auto found = places.find({eq, strip});
        return found != places.end() ? found->second : std::vector<synth::ClashPlace>();
    }
    const synth::TempoMapData* scannedMap() const override { return eqs.empty() ? nullptr : &map; }
    double scannedEndBeat() const override { return eqs.empty() ? 0.0 : endBeat; }

    void goTo(const synth::ClashPlace& target) override {
        at = target;
        playhead = target.startBeat;
        sendSynchronousChangeMessage();
    }
    bool isAt(const synth::ClashPlace& target) const override { return at == target; }
    double playheadBeat() const override { return playhead; }
    void closeForAnotherProject() override {
        eqs.clear();
        silent.clear();
        places.clear();
        at.reset();
        change(State::Idle);
    }

    State shownState = State::Idle;
    bool stale = false; // the older result, which a cancelled scan shows again as it was
    double shownProgress = 0.0, endBeat = 128.0, playhead = 0.0;
    juce::String refusal, shownNote;
    synth::TempoMapData map{120.0, 4, 4};
    std::set<juce::String> eqs, silent;
    std::map<std::pair<juce::String, juce::String>, std::vector<synth::ClashPlace>> places;
    std::optional<synth::ClashPlace> at;
    int starts = 0, cancels = 0;
};

} // namespace synth::test
