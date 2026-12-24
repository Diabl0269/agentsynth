// ShapeListEditorLibrary.cpp -- how the shape window meets the shape library: the Pick shape menu that lists it, a
// library shape dropped on a chip, and Save shape.
#include "ShapeListEditor.h"
#include "ShapePicker.h"
#include "ShapeSavePrompts.h"
#include <algorithm>

namespace synth::ui {

using synth::shapes::LibraryShape;
using synth::shapes::ShapeKind;
using synth::shapes::ShapeLibrary;

std::optional<ShapeKind> ShapeListEditor::libraryKind() const {
    return synth::shapes::kindFromWord(adapter_->getPreferenceKind());
}

// A factory shape that is already a built-in entry (the vowels, the ramps) is left out, so no curve is listed twice.
std::vector<ShapeStartFrom> ShapeListEditor::startFromEntries(int* builtInCount, int* savedCount) const {
    auto entries = adapter_->getStartFrom();
    const int builtIn = (int)entries.size();
    int saved = 0;
    if (const auto kind = libraryKind()) {
        const auto& library = ShapeLibrary::shared();
        for (auto& shape : library.userShapes(*kind)) {
            entries.push_back({shape.name, shape.curve});
            ++saved;
        }
        for (auto& shape : ShapeLibrary::factoryShapes(*kind)) {
            const bool known = std::any_of(entries.begin(), entries.begin() + builtIn,
                                           [&](const ShapeStartFrom& e) { return e.curve == shape.curve; });
            if (!known)
                entries.push_back({shape.name, shape.curve});
        }
    }
    if (builtInCount != nullptr)
        *builtInCount = builtIn;
    if (savedCount != nullptr)
        *savedCount = saved;
    return entries;
}

// Each row carries its curve, so a library that changes while the menu is open cannot shift what a row stamps. The
// rows are the shared shape picker's: a thumbnail, the name and a badge (Yours for a saved shape, Factory otherwise).
void ShapeListEditor::openPickShapeMenu() {
    juce::PopupMenu menu;
    juce::Component::SafePointer<ShapeListEditor> safe(this);
    int builtIn = 0;
    int savedCount = 0;
    const auto entries = startFromEntries(&builtIn, &savedCount);
    for (int i = 0; i < (int)entries.size(); ++i) {
        if (i == builtIn && savedCount > 0) {
            menu.addSeparator();
            menu.addSectionHeader("Your shapes");
        } else if (i == builtIn + savedCount && i > 0 && libraryKind().has_value()) {
            menu.addSeparator();
            menu.addSectionHeader("Factory shapes");
        }
        const bool isSaved = i >= builtIn && i < builtIn + savedCount;
        const ShapePickerEntry row{entries[(size_t)i].name, entries[(size_t)i].curve,
                                   isSaved ? BadgeKind::Yours : BadgeKind::Factory, std::nullopt};
        addShapePickerItem(menu, row, [safe, isSaved](const ShapePickerEntry& picked) {
            if (safe == nullptr)
                return;
            safe->stampCurveOnSelected(picked.curve);
            safe->noteStartFromUsed(picked.name, picked.curve, isSaved);
        });
    }
    showMenuNow(menu, pickShapeButton_);
}

// The library entry a Pick shape item came from (a saved shape by name; a built-in or factory one by name and curve),
// so Used recently lists it. A built-in curve with no library twin is not a library shape and notes nothing.
void ShapeListEditor::noteStartFromUsed(const juce::String& name, const LfoCustomWave& curve, bool saved) {
    const auto kind = libraryKind();
    if (!kind.has_value())
        return;
    auto& library = ShapeLibrary::shared();
    if (saved) {
        if (const auto shape = library.find(*kind, false, name))
            library.noteUsed(*shape);
        return;
    }
    for (const auto& shape : ShapeLibrary::factoryShapes(*kind))
        if (shape.name.equalsIgnoreCase(name) && shape.curve == curve) {
            library.noteUsed(shape);
            return;
        }
}

void ShapeListEditor::stampCurveOnSelected(const LfoCustomWave& curve) {
    if (refuseWithoutShape())
        return;
    edit([&](std::vector<ShapeItem>& shapes) { shapes[(size_t)selected_].curve = curve; });
}

void ShapeListEditor::stampLibraryShape(int index, const LibraryShape& shape) {
    if (index < 0 || index >= (int)shapes_.size() || !acceptsLibraryShape(shape.kind))
        return;
    edit([&](std::vector<ShapeItem>& shapes) { shapes[(size_t)index].curve = shape.curve; });
    setSelected(index);
}

// The new shape takes the dropped curve and the library shape's name in the add's own undo step.
void ShapeListEditor::dropLibraryShape(const LibraryShape& shape, int dot, juce::Point<float> at) {
    if (!acceptsLibraryShape(shape.kind))
        return;
    if (dot >= 0) {
        stampLibraryShape(dot, shape);
        return;
    }
    const int added = controller_.addShapeAt(at.x, at.y, [&shape](ShapeItem& item) {
        item.curve = shape.curve;
        item.name = shape.name;
    });
    if (added < 0)
        showStatus("No room for another shape");
}

void ShapeListEditor::saveSelectedShape() {
    if (!libraryKind().has_value() || refuseWithoutShape())
        return;
    juce::Component::SafePointer<ShapeListEditor> safe(this);
    const auto curve = shapes_[(size_t)selected_].curve;
    askShapeName(shapes_[(size_t)selected_].name, {}, [safe, curve](juce::String typed) {
        if (safe != nullptr)
            safe->finishSave(typed, curve);
    });
}

// An empty name asks again rather than saving nothing; a name already saved asks before it is replaced.
void ShapeListEditor::finishSave(const juce::String& typed, const LfoCustomWave& curve) {
    const auto kind = libraryKind();
    const auto name = ShapeLibrary::sanitiseName(typed);
    juce::Component::SafePointer<ShapeListEditor> safe(this);
    if (name.isEmpty()) {
        askShapeName({}, "Give the shape a name.", [safe, curve](juce::String again) {
            if (safe != nullptr)
                safe->finishSave(again, curve);
        });
        return;
    }
    if (kind.has_value() && ShapeLibrary::shared().exists(*kind, name)) {
        askShapeReplace(name, [safe, name, curve](bool replace) {
            if (replace && safe != nullptr)
                safe->writeShape(name, curve, true);
        });
        return;
    }
    writeShape(name, curve, false);
}

void ShapeListEditor::writeShape(const juce::String& name, const LfoCustomWave& curve, bool replace) {
    const auto kind = libraryKind();
    if (!kind.has_value())
        return;
    const auto result = ShapeLibrary::shared().save(*kind, name, curve, replace);
    const bool ok = result == ShapeLibrary::SaveResult::Saved || result == ShapeLibrary::SaveResult::Replaced;
    juce::AccessibilityHandler::postAnnouncement(ok ? "Saved shape " + name : "Could not save shape " + name,
                                                 juce::AccessibilityHandler::AnnouncementPriority::medium);
}

} // namespace synth::ui
