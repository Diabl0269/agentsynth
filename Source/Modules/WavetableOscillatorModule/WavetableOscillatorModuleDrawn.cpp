// WavetableOscillatorModuleDrawn.cpp -- a wavetable drawn by hand as the oscillator's loaded table: playing one, the
// saved copy of it, and reading the playing table back as frames to draw on.
#include "DrawnTable.h"
#include "Modules/ModuleFileStateKeys.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "WavetableFormulaTable.h"
#include "WavetableOscillatorModule.h"

using wavetable::DrawnTable;

// A drawn table replaces a file or a formula as they replace each other. The saved form is made once, here: every undo
// snapshot asks for it.
void WavetableOscillatorModule::setDrawnTable(const DrawnTable& drawn) {
    if (drawn.frames.empty())
        return;
    ++fileLoadSerial;
    pendingFile = missingFile = juce::File();
    folderIndex = -1;
    pendingFormula->cancel();
    formulaText_.clear();
    drawnTable_ = std::make_shared<const DrawnTable>(drawn);
    drawnState_ = drawn.toVar();
    ++drawnSerial_;
    installFormulaTable(wavetable::buildDrawnTable(drawn, "Drawn"));
}

void WavetableOscillatorModule::forgetDrawnTable() {
    drawnTable_.reset();
    drawnState_ = juce::var();
}

// A state that does not read as a table counts as none, as with a formula; the fallback table then plays.
void WavetableOscillatorModule::restoreDrawnTable(const juce::var& state) {
    if (drawnTable_ != nullptr && juce::JSON::toString(state) == juce::JSON::toString(drawnState_))
        return;
    if (const auto drawn = DrawnTable::fromVar(state)) {
        setDrawnTable(*drawn);
        return;
    }
    if (drawnTable_ == nullptr)
        return;
    forgetDrawnTable();
    ++drawnSerial_;
    messageLoadedTable.reset();
    publishLoadedTable(builtInTables()[0]);
}

DrawnTable WavetableOscillatorModule::framesToDrawOn() const {
    const int choice = tableParam->getIndex();
    if (choice == kLoadedTableChoice && drawnTable_ != nullptr)
        return *drawnTable_;
    if (choice != kLoadedTableChoice)
        return DrawnTable::fromTable(*builtInTables()[(size_t)juce::jlimit(0, kNumBuiltIns - 1, choice)], choice);
    if (messageLoadedTable == nullptr)
        return DrawnTable::fromTable(*builtInTables()[0], 0);
    if (messageLoadedTable->numFrames == 1 && formulaText_.isNotEmpty()) {
        DrawnTable one;
        one.frames.push_back(wavetable::DrawnFrame::fromFormula(formulaText_));
        return one;
    }
    return DrawnTable::fromTable(*messageLoadedTable, -1);
}
