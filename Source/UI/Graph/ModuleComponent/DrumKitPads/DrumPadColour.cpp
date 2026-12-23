// DrumPadColour.cpp -- the pad colour picker and its undo step.
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.h"
#include "AppUndoManager.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Chrome/ColourPickerPopup.h"

namespace synth::ui {

int setPadColoursUndoably(AppUndoManager* undo, juce::AudioProcessorGraph* graph, DrumKitModule& kit,
                          const std::vector<int>& pads, std::uint32_t argb) {
    bool any = false;
    for (int i : pads)
        any = any || kit.pad(i).colour != argb;
    if (!any)
        return 0;
    const bool record = undo != nullptr && graph != nullptr;
    if (record)
        undo->captureBeforeState(*graph);
    int changed = 0;
    for (int i : pads)
        changed += kit.setPadColour(i, argb) ? 1 : 0;
    if (record)
        undo->pushSnapshotFromCapture(*graph);
    return changed;
}

namespace {

/** What the picker opened on: the shown colour and each pad's stored one, which a close on that colour puts back, so a
 *  pad on the default colour stays on it. */
struct Opened {
    DrumKitLookup kit;
    std::vector<int> pads;
    std::vector<std::uint32_t> stored;
    juce::Colour shown;
    std::function<void()> changed;

    void restore(DrumKitModule& k) const {
        for (size_t i = 0; i < pads.size(); ++i)
            k.setPadColour(pads[i], stored[i]);
    }
    /** Writes `picked` (or puts the stored colours back) and tells the owner. */
    void preview(juce::Colour picked) const {
        auto* k = kit();
        if (k == nullptr)
            return;
        if (picked.withAlpha(1.0f) == shown)
            restore(*k);
        else
            for (int i : pads)
                k->setPadColour(i, picked.withAlpha(1.0f).getARGB());
        if (changed)
            changed();
    }
};

} // namespace

std::unique_ptr<juce::Component> buildPadColourPicker(DrumKitLookup kit, std::vector<int> pads, AppUndoManager* undo,
                                                      juce::AudioProcessorGraph* graph,
                                                      juce::PropertiesFile* favourites, std::function<void()> changed) {
    auto* k = kit ? kit() : nullptr;
    if (k == nullptr || pads.empty())
        return nullptr;
    auto opened = std::make_shared<Opened>();
    opened->kit = std::move(kit);
    opened->pads = std::move(pads);
    for (int i : opened->pads)
        opened->stored.push_back(k->pad(i).colour);
    opened->shown = padColour(opened->pads.front(), k->pad(opened->pads.front()));
    opened->changed = std::move(changed);
    return std::make_unique<ColourPickerPopup>(
        opened->shown, favourites, [opened](juce::Colour c) { opened->preview(c); },
        [opened, undo, graph](juce::Colour c) {
            auto* current = opened->kit();
            if (current == nullptr)
                return;
            opened->restore(*current); // the undo step starts from what was there before the preview
            if (c.withAlpha(1.0f) != opened->shown)
                setPadColoursUndoably(undo, graph, *current, opened->pads, c.withAlpha(1.0f).getARGB());
            if (opened->changed)
                opened->changed();
        });
}

void addColourEdits(KitRows& rows, DrumKitLookup kit, AppUndoManager* undo, juce::AudioProcessorGraph* graph,
                    juce::PropertiesFile* favourites) {
    rows.makeColourPicker = [kit, undo, graph, favourites](std::vector<int> pads) {
        return buildPadColourPicker(kit, std::move(pads), undo, graph, favourites, {});
    };
    rows.useDefaultColour = [kit, undo, graph](std::vector<int> pads) {
        if (auto* k = kit())
            setPadColoursUndoably(undo, graph, *k, pads, 0);
    };
}

} // namespace synth::ui
