// Concern: the test-mode `testInput` command. It reads a WAV file on the message thread, mixes it to one channel at the
// silent device's rate and hands it to the device, whose audio thread copies it into the input channel block by block.

#include "TestMode/TestModeTestInput.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/SilentAudioDevice.h"
#include "MainComponent/MainComponent.h"
#include "TestMode/TestModeComponents.h"

namespace synth::testmode {

namespace {

constexpr double kMaxSeconds = 600.0;

SilentAudioIODevice* testInputDevice() {
    if (auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow()))
        if (auto* mc = dynamic_cast<MainComponent*>(window->getContentComponent()))
            return dynamic_cast<SilentAudioIODevice*>(mc->getAudioEngine().getDeviceManager().getCurrentAudioDevice());
    return nullptr;
}

juce::var describe(const SilentAudioIODevice& device, double durationSec) {
    const auto state = device.testInputState();
    auto* input = new juce::DynamicObject();
    input->setProperty("playing", state.playing);
    input->setProperty("positionSec", state.positionSec);
    auto* o = new juce::DynamicObject();
    o->setProperty("testInput", juce::var(input));
    if (durationSec >= 0.0)
        o->setProperty("durationSec", durationSec);
    return juce::var(o);
}

// The file's channels averaged into one, at `rate`. Empty with `error` set when the file cannot be read.
std::vector<float> loadMono(const juce::File& file, double rate, juce::String& error) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels == 0) {
        error = "testInput cannot read " + file.getFullPathName() + " as audio";
        return {};
    }
    if ((double)reader->lengthInSamples > kMaxSeconds * reader->sampleRate) {
        error = "testInput file is longer than " + juce::String((int)kMaxSeconds) + " seconds";
        return {};
    }
    const int length = (int)reader->lengthInSamples;
    juce::AudioBuffer<float> source((int)reader->numChannels, length);
    reader->read(&source, 0, length, 0, true, true);
    std::vector<float> mono((size_t)length, 0.0f);
    for (int channel = 0; channel < source.getNumChannels(); ++channel)
        juce::FloatVectorOperations::add(mono.data(), source.getReadPointer(channel), length);
    juce::FloatVectorOperations::multiply(mono.data(), 1.0f / (float)source.getNumChannels(), length);
    if (reader->sampleRate == rate)
        return mono;
    const int outLength = (int)std::ceil((double)length * rate / reader->sampleRate);
    std::vector<float> resampled((size_t)outLength, 0.0f);
    juce::LagrangeInterpolator interpolator;
    interpolator.process(reader->sampleRate / rate, mono.data(), resampled.data(), outLength);
    return resampled;
}

StepResult load(SilentAudioIODevice& device, const juce::var& args, double& durationSec) {
    const juce::String path = args["file"].toString();
    if (!juce::File::isAbsolutePath(path))
        return StepResult::failed("testInput `file` must be an absolute path (use ${FIXTURES}/... in a scenario)");
    const juce::File file(path);
    if (!file.existsAsFile())
        return StepResult::failed("testInput: no such file " + path);
    const int channel = args.hasProperty("channel") ? (int)args["channel"] : 0;
    if (channel < 0 || channel >= SilentAudioTestInput::kChannels)
        return StepResult::failed("testInput `channel` is 0 or 1");
    juce::String error;
    auto samples = loadMono(file, device.getCurrentSampleRate(), error);
    if (error.isNotEmpty())
        return StepResult::failed(error);
    durationSec = (double)samples.size() / device.getCurrentSampleRate();
    device.feedTestInput(std::move(samples), channel, (bool)args.getProperty("loop", false));
    return StepResult::done();
}

// {file: <absolute WAV path>, channel?: 0|1 (0), loop?: bool (false), wait?: "playing"|"finished"} starts the file on
// the input; {stop: true} ends it; {wait: ...} alone just waits; no argument reports. The reply always has
// `testInput: {playing, positionSec}` (`durationSec` too when a file was loaded). `wait: "playing"` answers once the
// audio thread has started the clip and `"finished"` once it has played to its end (a looping clip never finishes).
StepResult cmdTestInput(const juce::var& args, Scratch& scratch, int attempt) {
    auto* device = testInputDevice();
    if (device == nullptr)
        return StepResult::failed("this launch has no silent audio device");
    if (attempt == 0) {
        double duration = -1.0;
        if ((bool)args.getProperty("stop", false))
            device->stopTestInput();
        else if (args.hasProperty("file")) {
            const auto loaded = load(*device, args, duration);
            if (loaded.state == StepResult::State::failed)
                return loaded;
        }
        scratch.vars->setProperty("duration", duration);
    }
    const auto wait = args.getProperty("wait", {}).toString();
    const auto state = device->testInputState();
    if (wait.isNotEmpty() && wait != "playing" && wait != "finished")
        return StepResult::failed("testInput `wait` is \"playing\" or \"finished\"");
    if ((wait == "playing" && !(state.playing && state.positionSec > 0.0)) || (wait == "finished" && state.playing))
        return StepResult::pending();
    return StepResult::done(describe(*device, (double)scratch.vars->getProperty("duration")));
}

} // namespace

void registerTestInputCommands(CommandTable& table) { table.add("testInput", {cmdTestInput}); }

} // namespace synth::testmode
