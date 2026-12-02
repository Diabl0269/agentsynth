// Concern: the multi-core render switch on the engine (the worker path itself lives in TrackWorkerRender).
#include "AudioEngine.h"
#include "AudioEngine/TrackWorkerRender.h"

// The engine starts with none; the app applies the Render cores setting (Auto by default). Only the standalone device
// callback ever renders through the workers (renderPass checks renderingDeviceBlock_), so a bounce or a hosted block
// keeps JUCE's single-thread graph and its byte-identical output. Switching while a device runs swaps the pool and plan
// in with the device still running.
void AudioEngine::setTrackWorkerCount(int workers) { trackWorkers_->setWorkerCount(workers, mainProcessorGraph); }

int AudioEngine::getTrackWorkerCount() const noexcept { return trackWorkers_->workerCount(); }

bool AudioEngine::isTrackWorkerRenderActive() const noexcept { return trackWorkers_->isActive(); }

void AudioEngine::setTrackWorkerIdleSpinMicros(int micros) noexcept { trackWorkers_->setIdleSpinMicros(micros); }

std::uint64_t AudioEngine::getTrackWorkerBlocksRendered() const noexcept { return trackWorkers_->blocksRendered(); }

// How many worker plans have been installed (device starts, count changes, graph edits); tests wait on it.
int AudioEngine::getTrackWorkerPlansBuilt() const noexcept { return trackWorkers_->plansBuilt(); }
