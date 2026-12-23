// MacroControllerPanel.cpp -- opening a Macros controller's settings beside its control and the writes its fields make.
#include "MacroControllerPanel.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroPanelWiring.h"
#include "Modules/MacroControlModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/CardBody/PolarityChip.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutControlPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/MacroFaceLayoutSource.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardCells.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardControlOptions.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/ModuleViews/ModCurve/ModCurveEditTarget.h"
#include "UI/ModuleViews/ModCurve/ModCurveWindow.h"
#include <memory>
#include <utility>

namespace synth::ui {

namespace {

// One open panel. The panel's callbacks share it, so it lives as long as the panel and a name still being typed when
// the call-out goes is written. It holds keys, never a card, body or widget: each write can rebuild all three, so the
// source, the body and the control are looked up again every time.
class ControllerSession : public std::enable_shared_from_this<ControllerSession> {
public:
    ControllerSession(GraphEditor& editor, MacroController controller)
        : editor_(&editor)
        , controller_(std::move(controller)) {}

    bool open();

private:
    std::unique_ptr<OnCardLayoutSource> makeSource() const;
    static CardBody* bodyOf(const OnCardLayoutSource& source);
    juce::Component* control() const;
    std::optional<ControlOptions> readOptions(const OnCardLayoutSource& source);
    void wire(CardLayoutControlPanel& panel);
    void showCurve(CardLayoutControlPanel& panel, const ControlOptions& options);
    void launch(std::unique_ptr<CardLayoutControlPanel> panel, juce::Component& control);
    void editLayout(const ControlLayoutEdit& edit);
    void setKnob(std::optional<juce::String> name, std::optional<bool> bipolar);
    void refresh();
    void enlargeCurve();
    void close(bool returnFocus);

    juce::Component::SafePointer<GraphEditor> editor_;
    MacroController controller_;
    juce::Component::SafePointer<CardLayoutControlPanel> panel_;
    std::optional<oncard::PanelSide> side_; ///< Where the panel first opened; it stays there as the card rebuilds.
    juce::Rectangle<int> area_;             ///< The control on screen, as last seen.
    bool closed_ = false;
};

std::unique_ptr<OnCardLayoutSource> ControllerSession::makeSource() const {
    auto* editor = editor_.getComponent();
    if (editor == nullptr)
        return nullptr;
    std::unique_ptr<OnCardLayoutSource> source;
    if (controller_.macroId.isNotEmpty())
        source = std::make_unique<MacroFaceLayoutSource>(*editor, editor->getUndoManager(), controller_.macroId);
    else if (editor->getAudioEngine().getGraph().getNodeForId(controller_.bank) != nullptr)
        source = std::make_unique<BuiltInCardLayoutSource>(*editor, editor->getUndoManager(), controller_.bank);
    if (source != nullptr && !source->isAlive())
        source.reset();
    return source;
}

CardBody* ControllerSession::bodyOf(const OnCardLayoutSource& source) {
    const OnCardSurface surface(source.findCard());
    return surface ? surface.getCardBody() : nullptr;
}

juce::Component* ControllerSession::control() const {
    const auto source = makeSource();
    auto* body = source != nullptr ? bodyOf(*source) : nullptr;
    const int item = body != nullptr ? body->getPlan().findParam(controller_.key) : -1;
    return item >= 0 ? body->getPlan().items[(size_t)item].widget : nullptr;
}

std::optional<ControlOptions> ControllerSession::readOptions(const OnCardLayoutSource& source) {
    const auto* body = bodyOf(source);
    if (body == nullptr || !source.macroKnob(controller_.key).has_value())
        return std::nullopt;
    const auto layout = source.currentLayout();
    auto options = readControlOptions(*body, source.parameters(), layout, controller_.key,
                                      visibleLayoutSection(*body, layout, controller_.key));
    if (!options.has_value())
        return std::nullopt;
    const bool pad = options->widget == CardWidget::XYPad;
    controller_.yAxis = controller_.yAxis && pad; // only a pad has a second controller
    if (pad)
        options->editsYAxis = controller_.yAxis;
    addMacroKnobOptions(*options, source, controller_.yAxis);
    return options;
}

void ControllerSession::wire(CardLayoutControlPanel& panel) {
    const auto self = shared_from_this();
    MacroPanelWrites writes;
    writes.showAs = [self](CardWidget widget) {
        self->editLayout([key = self->controller_.key, widget](CardLayout l, std::optional<int> section) {
            return withShowAs(std::move(l), key, widget, section);
        });
    };
    writes.editLayout = [self](const ControlLayoutEdit& edit) { self->editLayout(edit); };
    writes.setKnob = [self](std::optional<juce::String> name, std::optional<bool> bipolar) {
        self->setKnob(std::move(name), bipolar);
    };
    wireMacroPanel(panel, controller_.key, std::move(writes));
    panel.onAxis = [self](bool yAxis) {
        self->controller_.yAxis = yAxis;
        self->refresh();
    };
    panel.onUndone = [self] { self->refresh(); };
    panel.onRequestClose = [self] { self->close(true); };
    panel.onEnlargeCurve = [self] { self->enlargeCurve(); };
}

void ControllerSession::showCurve(CardLayoutControlPanel& panel, const ControlOptions& options) {
    if (auto* editor = editor_.getComponent(); editor != nullptr && options.macroKnob.has_value())
        panel.setCurveTarget(ModCurveEditTarget::forMacroKnob(*editor, controller_.bank, options.macroKnob->index));
}

bool ControllerSession::open() {
    const auto source = makeSource();
    auto* widget = control();
    const auto options = source != nullptr ? readOptions(*source) : std::nullopt;
    if (widget == nullptr || !options.has_value())
        return false;
    auto panel = std::make_unique<CardLayoutControlPanel>(CardLayoutControlPanel::Use::Controller);
    panel->setComponentID("macroControllerPanel");
    wire(*panel);
    panel->setOptions(*options);
    showCurve(*panel, *options);
    launch(std::move(panel), *widget);
    return true;
}

// The panel grows out of the control and shrinks back into it, in the shared call-out times.
void ControllerSession::launch(std::unique_ptr<CardLayoutControlPanel> panel, juce::Component& control) {
    panel_ = panel.get();
    area_ = control.getScreenBounds();
    PopoverOptions options;
    // A changed look replaces the control the panel opened from, so it is looked up again.
    options.findEscapeFocus = [self = weak_from_this()]() -> juce::Component* {
        const auto session = self.lock();
        return session != nullptr ? session->control() : nullptr;
    };
    options.style = popup_motion::growStyle();
    options.style.inMs = 0.0; // the shared times
    options.style.outMs = 0.0;
    options.style.body = [body = panel_]() -> juce::Component* { return body.getComponent(); };
    options.style.bodyPivot = [body = panel_, self = weak_from_this()] {
        const auto session = self.lock();
        auto* box = body != nullptr ? body->getParentComponent() : nullptr;
        if (box == nullptr || session == nullptr)
            return juce::Point<float>();
        const auto local = box->getLocalPoint(nullptr, session->area_.getCentre());
        return box->getLocalBounds().getConstrainedPoint(local).toFloat();
    };
    if (auto* box = launchPopover(std::move(panel), area_, editor_.getComponent(), std::move(options))) {
        side_ = oncard::panelSideOf(box->getBounds(), area_);
        placePanelBox(*box, side_, area_);
    }
}

// A look, the pad's Y controller or a button's mode: the layout's own, one undo step together with the row it packs
// again. The restore Scope makes the card move as its undo does: controls and neighbours glide, the new look fades in.
void ControllerSession::editLayout(const ControlLayoutEdit& edit) {
    const auto source = makeSource();
    const auto* body = source != nullptr ? bodyOf(*source) : nullptr;
    if (body == nullptr || editor_->getLoadReveal().refuseEdit())
        return refresh();
    const auto key = controller_.key;
    const auto section = visibleLayoutSection(*body, source->currentLayout(), key);
    const auto before = withPlacedItem(source->currentLayout(), key, *body, section);
    const auto after = edit(before, section);
    if (after != before) {
        std::optional<juce::Rectangle<int>> rectBefore;
        for (const auto& cell : collectCells(OnCardSurface(source->findCard())))
            if (cell.key == key)
                rectBefore = cell.rect;
        CardGlideAnimator::Scope glide(editor_->getCardGlide(), /*restore=*/true);
        source->beginGroupedWrite();
        source->apply(after, false);
        const OnCardSurface surface(source->findCard());
        if (rectBefore.has_value() && surface && surface.getCardBody() != nullptr)
            if (const auto packed =
                    repackedAfterResize(surface, collectCells(surface), source->currentLayout(), key, *rectBefore))
                source->apply(*packed, false);
        source->endGroupedWrite();
    }
    refresh();
}

// The name and polarity are the module's own, so they change on every card that shows the controller.
void ControllerSession::setKnob(std::optional<juce::String> name, std::optional<bool> bipolar) {
    const auto source = makeSource();
    if (source == nullptr || editor_->getLoadReveal().refuseEdit())
        return refresh();
    auto key = controller_.key;
    if (const auto options = readOptions(*source);
        options.has_value() && controller_.yAxis && options->yParamId.has_value())
        key = *options->yParamId;
    source->setMacroKnob(key, name, bipolar);
    refresh();
}

// After a write or an undo: the panel takes the controller's new state and points at its control's new place; a control
// that is gone (undone, or off the card) closes it.
void ControllerSession::refresh() {
    auto* panel = panel_.getComponent();
    if (closed_ || panel == nullptr)
        return;
    const auto source = makeSource();
    auto* widget = control();
    const auto options = source != nullptr ? readOptions(*source) : std::nullopt;
    if (widget == nullptr || !options.has_value())
        return close(false);
    panel->setOptions(*options);
    showCurve(*panel, *options);
    area_ = widget->getScreenBounds();
    if (auto* box = panel->findParentComponentOfClass<juce::CallOutBox>())
        placePanelBox(*box, side_, area_);
}

void ControllerSession::enlargeCurve() {
    const auto source = makeSource();
    const auto options = source != nullptr ? readOptions(*source) : std::nullopt;
    const auto self = shared_from_this();
    close(false);
    if (auto* editor = editor_.getComponent();
        editor != nullptr && options.has_value() && options->macroKnob.has_value())
        openModCurveWindow(ModCurveEditTarget::forMacroKnob(*editor, controller_.bank, options->macroKnob->index),
                           editor);
}

// The control the keys go back to is looked up again: a changed look replaced the one the panel opened from.
void ControllerSession::close(bool returnFocus) {
    auto* panel = panel_.getComponent();
    if (closed_ || panel == nullptr)
        return;
    const auto self = shared_from_this(); // the panel, which owns this session, can go with its box
    closed_ = true;
    panel->commitPending();
    if (!closeHostingWindow(*panel))
        panel->setVisible(false);
    if (!returnFocus)
        return;
    if (auto* widget = control(); widget != nullptr && widget->isShowing())
        widget->grabKeyboardFocus();
}

// The plan item whose widget `component` is or sits in, when it is a Macros controller's.
const CardBodyItem* controllerItemAt(const CardBody& body, const juce::Component* component,
                                     const juce::Component& card) {
    for (auto* c = component; c != nullptr && c != &card; c = c->getParentComponent())
        for (const auto& item : body.getPlan().items)
            if (item.widget == c && item.param != nullptr && macroIndexOf(item.param->paramID) >= 0 &&
                dynamic_cast<const MacroControlModule*>(item.module) != nullptr)
                return &item;
    return nullptr;
}

} // namespace

std::optional<MacroController> macroControllerAt(GraphEditor& editor, const juce::Component* component) {
    if (component == nullptr || !editor.isParentOf(component))
        return std::nullopt;
    const auto* chip = dynamic_cast<const PolarityChip*>(component);
    const bool yAxis = chip != nullptr && chip->isPadY();
    if (const auto* card = component->findParentComponentOfClass<ModuleComponent>()) {
        const auto* body = card->getCardBody();
        if (const auto* item = body != nullptr ? controllerItemAt(*body, component, *card) : nullptr)
            return MacroController{{}, card->getNodeId(), item->param->paramID, yAxis};
        return std::nullopt;
    }
    for (const auto& macro : editor.getMacros().getAll()) {
        const auto* card = editor.getMacroController().getMacroCard(macro.id);
        const auto* body = card != nullptr && card->isParentOf(component) ? card->getCardBody() : nullptr;
        if (const auto* item = body != nullptr ? controllerItemAt(*body, component, *card) : nullptr)
            return MacroController{macro.id, item->node, item->key(), yAxis};
    }
    return std::nullopt;
}

std::optional<MacroController> macroControllerOf(GraphEditor& editor, juce::AudioProcessorGraph::NodeID bank,
                                                 const juce::String& paramId) {
    const auto* node = editor.getAudioEngine().getGraph().getNodeForId(bank);
    if (node == nullptr || dynamic_cast<const MacroControlModule*>(node->getProcessor()) == nullptr ||
        macroIndexOf(paramId) < 0)
        return std::nullopt;
    return MacroController{{}, bank, paramId};
}

void appendEditControllerMenuItem(juce::PopupMenu& menu, GraphEditor& editor,
                                  const std::optional<MacroController>& controller) {
    if (!controller.has_value())
        return;
    juce::PopupMenu::Item item(kEditControllerMenuItem);
    if (const auto* shortcuts = editor.getCardKeyboard().getShortcutManager())
        if (const auto key = shortcuts->getBinding("cardOpenEditor"); key.isValid())
            item.shortcutKeyDescription = key.getTextDescriptionWithIcons();
    // The menu closes first; by then the card may be another component, so only the editor and the keys are kept.
    item.action = [safe = juce::Component::SafePointer<GraphEditor>(&editor), wanted = *controller] {
        if (auto* live = safe.getComponent())
            openMacroControllerPanel(*live, wanted);
    };
    menu.addItem(std::move(item));
}

bool openMacroControllerPanel(GraphEditor& editor, const MacroController& controller) {
    return !editor.getLoadReveal().refuseEdit() && std::make_shared<ControllerSession>(editor, controller)->open();
}

} // namespace synth::ui
