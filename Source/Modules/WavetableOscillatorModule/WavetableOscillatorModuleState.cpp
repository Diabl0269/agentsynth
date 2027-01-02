// WavetableOscillatorModuleState.cpp -- where a loaded table comes from and how it is kept: the saved state, reading a
// file (now, or deferred while a project opens), a formula, and the folder browser.
#include "Modules/ModuleFileStateKeys.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/RestingValue.h"
#include "Project/DeferredAssetLoads.h"
#include "WavetableFormulaTable.h"
#include "WavetableOscillatorModule.h"

void WavetableOscillatorModule::getStateInformation(juce::MemoryBlock& destData) {
    juce::ValueTree state("ModuleState");
    for (auto* param : getParameters())
        if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            if (hasSnapshots() || !isSnapParam(p->paramID))
                state.setProperty(p->paramID, synth::restingValueOf(*p), nullptr);
    if (hasSnapshots())
        state.setProperty(synth::kSnapshotsNodeKey, juce::JSON::toString(getSnapshots()->toVar(), true), nullptr);

    state.setProperty(synth::module_file_keys::kWavetableFile,
                      getExtraState().getProperty(synth::module_file_keys::kWavetableFile, {}).toString(), nullptr);
    state.setProperty(synth::module_file_keys::kWavetableFolder, wavetableFolder.getFullPathName(), nullptr);
    state.setProperty(synth::module_file_keys::kWavetableFormula, formulaText_, nullptr);
    if (drawnTable_ != nullptr)
        state.setProperty(synth::module_file_keys::kWavetableDrawn, juce::JSON::toString(drawnState_, true), nullptr);
    copyXmlToBinary(*state.createXml(), destData);
}

// A restored file that could not be read (an unplugged drive) is still the one to save, until another one loads.
juce::var WavetableOscillatorModule::getExtraState() const {
    const juce::File file =
        pendingFile == juce::File() && missingFile != juce::File() ? missingFile : getWavetableFile();
    if (file == juce::File() && wavetableFolder == juce::File() && formulaText_.isEmpty() && drawnTable_ == nullptr)
        return {};
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    if (file != juce::File())
        state->setProperty(synth::module_file_keys::kWavetableFile, file.getFullPathName());
    if (wavetableFolder != juce::File())
        state->setProperty(synth::module_file_keys::kWavetableFolder, wavetableFolder.getFullPathName());
    if (formulaText_.isNotEmpty())
        state->setProperty(synth::module_file_keys::kWavetableFormula, formulaText_);
    if (drawnTable_ != nullptr)
        state->setProperty(synth::module_file_keys::kWavetableDrawn, drawnState_);
    return juce::var(state.get());
}

// The file loads BEFORE the folder is set: setWavetableFolder places the < > cursor on whichever
// folder entry matches the loaded table, so a folder set first would leave the cursor at -1 on
// every project open, undo and collect. A state without a formula (a void one above all, the undo of the first
// formula) takes the one playing away.
void WavetableOscillatorModule::setExtraState(const juce::var& state) {
    missingFile = juce::File();
    restoreFormula(state.getProperty(synth::module_file_keys::kWavetableFormula, {}).toString());
    restoreDrawnTable(state.getProperty(synth::module_file_keys::kWavetableDrawn, {}));
    if (auto* obj = state.getDynamicObject()) {
        const juce::String path = obj->getProperty(synth::module_file_keys::kWavetableFile).toString();
        if (path.isNotEmpty() && !deferWavetableLoad(juce::File(path)) && !loadWavetableFile(juce::File(path)))
            missingFile = juce::File(path);

        const juce::String folder = obj->getProperty(synth::module_file_keys::kWavetableFolder).toString();
        if (folder.isNotEmpty())
            setWavetableFolder(juce::File(folder));
    }
}

// Applied by AIStateMapper after a node's params: a stored node (project, preset or patch) with no Detune, Blend, Width
// or Rand keeps the legacy values instead of the new module defaults. A model-authored node was never stored, so it
// keeps the current defaults for any of them it leaves out.
void WavetableOscillatorModule::applyStoredParamDefaults(const juce::NamedValueSet& storedParams, bool trusted) {
    restorePitchKey([&](const char* key) { return storedParams.contains(key); });
    if (!trusted)
        return;
    synth::restoreLegacyUnisonDefaults([&](const char* key) { return storedParams.contains(key); }, *detuneParam,
                                       *blendParam, *widthParam, *randomPhaseParam);
}

void WavetableOscillatorModule::setStateInformation(const void* data, int sizeInBytes) {
    auto xmlState = getXmlFromBinary(data, sizeInBytes);
    if (xmlState == nullptr || !xmlState->hasTagName("ModuleState"))
        return;

    const juce::ValueTree state = juce::ValueTree::fromXml(*xmlState);

    // Restore the file first: loadWavetableFile() never touches parameters, so the
    // "table" choice restored below stays authoritative. It reads importModeParam, which
    // the loop below has not restored yet — so re-import once the parameters are in.
    const juce::String path = state.getProperty(synth::module_file_keys::kWavetableFile, juce::String()).toString();

    const synth::ModuleSnapshots::ScopedRestore restore(getSnapshots());
    getSnapshots()->fromVar(juce::JSON::parse(state.getProperty(synth::kSnapshotsNodeKey).toString()));
    for (auto* param : getParameters())
        if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            if (state.hasProperty(p->paramID))
                param->setValue((float)state.getProperty(p->paramID));

    // A state saved before the current unison defaults has no key for them and keeps the sound it had.
    const auto stored = [&](const char* key) { return state.hasProperty(key); };
    restorePitchKey(stored);
    synth::restoreLegacyUnisonDefaults(stored, *detuneParam, *blendParam, *widthParam, *randomPhaseParam);

    missingFile = juce::File();
    restoreFormula(state.getProperty(synth::module_file_keys::kWavetableFormula, juce::String()).toString());
    restoreDrawnTable(juce::JSON::parse(state.getProperty(synth::module_file_keys::kWavetableDrawn, {}).toString()));
    if (path.isNotEmpty() && !loadWavetableFile(juce::File(path)))
        missingFile = juce::File(path);

    // The folder goes last, for the same cursor reason as setExtraState.
    const juce::String folder = state.getProperty(synth::module_file_keys::kWavetableFolder, juce::String()).toString();
    if (folder.isNotEmpty())
        setWavetableFolder(juce::File(folder));
}

juce::File WavetableOscillatorModule::getWavetableFile() const {
    if (pendingFile != juce::File())
        return pendingFile;
    if (formulaText_.isNotEmpty() || drawnTable_ != nullptr)
        return {}; // the table a long formula replaces may still be the file's
    return messageLoadedTable != nullptr ? juce::File(messageLoadedTable->sourcePath) : juce::File();
}

// A file of whole kFrameSize frames splits into them (the Serum convention), anything shorter is one cycle resampled to
// kFrameSize; at most kMaxFrames evenly spaced frames are kept, so a 256-frame file still spans the whole morph range.
bool WavetableOscillatorModule::loadWavetableFile(const juce::File& file) {
    ++fileLoadSerial; // a decode still pending for an earlier file no longer applies
    pendingFile = juce::File();
    auto table = decodeWavetableFile(file, currentImportMode());
    if (table == nullptr)
        return false;
    missingFile = juce::File();
    pendingFormula->cancel();
    formulaText_.clear();
    forgetDrawnTable();
    messageLoadedTable = table;
    publishLoadedTable(std::move(table));
    return true;
}

// Inside a project open on screen (DeferredAssetLoads::active()) the file is read and built on a worker and installed
// here later, unless a newer load request came in since (the serial moved) or the module is gone. The pending file is
// what getWavetableFile() reports meanwhile, so a save, an undo snapshot and the folder cursor all see it.
bool WavetableOscillatorModule::deferWavetableLoad(const juce::File& file) {
    auto* loads = synth::DeferredAssetLoads::active();
    if (loads == nullptr)
        return false;
    const int serial = ++fileLoadSerial;
    pendingFile = file;
    const auto mode = currentImportMode();
    juce::WeakReference<WavetableOscillatorModule> self(this);
    loads->enqueue(synth::DeferredAssetLoads::Kind::Wavetable, this, [self, serial, file, mode] {
        auto table = decodeWavetableFile(file, mode);
        return synth::DeferredAssetLoads::Install([self, serial, table, file] {
            auto* module = self.get();
            if (module == nullptr || module->fileLoadSerial != serial)
                return;
            module->pendingFile = juce::File();
            module->missingFile = table == nullptr ? file : juce::File();
            if (table == nullptr)
                return;
            module->pendingFormula->cancel();
            module->formulaText_.clear();
            module->forgetDrawnTable();
            module->messageLoadedTable = table;
            module->publishLoadedTable(table);
        });
    });
    return true;
}

// A formula replaces the file as a file replaces it: whatever was loading or missing no longer applies. While a long
// one's table is being made the oscillator plays what it played: the caller picks "Loaded File" right after, so a table
// picked in the menu becomes the loaded one for that time, and an oscillator that had nothing loaded stays silent.
void WavetableOscillatorModule::setFormula(const synth::shapes::ShapeFormula& formula) {
    ++fileLoadSerial;
    pendingFile = missingFile = juce::File();
    folderIndex = -1;
    formulaText_ = formula.getText();
    forgetDrawnTable();
    // A bounce that a host starts on its own thread needs the sound now; the display's copy waits for the message
    // thread.
    const auto arrived = [this](TablePtr finished) {
        if (juce::MessageManager::existsAndIsCurrentThread())
            installFormulaTable(std::move(finished));
        else
            publishLoadedTable(std::move(finished));
    };
    const auto playUntilThen = [this] {
        if (const int choice = tableParam->getIndex(); choice != kLoadedTableChoice)
            installFormulaTable(builtInTables()[(size_t)juce::jlimit(0, kNumBuiltIns - 1, choice)]);
        else if (messageLoadedTable == nullptr)
            installFormulaTable(TableBuilder::allocate(1, {}, {}));
    };
    if (auto table = pendingFormula->start(formula, this, playUntilThen, arrived))
        installFormulaTable(std::move(table));
}

void WavetableOscillatorModule::finishBackgroundWork() { pendingFormula->finish(); }

void WavetableOscillatorModule::installFormulaTable(TablePtr table) {
    messageLoadedTable = table;
    publishLoadedTable(std::move(table));
}

// Text that no longer reads counts as none. The audio thread cannot be handed "no table", so it gets the one it falls
// back to when nothing is loaded.
void WavetableOscillatorModule::restoreFormula(const juce::String& text) {
    using synth::shapes::ShapeFormula;
    if (text == formulaText_)
        return;
    if (const auto parsed = ShapeFormula::parse(text, ShapeFormula::Variables::xAndW); parsed.formula.has_value()) {
        setFormula(*parsed.formula);
        return;
    }
    if (formulaText_.isEmpty())
        return;
    pendingFormula->cancel();
    formulaText_.clear();
    messageLoadedTable.reset();
    publishLoadedTable(builtInTables()[0]);
}

WavetableOscillatorModule::TablePtr WavetableOscillatorModule::decodeWavetableFile(const juce::File& file,
                                                                                   ImportMode mode) {
    if (!file.existsAsFile())
        return nullptr;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->numChannels == 0 || reader->lengthInSamples <= 0)
        return nullptr;

    // Cap the read so a pathological file cannot exhaust memory.
    const juce::int64 maxRead = (juce::int64)kMaxFrames * 8 * kFrameSize;
    const int numSamples = (int)std::min<juce::int64>(reader->lengthInSamples, maxRead);

    juce::AudioBuffer<float> raw(1, numSamples);
    raw.clear();
    if (!reader->read(&raw, 0, numSamples, 0, true, reader->numChannels > 1))
        return nullptr;

    return buildTableFromSamples(raw.getReadPointer(0), numSamples, file.getFileNameWithoutExtension(),
                                 file.getFullPathName(), mode);
}

void WavetableOscillatorModule::setWavetableFolder(const juce::File& folder) {
    wavetableFolder = folder;
    folderEntries.clear();
    folderIndex = -1;

    if (!folder.isDirectory())
        return;

    for (const auto& entry : juce::RangedDirectoryIterator(folder, /*isRecursive*/ false, "*", juce::File::findFiles)) {
        const juce::File f = entry.getFile();
        if (isSupportedWavetableFile(f))
            folderEntries.add(f);
    }

    // Stable, human-readable ordering so next/prev walks the folder the way a file
    // browser shows it rather than in whatever order the OS enumerated.
    folderEntries.sort();

    // If the currently loaded file lives in this folder, start the cursor on it.
    const juce::File loaded = getWavetableFile();
    for (int i = 0; i < folderEntries.size(); ++i)
        if (folderEntries[i] == loaded)
            folderIndex = i;
}

bool WavetableOscillatorModule::selectWavetableAt(int index) {
    if (!juce::isPositiveAndBelow(index, folderEntries.size()))
        return false;
    if (!loadWavetableFile(folderEntries[index]))
        return false;
    folderIndex = index;
    return true;
}

bool WavetableOscillatorModule::stepWavetable(int delta) {
    const int count = folderEntries.size();
    if (count == 0 || delta == 0)
        return false;

    // Start from the current entry (or before the first one, so "next" lands on 0).
    int index = folderIndex;
    for (int attempt = 0; attempt < count; ++attempt) {
        index = ((index + delta) % count + count) % count;
        if (selectWavetableAt(index))
            return true;
    }
    return false;
}
