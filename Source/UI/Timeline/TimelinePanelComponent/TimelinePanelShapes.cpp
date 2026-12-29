// TimelinePanelShapes.cpp
//
// The Draw tool's shapes: the pen button's shape flyout, the Shift+digit shape keys, the shape-menu key,
// Draw pressed again stepping through the shapes, and the panel-level keys of the lane range (Delete,
// Escape). TimelinePanelComponent is declared in TimelinePanelComponent.h; sibling TimelinePanel*.cpp
// files in this directory hold the rest of the class.

#include "Modules/Lfo/LfoCustomWave.h"
#include "TimelinePanelComponent.h"
#include "TimelineShapePopups.h"
#include "UI/Timeline/EditToolStrip.h"

#include "ShortcutManager/ShortcutManager.h"

namespace synth::ui {

namespace {

juce::String shapeActionIdFor(DrawShape shape) { return "timelineShape" + juce::String(drawShapeName(shape)); }

juce::KeyPress shapeFallbackKey(DrawShape shape) {
    return juce::KeyPress('0' + drawShapeKeyDigit(shape), juce::ModifierKeys::shiftModifier, 0);
}

constexpr const char* kShapeMenuActionId = "timelineShapeMenu";
// Shift on the Draw key.
juce::KeyPress shapeMenuFallbackKey() {
    return juce::KeyPress('0' + editToolKeyDigit(EditTool::Draw), juce::ModifierKeys::shiftModifier, 0);
}

} // namespace

void TimelinePanelComponent::initDrawShapes() {
    shapePopups_ = std::make_unique<TimelineShapePopups>();
    toolStrip_->getPen().onOpenFlyout = [this] { openShapeFlyout(); };
    toolStrip_->getPen().setShape(drawShape_);
    // A hold that opened the flyout and ends over one of its rows picks that row, like a long-press menu.
    toolStrip_->getPen().onHoldReleased = [this](juce::Point<int> screenPoint) {
        if (shapePopups_->flyout != nullptr)
            shapePopups_->flyout->pickAtScreenPoint(screenPoint);
    };
    // One range at a time across the whole timeline: a lane range starting drops the clip range.
    automationLanes_.onLaneRangeChanged = [this] {
        if (automationLanes_.getLaneRange().isActive())
            clipLaneArea_.clearRange();
    };
    // A press anywhere in the clip lanes is a "click elsewhere" for the lane range, a clip range included.
    clipLaneArea_.onPressed = [this] { automationLanes_.getLaneRange().clear(); };
}

DrawPenButton& TimelinePanelComponent::getDrawPenButton() noexcept { return toolStrip_->getPen(); }

// The flyout opens under the pen from a corner press, a right-click, a held press or the shape-menu key. Opening while
// it is open closes it. A pick runs pickDrawShape after the flyout has closed; the panel may be gone by then, hence the
// safe pointer. Headless tests take the content through the hook instead of a CallOutBox.
void TimelinePanelComponent::openShapeFlyout() {
    juce::Component::SafePointer<TimelinePanelComponent> safe(this);
    std::vector<DrawShape> shapes{kAllDrawShapes.begin(), kAllDrawShapes.end()};
    shapes.push_back(DrawShape::Formula);
    const auto makeFlyout = [this, safe, shapes] {
        auto flyout = std::make_unique<DrawShapeFlyout>(
            drawShape_,
            [this](DrawShape shape) {
                return shape == DrawShape::Formula
                           ? juce::String()
                           : shortcutHintFor(shortcuts_, shapeActionIdFor(shape), shapeFallbackKey(shape));
            },
            [safe](DrawShape shape) {
                if (safe == nullptr)
                    return;
                if (shape == DrawShape::Formula)
                    safe->openFormulaBox();
                else
                    safe->pickDrawShape(shape);
            },
            shapes);
        flyout->setSmoothControl(automationLanes_.getNoiseSmooth(), [safe](double smooth) {
            if (safe != nullptr)
                safe->automationLanes_.setNoiseSmooth(smooth);
        });
        // The same match handleDrawShapeKey runs, so a rebound shape key picks from the open menu too.
        flyout->setShapeForKey([this](const juce::KeyPress& key) -> std::optional<DrawShape> {
            for (auto shape : kAllDrawShapes)
                if (matchesAction(key, shapeActionIdFor(shape), shapeFallbackKey(shape)))
                    return shape;
            return std::nullopt;
        });
        shapePopups_->flyout = flyout.get();
        return flyout;
    };
    if (auto& hook = test_hooks::drawShapeFlyoutHookForTest()) {
        hook(makeFlyout());
        return;
    }
    // The press that opened a hold is still down until its release; that release must not dismiss the flyout.
    juce::Component::SafePointer<DrawPenButton> pen(&toolStrip_->getPen());
    shapePopups_->flyoutSlot.open(makeFlyout, toolStrip_->getPen().getScreenBounds(), &toolStrip_->getPen(),
                                  {.trigger = &toolStrip_->getPen(),
                                   .holdGestureDown = [pen] { return pen != nullptr && pen->isHoldGestureDown(); }});
}

// Use makes the drawn or typed shape the pen's and, like picking any other shape, fills a lane range that is there at
// once.
void TimelinePanelComponent::openFormulaBox() {
    juce::Component::SafePointer<TimelinePanelComponent> safe(this);
    shapePopups_->formula.open({.target = FormulaTarget::Lane,
                                .place = "Automation lane",
                                .onUse =
                                    [safe](const wavetable::TableSketch& sketch) {
                                        if (safe == nullptr)
                                            return;
                                        safe->automationLanes_.setFormula(std::make_shared<const synth::LfoCustomWave>(
                                            sketch.shape().getWave().asStraightLines()));
                                        safe->pickDrawShape(DrawShape::Formula);
                                    }},
                               toolStrip_->getPen(), &toolStrip_->getPen());
}

void TimelinePanelComponent::setDrawShape(DrawShape shape) {
    drawShape_ = shape;
    automationLanes_.setDrawShape(shape);
    toolStrip_->getPen().setShape(shape);
}

// The lane range survives the switch to Draw (tools never clear it), so Range-drag, then a shape, stamps
// the shape over the span the person just chose.
void TimelinePanelComponent::pickDrawShape(DrawShape shape) {
    setDrawShape(shape);
    if (activeTool_ != EditTool::Draw)
        setActiveTool(EditTool::Draw);
    if (automationLanes_.hasLaneRange())
        automationLanes_.stampShapeOnLaneRange(shape);
}

// The Draw button's one tooltip names the tool's key, the flyout's key and the three ways to open more shapes.
void TimelinePanelComponent::refreshShapeTooltips() {
    const auto drawKey =
        shortcutHintFor(shortcuts_, "timelineToolDraw",
                        juce::KeyPress('0' + editToolKeyDigit(EditTool::Draw), juce::ModifierKeys(), 0));
    const auto menuKey = shortcutHintFor(shortcuts_, kShapeMenuActionId, shapeMenuFallbackKey());
    auto tip = synth::ui::formatShortcutHint(
        juce::String(editToolName(EditTool::Draw)) +
            ". Right-click, hold or press the corner to open more shapes. With Snap off, Option+drag up or down, "
            "or [ and ], sets the cycles",
        drawKey);
    if (menuKey.isNotEmpty())
        tip += juce::String::fromUTF8(" \xc2\xb7 shapes: ") + menuKey;
    toolStrip_->getPen().setTooltip(tip);
    // A screen reader hears what the pen opens and its key.
    toolStrip_->getPen().setDescription(synth::ui::formatShortcutHint("More shapes", menuKey));
}

// With Draw active `[` and `]` belong to the app from every focus owner of the timeline: they step the box being
// drawn (or the next box's count), and are taken even when nothing can step, so macOS never plays its error beep.
// A text field keeps them (it has already typed them, or is not editing); Cmd/Ctrl chords are not these keys.
static bool isDrawCountKey(const juce::KeyPress& key) {
    return key == juce::KeyPress('[') || key == juce::KeyPress(']');
}

// Runs before the tool digits in keyPressed(): with no manager installed, a Shift+3 whose text character
// is missing would otherwise read as the bare 3 (Split).
bool TimelinePanelComponent::handleDrawShapeKey(const juce::KeyPress& key) {
    // The Draw tool's own [ and ] (cycle count), claimed here so every focus owner of the timeline takes them.
    if (activeTool_ == EditTool::Draw && isDrawCountKey(key) &&
        dynamic_cast<juce::TextInputTarget*>(juce::Component::getCurrentlyFocusedComponent()) == nullptr) {
        automationLanes_.stepDrawCount(key);
        return true;
    }
    for (auto shape : kAllDrawShapes) {
        if (matchesAction(key, shapeActionIdFor(shape), shapeFallbackKey(shape))) {
            pickDrawShape(shape);
            return true;
        }
    }
    if (matchesAction(key, kShapeMenuActionId, shapeMenuFallbackKey())) {
        openShapeFlyout();
        return true;
    }

    // The Draw key while Draw is already the tool steps to the next shape, wrapping.
    if (activeTool_ == EditTool::Draw) {
        const auto drawKey = juce::KeyPress('0' + editToolKeyDigit(EditTool::Draw), juce::ModifierKeys::noModifiers, 0);
        bool isDrawKey = false;
        if (shortcuts_ != nullptr) {
            isDrawKey = matchesAction(key, "timelineToolDraw", drawKey);
        } else if (!key.getModifiers().isCommandDown()) {
            const int typed = (int)key.getTextCharacter();
            isDrawKey =
                (typed != 0 ? typed : key.getKeyCode()) == drawKey.getKeyCode() && !key.getModifiers().isShiftDown();
        }
        if (isDrawKey) {
            setDrawShape(nextDrawShape(drawShape_));
            return true;
        }
    }

    const bool plain = key.getModifiers().withoutMouseButtons() == juce::ModifierKeys();
    if (plain && (key.getKeyCode() == juce::KeyPress::deleteKey || key.getKeyCode() == juce::KeyPress::backspaceKey) &&
        automationLanes_.hasLaneRange()) {
        automationLanes_.deleteLaneRangePoints();
        return true;
    }
    if (key == juce::KeyPress::escapeKey && automationLanes_.getLaneRange().isActive()) {
        automationLanes_.getLaneRange().clear();
        return true;
    }
    return false;
}

} // namespace synth::ui
