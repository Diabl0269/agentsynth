// Concern: the shared output stage of every ModuleBase -- the click-free bypass/mute transition and
// the opt-in Mix and Pan. Rationale and the order of operations: ModuleOutputStage.cpp.
#pragma once

#include <atomic>
#include <cstddef>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <thread>

namespace synth {
class CableProbe; // AudioEngine/CableProbe.h
class ListenTap;  // AudioEngine/Listening/ListenTap.h

/** Where a module can be listened to (docs/architecture/channel-listening.md): its finished output, or the point its
    own render picks (a channel strip). One load a block until someone listens. */
class ListenPoint {
public:
    ListenPoint() = default;
    ~ListenPoint();
    ListenPoint(const ListenPoint&) = delete;
    ListenPoint& operator=(const ListenPoint&) = delete;

    /** Message thread: the tap to listen to, made on first use. It outlives the module. */
    std::shared_ptr<ListenTap> tap();
    bool hasTap() const noexcept { return live_.load(std::memory_order_relaxed) != nullptr; }
    /** Constructor of a module whose own render calls capture(); the finished output is then not captured. */
    void captureInsideRender() noexcept { insideRender_ = true; }
    bool capturesInsideRender() const noexcept { return insideRender_; }
    /** Render thread: channel 0 and `rightChannel` (0 or a missing channel: the left leg on both). */
    void capture(const juce::AudioBuffer<float>& buffer, int rightChannel, double sampleRate) const noexcept;

private:
    bool insideRender_ = false;
    std::shared_ptr<ListenTap> owner_;
    std::atomic<ListenTap*> live_{nullptr};
};

/** The audio legs of one module's output for one block: raw channel, the input channel bypass leaves
    on it (-1 for none: a dry path), and whether it is the right leg. */
struct OutputLegs {
    static constexpr int kMax = 16;
    int channel[kMax] = {};
    int dryChannel[kMax] = {};
    bool hasDry[kMax] = {};
    bool isRight[kMax] = {};
    int count = 0;
    bool anyDry = false;
    bool hasRight = false;

    void add(int raw, int dryRaw, bool right) noexcept;
};

class ModuleOutputStage {
public:
    /** Which crossfade is running. The module renders its active (not bypassed, not muted) branch
        throughout; MuteOut and BypassToDry only switch to the inactive branch once the ramp ends. */
    enum class Fade { None, MuteOut, MuteIn, BypassToDry, BypassToWet };

    /** Message thread (constructor): reserve the dry-capture storage a module needs without a prepare call. */
    void reserveDefault(int legs);
    /** Message thread (prepareToPlay): size the dry-capture storage and the smoothers. */
    void prepare(double sampleRate, int maxBlock, int legs);

    /** Message thread (constructor): register the shared parameters on `owner`. */
    void addMix(juce::AudioProcessor& owner, int cvChannel = -1);
    void addPan(juce::AudioProcessor& owner, int cvChannel = -1);

    /** Audio thread, before the module renders (it clears its CV channels): takes this block's Mix and Pan CV. */
    void latchCv(const juce::AudioBuffer<float>& buffer) noexcept;

    /** True when nothing needs doing this block: the effective state equals the parameters, no fade is
        running and Mix / Pan rest at 1 / 0. Audio thread; a handful of loads. */
    bool isIdle(bool paramBypass, bool paramMute) const noexcept {
        return !(paramMute && auditionAudible()) && synced_ && fade_ == Fade::None && effBypass_ == paramBypass &&
               effMute_ == paramMute && !mixPanWanted();
    }

    /** The state processModuleBlock sees: the lagging effective one on the render thread while a block runs
        through the slow path, the parameter everywhere else. A call from the render thread also records that
        the module honours the flag (a module that never asks is not faded). */
    bool bypassedForRender(bool param) const noexcept {
        if (!onRenderThread())
            return param;
        bypassQueried_ = true;
        return effBypass_;
    }
    bool mutedForRender(bool param) const noexcept {
        if (!onRenderThread())
            return param;
        muteQueried_ = true;
        return effMute_;
    }

    /** Message thread: while on, the render treats this module's Mute parameter as off (the parameter itself is never
        written), so a scale audition is heard through a muted module; the normal mute fade runs both ways. */
    void setAuditionAudible(bool on) noexcept { auditionAudible_.store(on, std::memory_order_relaxed); }
    bool auditionAudible() const noexcept { return auditionAudible_.load(std::memory_order_relaxed); }
    /** Message thread: the module is part of a frozen track's chain, so its render is skipped
       (ModuleBase::processBlock). Runtime only: a rendered copy plays in its place and nothing about the module's own
       state changes. */
    void setFrozen(bool on) noexcept { frozen_.store(on, std::memory_order_relaxed); }
    bool frozen() const noexcept { return frozen_.load(std::memory_order_relaxed); }
    /** Message thread: the engine's cable probe, which must outlive this module; null until a cable leaving it is
       looked at (ModuleBase::processBlock copies the finished output to it). */
    void setCableProbe(CableProbe* probe) noexcept { cableProbe_.store(probe, std::memory_order_release); }
    CableProbe* cableProbe() const noexcept { return cableProbe_.load(std::memory_order_acquire); }
    ListenPoint& listenPoint() noexcept { return listenPoint_; }
    /** The Mute parameter as the render sees it: `param`, unless an audition is being heard through this module. */
    bool muteParamForRender(bool param) const noexcept { return param && !auditionAudible(); }

    // Audio thread, slow path only (ModuleBase::renderThroughOutputStage).
    void setRate(double sampleRate) noexcept;
    bool canCapture(const OutputLegs& legs, int numSamples) const noexcept;
    void startBlock(bool paramBypass, bool paramMute, const OutputLegs& legs, bool canCaptureDry,
                    bool bypassIsInPlace) noexcept;
    bool needsDry(const OutputLegs& legs) const noexcept;
    void captureDry(const juce::AudioBuffer<float>& buffer, const OutputLegs& legs) noexcept;
    void beginRender() noexcept;
    void endRender(bool paramBypass, bool paramMute) noexcept;
    bool bypassedNow() const noexcept { return effBypass_; }
    bool mutedNow() const noexcept { return effMute_; }
    /** A mute or bypass crossfade runs through this block: what leaves the module is the faded output. */
    bool fadeRunning() const noexcept { return fade_ != Fade::None; }
    void applyMixPan(juce::AudioBuffer<float>& buffer, const OutputLegs& legs, bool panApplies) noexcept;
    void skipMixPan(int numSamples) noexcept;
    void fillRightForPan(juce::AudioBuffer<float>& buffer, int rightBase, int span) noexcept;
    void applyFade(juce::AudioBuffer<float>& buffer, const OutputLegs& legs) noexcept;
    void finishBlock(int numSamples) noexcept;

private:
    bool mixPanWanted() const noexcept {
        return (mix_ != nullptr && (mixSm_.isSmoothing() || mixTarget() != 1.0f || mixSm_.getCurrentValue() != 1.0f)) ||
               (pan_ != nullptr && (panSm_.isSmoothing() || panTarget() != 0.0f || panSm_.getCurrentValue() != 0.0f));
    }
    static std::size_t threadKey() noexcept {
        return std::hash<std::thread::id>{}(std::this_thread::get_id()) | std::size_t{1};
    }
    bool onRenderThread() const noexcept {
        const auto owner = renderThread_.load(std::memory_order_relaxed);
        return owner != 0 && owner == threadKey();
    }
    void syncTargets() noexcept;
    float mixTarget() const noexcept;
    float panTarget() const noexcept;

    juce::AudioParameterFloat* mix_ = nullptr;
    juce::AudioParameterFloat* pan_ = nullptr;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> mixSm_{1.0f};
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> panSm_{0.0f};
    juce::AudioBuffer<float> dry_;
    float panFill_ = 0.0f;
    int mixCvChannel_ = -1;
    int panCvChannel_ = -1;
    float mixCv_ = 0.0f;
    float panCv_ = 0.0f;

    bool synced_ = false;
    bool effBypass_ = false;
    bool effMute_ = false;
    bool dryValid_ = false;
    Fade fade_ = Fade::None;
    int rampPos_ = 0;
    int rampLen_ = 64;
    double rate_ = 0.0;
    std::atomic<std::size_t> renderThread_{0};
    std::atomic<bool> auditionAudible_{false};
    std::atomic<bool> frozen_{false};
    std::atomic<CableProbe*> cableProbe_{nullptr};
    ListenPoint listenPoint_;
    mutable bool bypassQueried_ = false; // written by the render thread only, inside processModuleBlock
    mutable bool muteQueried_ = false;
};

} // namespace synth
