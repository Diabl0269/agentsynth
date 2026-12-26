#include "ModCurvePopover.h"

#include "ModCurveWindow.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotPanelLaunch.h"
#include "UI/Layout/OpenedFrom.h"

namespace synth::ui {

namespace {
struct OpenBox {
    juce::Component::SafePointer<ModDotPanelFrame> frame;
    juce::Component::SafePointer<ModCurveBox> box;
    juce::uint32 attenuverter = 0;
    int knob = -1;               ///< >= 0: `attenuverter` is a Macros bank and this is the knob
    bool launchedByTest = false; ///< a test launcher owns the box; there is no frame
};

OpenBox& openBox() {
    static OpenBox open;
    return open;
}

void forgetIfGone() {
    auto& open = openBox();
    if (open.box == nullptr || (open.frame == nullptr && !open.launchedByTest))
        open = {};
}
} // namespace

namespace test_hooks {
std::function<void(std::unique_ptr<ModCurveBox>, juce::Component&)>& modCurvePopoverLauncherForTest() {
    static std::function<void(std::unique_ptr<ModCurveBox>, juce::Component&)> hook;
    return hook;
}
} // namespace test_hooks

bool isModCurvePopoverOpen() {
    forgetIfGone();
    const auto& open = openBox();
    if (open.launchedByTest)
        return open.box != nullptr;
    return open.frame != nullptr && !open.frame->isClosing();
}

juce::AudioProcessorGraph::NodeID openModCurvePopoverFor() {
    return juce::AudioProcessorGraph::NodeID(isModCurvePopoverOpen() ? openBox().attenuverter : 0u);
}

ModCurveBox* openModCurveBox() { return isModCurvePopoverOpen() ? openBox().box.getComponent() : nullptr; }

void closeModCurvePopover() {
    forgetIfGone();
    if (openBox().launchedByTest)
        openBox() = {};
    else if (auto* frame = openBox().frame.getComponent())
        frame->close();
}

bool modCurvePopoverContains(juce::Point<int> screenPoint) {
    forgetIfGone();
    auto* frame = openBox().frame.getComponent();
    return frame != nullptr && frame->getScreenBounds().contains(screenPoint);
}

void tickModCurvePopover() {
    if (auto* box = openModCurveBox())
        box->tick();
}

ModDotPanelFrame* openModCurvePopover(GraphEditor& editor, juce::AudioProcessorGraph::NodeID attenuverter,
                                      juce::Component& anchor, juce::Rectangle<int> anchorScreenBounds,
                                      bool anchorIsRegion) {
    return openModCurvePopover(editor, std::make_shared<ModCurveEditTarget>(editor, attenuverter), anchor,
                               anchorScreenBounds, anchorIsRegion);
}

ModDotPanelFrame* openModCurvePopover(GraphEditor& editor, std::shared_ptr<ModCurveEditTarget> target,
                                      juce::Component& anchor, juce::Rectangle<int> anchorScreenBounds,
                                      bool anchorIsRegion) {
    // Opening again while the first fades out cuts that fade short; opening while it is open replaces it.
    if (auto* old = openBox().frame.getComponent(); old != nullptr) {
        if (!old->isClosing())
            old->close();
        old->finishClosingNow();
    }
    openBox() = {};

    if (target == nullptr || !target->exists())
        return nullptr;
    const auto attenuverter = target->attenuverterId();
    auto box = std::make_unique<ModCurveBox>(target, ModCurvePresetStore::app());
    const juce::Component::SafePointer<juce::Component> anchorSafe(&anchor);
    const juce::Component::SafePointer<GraphEditor> editorSafe(&editor);
    // Opened from the canvas, not the chip: a chip in a panel or the matrix has no route to the app's shortcuts.
    // The chip can sit in a mod dot panel, which is gone by then: the card control that opened that panel is not.
    auto* panelOpener = openerAround(anchor);
    const juce::Component::SafePointer<juce::Component> openedBy(panelOpener != nullptr ? panelOpener : &anchor);
    box->onEnlarge = [target, editorSafe, openedBy] {
        closeModCurvePopover();
        openModCurveWindow(target, editorSafe.getComponent(), openedBy.getComponent());
    };
    box->onClose = [] { closeModCurvePopover(); };

    if (auto& launcher = test_hooks::modCurvePopoverLauncherForTest()) {
        const juce::Component::SafePointer<ModCurveBox> launched(box.get());
        launcher(std::move(box), anchor);
        openBox() = {nullptr, launched, attenuverter.uid, target->knobIndex(), true};
        return nullptr;
    }

    auto* boxPtr = box.get();
    ModDotPanelLaunch options;
    options.appProperties = editor.getModDot().host.appProperties;
    options.anchorIsRegion = anchorIsRegion;
    // A menu or the name prompt opened from the box is modal: a press in it is not "outside" the box.
    options.keepOpenOnOutsideClick = [] {
        return juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0;
    };
    auto* frame = launchInFrame(std::move(box), anchor, anchorScreenBounds, options);
    openBox() = {frame, boxPtr, attenuverter.uid, target->knobIndex()};

    auto closed = frame->onClosed;
    frame->onClosed = [closed, anchorSafe] {
        if (closed)
            closed();
        juce::MessageManager::callAsync([anchorSafe] {
            if (anchorSafe != nullptr && anchorSafe->isShowing())
                anchorSafe->grabKeyboardFocus();
        });
    };
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ModCurveBox>(boxPtr)] {
        if (safe != nullptr)
            safe->focusFirstControl();
    });
    return frame;
}

bool toggleModCurvePopover(GraphEditor& editor, juce::AudioProcessorGraph::NodeID attenuverter, juce::Component& anchor,
                           juce::Rectangle<int> anchorScreenBounds, bool anchorIsRegion) {
    // The frame leaves a press on its own anchor alone, so the owner's click lands here with the box still open.
    if (isModCurvePopoverOpen() && openModCurvePopoverFor() == attenuverter && openBox().knob < 0) {
        closeModCurvePopover();
        return false;
    }
    openModCurvePopover(editor, attenuverter, anchor, anchorScreenBounds, anchorIsRegion);
    return true;
}

bool toggleModCurvePopover(GraphEditor& editor, const std::shared_ptr<ModCurveEditTarget>& target,
                           juce::Component& anchor, juce::Rectangle<int> anchorScreenBounds, bool anchorIsRegion) {
    if (target == nullptr)
        return false;
    if (isModCurvePopoverOpen() && openModCurvePopoverFor() == target->attenuverterId() &&
        openBox().knob == target->knobIndex()) {
        closeModCurvePopover();
        return false;
    }
    openModCurvePopover(editor, target, anchor, anchorScreenBounds, anchorIsRegion);
    return true;
}

void wireModCurveChip(ModCurveChip& chip, GraphEditor& editor, std::shared_ptr<ModCurveEditTarget> target,
                      const juce::String& sourceName) {
    chip.setTarget(target, sourceName);
    chip.onClick = [&chip, &editor, target] {
        toggleModCurvePopover(editor, target, chip, chip.getScreenBounds(), false);
    };
}

void wireModCurveChip(ModCurveChip& chip, GraphEditor& editor, juce::AudioProcessorGraph::NodeID attenuverter,
                      const juce::String& sourceName) {
    auto target = std::make_shared<ModCurveEditTarget>(editor, attenuverter);
    chip.setTarget(target, sourceName);
    chip.onClick = [&chip, &editor, attenuverter] {
        toggleModCurvePopover(editor, attenuverter, chip, chip.getScreenBounds(), false);
    };
}

} // namespace synth::ui
