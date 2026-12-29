#include "ShapeSaveFlow.h"
#include "Modules/Lfo/LfoCustomWave.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "ShapeSavePrompts.h"

namespace synth::ui {

using synth::LfoCustomWave;
using synth::shapes::ShapeKind;
using synth::shapes::ShapeLibrary;

namespace {

void writeShape(ShapeKind kind, const juce::String& name, const LfoCustomWave& curve, bool replace) {
    const auto result = ShapeLibrary::shared().save(kind, name, curve, replace);
    const bool ok = result == ShapeLibrary::SaveResult::Saved || result == ShapeLibrary::SaveResult::Replaced;
    juce::AccessibilityHandler::postAnnouncement(ok ? "Saved shape " + name : "Could not save shape " + name,
                                                 juce::AccessibilityHandler::AnnouncementPriority::medium);
}

// An empty name asks again rather than saving nothing; a name already saved asks before it is replaced.
void finishSave(ShapeKind kind, const juce::String& typed, const LfoCustomWave& curve) {
    const auto name = ShapeLibrary::sanitiseName(typed);
    if (name.isEmpty()) {
        askShapeName({}, "Give the shape a name.",
                     [kind, curve](juce::String again) { finishSave(kind, again, curve); });
        return;
    }
    if (ShapeLibrary::shared().exists(kind, name)) {
        askShapeReplace(name, [kind, name, curve](bool replace) {
            if (replace)
                writeShape(kind, name, curve, true);
        });
        return;
    }
    writeShape(kind, name, curve, false);
}

} // namespace

void saveShapeAskingForName(ShapeKind kind, const juce::String& suggestedName, const LfoCustomWave& curve) {
    askShapeName(suggestedName, {}, [kind, curve](juce::String typed) { finishSave(kind, typed, curve); });
}

} // namespace synth::ui
