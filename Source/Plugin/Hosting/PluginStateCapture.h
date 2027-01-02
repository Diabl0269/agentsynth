// PluginStateCapture.h -- open while the undo history reads the graph. A hosted plugin's own state is one opaque chunk
// with its live parameter values in it, so while snapshots move them every reading would differ from the last.
#pragma once

#include <utility>

namespace synth {

/** Message thread. Without one a module always reads its plugin afresh (a save, a copy, sleep). */
class PluginStateCapture {
public:
    enum class Policy {
        Fresh,  // the chunk may be put back later: read it once, and use that for the whole capture
        MayHold // the chunk is compared: the last one stands while nothing but the snapshots moved the plugin
    };
    explicit PluginStateCapture(Policy p)
        : policy(p)
        , serial(++lastSerial_)
        , outer_(std::exchange(current_, this)) {}
    ~PluginStateCapture() { current_ = outer_; }
    PluginStateCapture(const PluginStateCapture&) = delete;
    PluginStateCapture& operator=(const PluginStateCapture&) = delete;

    static const PluginStateCapture* current() noexcept { return current_; }
    const Policy policy;
    const unsigned serial;

private:
    PluginStateCapture* const outer_;
    inline static thread_local PluginStateCapture* current_ = nullptr;
    inline static thread_local unsigned lastSerial_ = 0;
};

} // namespace synth
