// CardLayoutOnCardEditorPanel.cpp -- the per-control panel of the on-card editor: opening it in a call-out
// beside the control, keeping it anchored to the control's outline as the card rebuilds, and the writes
// its fields make. docs/layout/module-card-layout.md#editing-a-layout.
#include "CardLayoutOnCardEditor.h"
#include "Modules/MacroControlModule.h"
#include "OnCardControlOptions.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardLayoutQuickEdit.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/ModCurve/ModCurveEditTarget.h"
#include "UI/ModuleViews/ModCurve/ModCurveWindow.h"
#include <utility>

namespace synth::ui {

namespace {

std::function<void(std::unique_ptr<juce::Component>)>& launcherForTest() {
    static std::function<void(std::unique_ptr<juce::Component>)> launcher;
    return launcher;
}

} // namespace

void CardLayoutOnCardEditor::setControlPanelLauncherForTest(
    std::function<void(std::unique_ptr<juce::Component>)> launcher) {
    launcherForTest() = std::move(launcher);
}

juce::Rectangle<int> CardLayoutOnCardEditor::screenAreaOf(const CardLayoutOutline& outline) const {
    return outline.localAreaToGlobal(outline.getOutlineArea().toNearestInt());
}

// Every callback holds the editor through a SafePointer: the call-out outlives a session that ends first.
void CardLayoutOnCardEditor::openControlPanel(const juce::String& paramId) {
    auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    auto* outline = getOutlineForTest(paramId);
    if (closed_ || source_ == nullptr || body == nullptr || outline == nullptr)
        return;
    flushNudge();
    endDrag();
    if (panel_ != nullptr && panelParamId_ == paramId)
        return;
    closePanel();
    const auto& layout = source_->currentLayout();
    auto options =
        readControlOptions(*body, source_->parameters(), layout, paramId, visibleLayoutSection(*body, layout, paramId));
    if (!options.has_value())
        return;
    addMacroKnobOptions(*options);

    auto panel = std::make_unique<CardLayoutControlPanel>();
    juce::Component::SafePointer<CardLayoutOnCardEditor> self(this);
    panel->onShowAs = [self, paramId](CardWidget widget) {
        if (auto* e = self.getComponent())
            e->changeShowAs(paramId, widget);
    };
    panel->onLabel = [self, paramId](const juce::String& text) {
        auto* e = self.getComponent();
        if (e == nullptr || e->panel_ == nullptr)
            return;
        const auto name = e->panel_->getOptions().displayName;
        e->editControl(paramId, [paramId, name, text](CardLayout l, std::optional<int> section) {
            return withControlLabel(std::move(l), paramId, name, text, section);
        });
    };
    panel->onMacroName = [self, paramId](const juce::String& text) {
        if (auto* e = self.getComponent())
            e->changeMacroKnob(paramId, text, std::nullopt);
    };
    panel->onMacroPolarity = [self, paramId](bool bipolar) {
        if (auto* e = self.getComponent())
            e->changeMacroKnob(paramId, std::nullopt, bipolar);
    };
    panel->onXYPartner = [self, paramId](const juce::String& yParamId) {
        if (auto* e = self.getComponent())
            e->editControl(paramId, [paramId, yParamId](CardLayout l, std::optional<int> section) {
                return withXYPartner(std::move(l), paramId, yParamId, section);
            });
    };
    panel->onButtonMode = [self, paramId](bool momentary) {
        if (auto* e = self.getComponent())
            e->editControl(paramId, [paramId, momentary](CardLayout l, std::optional<int> section) {
                return withButtonMomentary(std::move(l), paramId, momentary, section);
            });
    };
    panel->onRange = [self, paramId](std::optional<juce::Range<double>> range) {
        if (auto* e = self.getComponent())
            e->editControl(paramId, [paramId, range](CardLayout l, std::optional<int> section) {
                return withControlRange(std::move(l), paramId, range, section);
            });
    };
    panel->onHide = [self, paramId] {
        if (auto* e = self.getComponent())
            e->hideControl(paramId);
    };
    panel->onRequestClose = [self] {
        if (auto* e = self.getComponent())
            e->dismissPanel();
    };
    panel->setOptions(*options);
    // A Macros knob's response curve: the small box inside the panel; Enlarge closes the panel and opens the window.
    if (options->macroKnob.has_value())
        if (auto* graph = graphEditor_.getComponent()) {
            const auto knobNode = source_->macroKnob(paramId)->node;
            panel->setCurveTarget(ModCurveEditTarget::forMacroKnob(*graph, knobNode, options->macroKnob->index));
            panel->onEnlargeCurve = [self, bank = knobNode, index = options->macroKnob->index] {
                auto* e = self.getComponent();
                auto* g = e != nullptr ? e->graphEditor_.getComponent() : nullptr;
                if (g == nullptr)
                    return;
                e->closePanel();
                openModCurveWindow(ModCurveEditTarget::forMacroKnob(*g, bank, index), g);
            };
        }
    panel_ = panel.get();
    panelParamId_ = paramId;
    launchPanel(std::move(panel), screenAreaOf(*outline));
}

void CardLayoutOnCardEditor::addMacroKnobOptions(ControlOptions& options) const {
    const auto knob = source_->macroKnob(options.paramId);
    if (!knob.has_value())
        return;
    const auto* macros = knob->module;
    const int index = knob->index;
    options.macroKnob = ControlOptions::MacroKnob{index, macros->getMacroName(index), macros->isBipolar(index)};
    if (options.widget != CardWidget::XYPad)
        return;
    // The Y axis can be any other macro the bank shows; the one the layout names is selected.
    ControlOptions::XYPartner partner;
    for (int i = 0; i < macros->getMacroCount(); ++i) {
        if (i == index)
            continue;
        const auto id = "macro" + juce::String(i + 1);
        if (options.yParamId == id)
            partner.selected = (int)partner.ids.size();
        partner.ids.push_back(id);
        partner.names.add(macros->getMacroName(i));
    }
    options.xyPartner = std::move(partner);
}

// A Macros knob's name or polarity is the module's own state, so it is written to the module (not the layout) as one
// undo step; the card's caption and the outline's follow, and the panel takes the knob's new state.
void CardLayoutOnCardEditor::changeMacroKnob(const juce::String& paramId, std::optional<juce::String> name,
                                             std::optional<bool> bipolar) {
    if (closed_ || source_ == nullptr || !source_->macroKnob(paramId).has_value())
        return;
    flushNudge();
    writing_ = true;
    const bool ok = source_->setMacroKnob(paramId, name, bipolar);
    writing_ = false;
    if (!ok)
        return;
    keepHomes_ = true;
    syncToCard();
    keepHomes_ = false;
    refreshPanel();
}

// A call-out pointing at `screenArea`; a test takes the panel instead.
void CardLayoutOnCardEditor::launchPanel(std::unique_ptr<juce::Component> panel, juce::Rectangle<int> screenArea) {
    if (auto& launcher = launcherForTest())
        return launcher(std::move(panel));
    if (auto* box = launchPopover(std::move(panel), screenArea, nullptr)) {
        // The side the call-out opened on is the side it keeps: a control that changes size (a knob shown as a
        // fader) must not carry the panel to another side of it, where the pointer would have to chase it.
        panelSide_ = oncard::panelSideOf(box->getBounds(), screenArea);
        placePanel(*box, screenArea, std::nullopt);
    }
}

void CardLayoutOnCardEditor::placePanel(juce::CallOutBox& box, juce::Rectangle<int> screenArea,
                                        std::optional<juce::Rectangle<int>> fitIn) {
    if (!fitIn.has_value()) {
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(screenArea))
            fitIn = display->userArea;
        else
            fitIn = screenArea.expanded(4000);
    }
    box.updatePosition(panelSide_.has_value() ? oncard::areaKeepingSide(*panelSide_, screenArea) : screenArea, *fitIn);
}

// The call-out deletes its content once it has gone; the editor lets go of it at once, so nothing it
// does afterwards reaches the panel. A panel with no call-out (a test's) is only hidden. The control panel
// and the Add control panel never stand together, so closing one closes whichever is open.
void CardLayoutOnCardEditor::closePanel() {
    juce::Component* open[] = {panel_.getComponent(), addPanel_.getComponent()};
    panel_ = nullptr;
    addPanel_ = nullptr;
    panelParamId_ = {};
    panelSide_.reset();
    for (auto* panel : open)
        if (panel != nullptr && !closeHostingWindow(*panel))
            panel->setVisible(false);
}

// A call-out takes the keyboard with it when it goes, which would leave Tab and every editor key with no owner.
void CardLayoutOnCardEditor::dismissPanel() {
    juce::Component* opener = nullptr;
    if (addPanel_ != nullptr)
        opener = &addControl_;
    else if (panel_ != nullptr)
        opener = getOutlineForTest(panelParamId_);
    closePanel();
    if (opener != nullptr && opener->isShowing())
        opener->grabKeyboardFocus();
}

// After a rebuild: the panel takes the control's new state and its call-out points at the control's new
// outline; a control that is gone (hidden, or off the card) closes it.
void CardLayoutOnCardEditor::refreshPanel() {
    auto* panel = panel_.getComponent();
    if (panel == nullptr)
        return;
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    auto* outline = getOutlineForTest(panelParamId_);
    if (body == nullptr || outline == nullptr || source_ == nullptr)
        return closePanel();
    const auto& layout = source_->currentLayout();
    auto options = readControlOptions(*body, source_->parameters(), layout, panelParamId_,
                                      visibleLayoutSection(*body, layout, panelParamId_));
    if (!options.has_value())
        return closePanel();
    addMacroKnobOptions(*options);
    panel->setOptions(*options);
    if (auto* box = panel->findParentComponentOfClass<juce::CallOutBox>())
        placePanel(*box, screenAreaOf(*outline), std::nullopt);
}

// A field's change: written at once, from the layout the card draws now, changing only that control, in the
// look the card shows now (resolved on every call: the panel stays open while the Sync switch flips the look).
void CardLayoutOnCardEditor::editControl(const juce::String& paramId,
                                         const std::function<CardLayout(CardLayout, std::optional<int>)>& edit) {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (closed_ || source_ == nullptr || body == nullptr)
        return;
    flushNudge();
    const auto section = visibleLayoutSection(*body, source_->currentLayout(), paramId);
    const auto before = withPlacedItem(source_->currentLayout(), paramId, *body, section);
    auto after = edit(before, section);
    if (after != before)
        writeLayout(after);
}

// Hide closes the panel first. On screen the control shrinks away where it was, over the card it is still
// on; only then does the layout lose it and the rest of the card close the gap, so nothing moves under the
// shrinking picture. Headless, or with nothing on screen, the write is immediate.
void CardLayoutOnCardEditor::hideControl(juce::String paramId) {
    hiddenFrom_.erase(paramId); // not hidden by a drop on the zone: an undo brings it back in place
    closePanel();
    flushNudge(); // a control still shrinking from an earlier Hide leaves the layout first
    if (startShrinkGhost(paramId)) {
        pendingHide_ = paramId;
        return;
    }
    writeHide(paramId);
}

// The control leaves the layout and the card closes the gap: every control it moved glides from where it stood
// (control_motion::kCloseGapMs). Focus goes back to the first outline left.
// By value: the caller's string can belong to an outline the write deletes.
void CardLayoutOnCardEditor::writeHide(juce::String paramId) {
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> before;
    for (const auto& c : cells_)
        before.emplace_back(c.key, c.rect);
    {
        GlideHold hold(*this); // the closing-the-gap glide below
        editControl(paramId, [paramId](CardLayout l, std::optional<int>) {
            return applyCardQuickEdit(std::move(l), paramId, CardQuickEdit::Hide);
        });
    }
    std::vector<Move> moves;
    for (const auto& [key, rect] : before)
        if (const int cell = indexOfCell(key); cell >= 0 && key != paramId)
            moves.push_back({key, rect, cells_[(size_t)cell].rect, control_motion::kCloseGapMs, false});
    startGlide(std::move(moves));
    if (auto* first = outlines_.getFirst())
        first->grabKeyboardFocus();
}

// The hide whose picture is still shrinking is written now (its picture has gone, or another edit needs the
// layout as it will be).
void CardLayoutOnCardEditor::flushPendingHide() {
    if (pendingHide_.isEmpty())
        return;
    const auto paramId = std::exchange(pendingHide_, juce::String());
    for (auto& part : std::exchange(pendingHideParts_, {}))
        if (part != nullptr)
            part->setAlpha(1.0f);
    // A control that shrank into the hide zone goes back to where it stood in the card before the layout is written.
    if (const auto rect = std::exchange(pendingHideRect_, std::nullopt); rect.has_value())
        if (const int cell = indexOfCell(paramId); cell >= 0)
            moveCellTo(cell, *rect);
    writeHide(paramId);
}

// Cancel: the hide is never written and the control comes back as it was.
void CardLayoutOnCardEditor::dropPendingHide() {
    pendingHide_ = {};
    pendingHideRect_.reset();
    for (auto& part : std::exchange(pendingHideParts_, {}))
        if (part != nullptr)
            part->setAlpha(1.0f);
}

// The removed control shrinks away where it was: a picture of it (150 ms, backwards what adding does) over the
// control itself, which is made invisible. False when nothing is on screen to animate.
bool CardLayoutOnCardEditor::startShrinkGhost(const juce::String& paramId) {
    const int cell = indexOfCell(paramId);
    if (cell < 0 || card_ == nullptr || !canAnimate() || animationsOff())
        return false;
    const auto& c = cells_[(size_t)cell];
    auto image = card_->createComponentSnapshot(c.drawnRect(), true, 2.0f);
    if (image.isNull())
        return false;
    for (auto* part : c.parts()) {
        part->setAlpha(0.0f);
        pendingHideParts_.emplace_back(part);
    }
    startShrinkGhostOf(std::move(image), c.drawnRect());
    return true;
}

// The same, from `image`, the card's picture of the cell at 2x. An undo uses it: it only finds out a control is
// gone once the card has been rebuilt without it.
void CardLayoutOnCardEditor::startShrinkGhostOf(juce::Image image, juce::Rectangle<int> rect,
                                                std::optional<juce::Point<int>> travelTo) {
    using namespace control_motion;
    if (card_ == nullptr || !canAnimate() || image.isNull())
        return;
    auto* ghost = ghosts_.add(new ShrinkGhost(std::move(image), {}, axisFor(rect), prefersReducedMotion()));
    ghost->setBounds(rect.withPosition(getLocalPoint(card_, rect.getPosition())));
    if (travelTo.has_value() && !prefersReducedMotion())
        ghost->travelTo(getLocalPoint(card_, *travelTo));
    addAndMakeVisible(ghost);
    ghost->toBack();
    ghostPump_.run(
        ghost->durationMs(), [this] { tickGhosts(); },
        [this] {
            ghosts_.clear();
            flushPendingHide();
        });
}

void CardLayoutOnCardEditor::tickGhosts() {
    const auto now = juce::Time::getMillisecondCounterHiRes();
    for (int i = ghosts_.size(); --i >= 0;) {
        auto* ghost = ghosts_[i];
        ghost->setProgress((float)((now - ghost->startMs()) / ghost->durationMs()));
        if (ghost->progress() >= 1.0f)
            ghosts_.remove(i);
    }
}

} // namespace synth::ui
