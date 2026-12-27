#include "SongBuildChain.h"

namespace synth::songsteps {

int SongBuildChain::begin() {
    // From here on the server may stop steps of the older builds and, when the change fails, run them again. The two
    // streams race, so the older ones may go back from the moment a change starts, not from its failure.
    for (auto& build : builds_)
        build.model.allowStepsToRunAgain();
    builds_.push_back({});
    return count() - 1;
}

bool SongBuildChain::apply(int number, const StreamEvent& event) {
    if (number < 0 || number >= count())
        return false;
    auto& build = builds_[(size_t)number];
    if (build.state != State::running)
        return false;
    switch (event.type) {
    case EventType::steps:
        build.buildId = event.buildId;
        build.stepsKnown = true;
        return build.model.apply(event);
    case EventType::step:
        return build.model.apply(event);
    case EventType::superseded:
        // A newer build delivers instead; its own stream says so, before or after this line.
        build.state = State::superseded;
        return true;
    case EventType::done:
    case EventType::error:
    case EventType::ping:
        return false; // settled through delivered(), dropped() and failed()
    }
    return false;
}

void SongBuildChain::delivered(int number, const StreamEvent& done) {
    if (number < 0 || number >= count())
        return;
    builds_[(size_t)number].state = State::delivered;
    builds_[(size_t)number].model.markDone(done);
    delivered_ = juce::jmax(delivered_, number);
}

void SongBuildChain::dropped(int number) {
    if (number >= 0 && number < count())
        builds_[(size_t)number].state = State::dropped;
}

void SongBuildChain::failed(int number, const juce::String& message, bool refunded) {
    if (number < 0 || number >= count() || builds_[(size_t)number].state != State::running)
        return;
    builds_[(size_t)number].state = State::failed;
    builds_[(size_t)number].model.markFailed(message, refunded);
}

// A build older than the delivered one can only bring a song nobody wants.
bool SongBuildChain::isAlive() const {
    for (int i = delivered_ + 1; i < count(); ++i)
        if (build(i).state == State::running)
            return true;
    return false;
}

int SongBuildChain::shown() const {
    for (int i = count() - 1; i >= 0; --i)
        if (build(i).stepsKnown && build(i).state != State::failed && build(i).state != State::dropped)
            return i;
    return count() - 1;
}

juce::String SongBuildChain::changeableBuildId() const {
    for (int i = count() - 1; i >= 0; --i)
        if (build(i).state != State::failed && build(i).state != State::dropped)
            return build(i).buildId;
    return {};
}

bool SongBuildChain::isChanging() const {
    return count() > 1 && isAlive() && build(count() - 1).state == State::running;
}

} // namespace synth::songsteps
