// Concern: recording straight from the input -- the input-take push, the input channel map and level peaks, and
// turning a device's inputs on.

#include "AudioEngine.h"
#include "DeviceInputEnable.h"

// Called from both prepare paths. JUCE hands the callback only the ACTIVE inputs, packed in ascending order, so
// device input c sits at snapshot index "active inputs below c" -- with inputs 3 and 4 on alone, they arrive as
// snapshot 0 and 1. A take names device inputs; this is where they are translated.
void AudioEngine::mapActiveInputs(const juce::BigInteger& activeInputs) noexcept {
    int packed = 0;
    for (int channel = 0; channel < (int)inputChannelToSnapshot_.size(); ++channel) {
        const bool on = activeInputs[channel];
        inputChannelToSnapshot_[(std::size_t)channel].store(on ? packed : -1, std::memory_order_relaxed);
        if (on)
            ++packed;
    }
}

bool AudioEngine::isInputChannelActive(int channel) const noexcept {
    if (channel < 0 || channel >= (int)inputChannelToSnapshot_.size())
        return false;
    const int packed = inputChannelToSnapshot_[(std::size_t)channel].load(std::memory_order_relaxed);
    return packed >= 0 && packed < std::min(deviceInputChannelCount_.load(std::memory_order_relaxed),
                                            synth::TransportService::kMaxDeviceInputChannels);
}

// AUDIO THREAD, once per render pass, right after the snapshot is published. A pass with no usable input still
// pushes (as silence) so every take keeps one frame per transport sample from its anchor on.
void AudioEngine::pushInputTakes(int sampleOffset, int numSamples) noexcept {
    if (!inputRecorder_.isAnyCapturing() || numSamples <= 0)
        return;
    const int offset = std::max(0, sampleOffset);
    const bool haveInput =
        deviceInputChannelsThisBlock_ > 0 && offset + numSamples <= deviceInputSnapshot_.getNumSamples();
    for (std::size_t channel = 0; channel < inputTakePointers_.size(); ++channel) {
        const int packed = inputChannelToSnapshot_[channel].load(std::memory_order_relaxed);
        inputTakePointers_[channel] = haveInput && packed >= 0 && packed < deviceInputChannelsThisBlock_
                                          ? deviceInputSnapshot_.getReadPointer(packed) + offset
                                          : nullptr;
    }
    inputRecorder_.push(inputTakePointers_.data(), (int)inputTakePointers_.size(), numSamples,
                        transport.getCurrentBlockInfo().blockStartSample, /*anchorValid*/ true,
                        transport.getCurrentBlockInfo().looping);
}

// AUDIO THREAD, from captureDeviceInput. Keeps the loudest block peak per snapshot channel until the message
// thread reads (and resets) it; the compare-exchange only ever raises the stored value.
namespace {
constexpr float kInputSignalFloor = 0.004f; // about -48 dBFS: above an idle interface's noise
}

void AudioEngine::storeInputPeaks(int channels, int numSamples) noexcept {
    for (int channel = 0; channel < channels && channel < (int)inputPeaks_.size(); ++channel) {
        const float peak = deviceInputSnapshot_.getMagnitude(channel, 0, numSamples);
        if (peak >= kInputSignalFloor)
            inputSignalCounts_[(std::size_t)channel].fetch_add(1, std::memory_order_relaxed);
        auto& slot = inputPeaks_[(std::size_t)channel];
        float previous = slot.load(std::memory_order_relaxed);
        while (peak > previous && !slot.compare_exchange_weak(previous, peak, std::memory_order_relaxed)) {
        }
    }
}

float AudioEngine::readInputPeak(int channel) noexcept {
    if (!isInputChannelActive(channel))
        return 0.0f;
    const int packed = inputChannelToSnapshot_[(std::size_t)channel].load(std::memory_order_relaxed);
    return inputPeaks_[(std::size_t)packed].exchange(0.0f, std::memory_order_relaxed);
}

std::uint32_t AudioEngine::getInputSignalCount(int channel) const noexcept {
    if (!isInputChannelActive(channel))
        return 0;
    const int packed = inputChannelToSnapshot_[(std::size_t)channel].load(std::memory_order_relaxed);
    return inputSignalCounts_[(std::size_t)packed].load(std::memory_order_relaxed);
}

// The running device answers for itself; any other device is created (not opened) just to count its inputs, once
// per name, since that is a driver query the side pane may ask for often.
int AudioEngine::countDeviceInputs(const juce::String& deviceName) {
    if (deviceName.isEmpty())
        return 0;
    // A device opened for output only reports no input names, so a zero here still falls through to the probe.
    if (auto* device = deviceManager.getCurrentAudioDevice(); device != nullptr && device->getName() == deviceName)
        if (const int count = device->getInputChannelNames().size(); count > 0)
            return count;
    if (const auto cached = deviceInputCountCache_.find(deviceName); cached != deviceInputCountCache_.end())
        return cached->second;
    int count = 0;
    if (auto* type = deviceManager.getCurrentDeviceTypeObject()) {
        const std::unique_ptr<juce::AudioIODevice> probe(type->createDevice({}, deviceName));
        if (probe != nullptr)
            count = probe->getInputChannelNames().size();
    }
    deviceInputCountCache_[deviceName] = count;
    return count;
}

AudioEngine::AudioInputInfo AudioEngine::getAudioInputInfo() {
    AudioInputInfo info;
    info.hosted = isHosted();
    info.activeInputs = std::min(deviceInputChannelCount_.load(std::memory_order_relaxed),
                                 synth::TransportService::kMaxDeviceInputChannels);
    for (int channel = 0; channel < (int)inputChannelToSnapshot_.size(); ++channel)
        if (isInputChannelActive(channel))
            info.activeMask |= std::uint32_t{1} << channel;
    if (info.hosted) {
        info.deviceInputs = info.activeInputs;
        return info;
    }
    const auto setup = deviceManager.getAudioDeviceSetup();
    info.deviceName = setup.inputDeviceName;
    if (auto* type = deviceManager.getCurrentDeviceTypeObject()) {
        // With inputs on, the open device is the answer. With them off the name may be a default JUCE filled in.
        if (setup.inputChannels.isZero() || info.deviceName.isEmpty())
            info.deviceName = synth::chooseInputDeviceOf(*type, setup.inputDeviceName, setup.outputDeviceName,
                                                         inputLayout_.pickedInput(), *deviceTransports_);
        info.onlyBluetoothInputs = synth::onlyBluetoothInputs(type->getDeviceNames(true), *deviceTransports_);
    }
    info.deviceInputs = std::max(countDeviceInputs(info.deviceName), info.activeInputs);
    info.layout = inputLayout_.slotsFor(deviceManager.getCurrentAudioDeviceType(), info.deviceName, info.deviceInputs);
    return info;
}

// The permission prompt comes first (it is asynchronous on platforms that ask), and the setup is applied only once
// it is granted; the weak reference drops the answer if the engine is gone by then.
void AudioEngine::enableDeviceInputs() {
    if (isHosted())
        return;
    const auto permission = juce::RuntimePermissions::recordAudio;
    if (!silentAudioDevice_ && juce::RuntimePermissions::isRequired(permission) &&
        !juce::RuntimePermissions::isGranted(permission)) {
        juce::RuntimePermissions::request(permission, [weak = juce::WeakReference<AudioEngine>(this)](bool granted) {
            if (granted && weak != nullptr)
                weak->applyInputEnabledSetup();
        });
        return;
    }
    applyInputEnabledSetup();
}

// Same permission order as enableDeviceInputs(); turning a jack off needs no permission.
void AudioEngine::setDeviceInputsUsed(int firstJack, int numJacks, bool used) {
    if (isHosted() || firstJack < 0 || numJacks < 1 || firstJack + numJacks > synth::kMaxEnabledDeviceInputs)
        return;
    const auto apply = [weak = juce::WeakReference<AudioEngine>(this), firstJack, numJacks, used] {
        if (weak == nullptr)
            return;
        const auto info = weak->getAudioInputInfo();
        const auto setup = weak->deviceManager.getAudioDeviceSetup();
        if (info.deviceName.isNotEmpty())
            weak->deviceManager.setAudioDeviceSetup(
                synth::makeInputJacksToggledSetup(setup, info.deviceName, info.activeMask, firstJack, numJacks, used),
                true);
    };
    const auto permission = juce::RuntimePermissions::recordAudio;
    if (used && !silentAudioDevice_ && juce::RuntimePermissions::isRequired(permission) &&
        !juce::RuntimePermissions::isGranted(permission)) {
        juce::RuntimePermissions::request(permission, [apply](bool granted) {
            if (granted)
                apply();
        });
        return;
    }
    apply();
}

void AudioEngine::noteOpenInterface() {
    if (isHosted())
        return;
    const auto info = getAudioInputInfo();
    inputLayout_.touch(deviceManager.getCurrentAudioDeviceType(), info.deviceName);
}

// Saves the open output device's rate, buffer size and output channels for the next time the user picks it. Keyed by
// the output device: the rate and the outputs belong to it, and a separate input device follows its rate.
void AudioEngine::rememberOpenDeviceSettings() {
    if (isHosted() || deviceManager.getCurrentAudioDevice() == nullptr)
        return;
    const auto setup = deviceManager.getAudioDeviceSetup();
    inputLayout_.setDeviceSettings(
        deviceManager.getCurrentAudioDeviceType(), setup.outputDeviceName,
        {setup.sampleRate, setup.bufferSize, (juce::uint32)setup.outputChannels.getBitRangeAsInt(0, 32)});
}

// Returns JUCE's error text, empty on success. The device restarts with the new channel mask, which re-runs
// audioDeviceAboutToStart (and so the input map and the format-change path) like any other device change.
juce::String AudioEngine::applyInputEnabledSetup() {
    auto* type = deviceManager.getCurrentDeviceTypeObject();
    if (type == nullptr)
        return "No audio device";
    const auto setup = deviceManager.getAudioDeviceSetup();
    const auto inputDevice = synth::chooseInputDeviceOf(*type, setup.inputDeviceName, setup.outputDeviceName,
                                                        inputLayout_.pickedInput(), *deviceTransports_);
    if (inputDevice.isEmpty())
        return "No input device";
    return deviceManager.setAudioDeviceSetup(
        synth::makeInputEnabledSetup(setup, inputDevice, countDeviceInputs(inputDevice)), true);
}

// When the open device goes away, the manager opens the system's defaults with as many inputs as before, which can be
// the headphones' microphone. That is told apart from a choice by the manager's explicit state, which still names the
// device that left. The replacement is not marked as chosen either, so the state keeps naming it for the next launch.
// With only Bluetooth microphones left the inputs go off: playback matters more than an input nobody asked for.
void AudioEngine::replaceFallbackBluetoothInput() {
    auto* type = deviceManager.getCurrentDeviceTypeObject();
    const auto chosen = deviceManager.createStateXml();
    const auto setup = deviceManager.getAudioDeviceSetup();
    const auto& open = setup.inputDeviceName;
    if (type == nullptr || chosen == nullptr || setup.inputChannels.isZero() || open.isEmpty() ||
        open == inputLayout_.pickedInput() || !deviceTransports_->isBluetooth(open))
        return;
    if (open == chosen->getStringAttribute("audioInputDeviceName", chosen->getStringAttribute("audioDeviceName")))
        return;

    const auto wired =
        synth::chooseInputDeviceOf(*type, open, setup.outputDeviceName, inputLayout_.pickedInput(), *deviceTransports_);
    if (wired.isNotEmpty() && !deviceTransports_->isBluetooth(wired) &&
        deviceManager
            .setAudioDeviceSetup(synth::makeInputEnabledSetup(setup, wired, countDeviceInputs(wired)),
                                 /*treatAsChosenDevice*/ false)
            .isEmpty())
        return;
    deviceManager.setAudioDeviceSetup(synth::makeInputEnabledSetup(setup, {}, 0), /*treatAsChosenDevice*/ false);
}
