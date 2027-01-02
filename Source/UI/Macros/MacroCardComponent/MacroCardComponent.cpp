#include "MacroCardComponent.h"
#include "MacroCardFaceGrowth.h"
#include "MacroCardInk.h"
#include "MacroFace.h"
#include "MacroPreviewLayout.h"
#include "UI/Graph/CanvasEdgeScroll/CanvasEdgeScrollDriver.h"
#include "UI/Graph/CardOrder.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/Snapshots/MacroSnapshotsHost.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Macros/MacroCardComponent/MacroCardPortGlide.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/CardDepth.h"

// The port-strip constants live in GraphEditorInternal.h, shared with
// MacroGroupControllerGeometry.cpp (macroCardPortLayout) rather than re-derived here.
using namespace detail;

bool synth::ui::isFoldedMacroCard(const juce::Component& canvasChild) {
    return dynamic_cast<const MacroCardComponent*>(&canvasChild) != nullptr;
}

MacroCardComponent::MacroCardComponent(GraphEditor& owner, juce::String macroId)
    : owner(owner)
    , macroId(std::move(macroId)) {
    portGlide_ = std::make_unique<synth::ui::MacroCardPortGlide>(*this);
    faceGrowth_ = std::make_unique<synth::MacroCardFaceGrowth>(*this);
    portGlide_->onFrame = [this] {
        setSize(getWidth(), portGlide_->height());
        repaint();
        this->owner.notifyModuleContentChanged(); // the cable ends move with the jacks
    };
    setInterceptsMouseClicks(true, false);
    setComponentID("macroCard"); // test mode (docs/development/test-mode.md#ids); `name` tells several apart
    showContextMenuHook_ = [this](juce::PopupMenu& menu) { showMenuByDefault(menu); };
    makeFoldButton();
    makeSnapshots();
}

MacroCardComponent::~MacroCardComponent() {
    finishRename(false);
    snapshots_->detach(true); // its panel leaves with the button it grew out of
    dropFaceBody();           // before the card goes: the body's widgets are its children
}

// Test mode: `cableDropHint` is what a cable hovering the card would do ("port", "newPort" or empty), with
// `cableDropHintPort` naming the port that takes it.
static void addCableDropHintState(juce::DynamicObject& into, const synth::Macro* macro,
                                  const std::optional<MacroCardComponent::CableDropHint>& hint) {
    into.setProperty("cableDropHint", !hint.has_value() ? juce::String() : hint->newPort ? "newPort" : "port");
    juce::String portName;
    if (hint.has_value() && macro != nullptr)
        for (const auto& port : macro->ports)
            if (port.nodeUuid == hint->portUuid)
                portName = port.name;
    into.setProperty("cableDropHintPort", portName);
}

void MacroCardComponent::addTestModeState(juce::DynamicObject& into) const {
    const auto* macro = owner.getMacros().find(macroId);
    into.setProperty("name", macro != nullptr ? macro->name : juce::String());
    into.setProperty("collapsed", macro != nullptr && macro->collapsed);
    into.setProperty("members", macro != nullptr ? static_cast<int>(macro->members.size()) : 0);
    into.setProperty("selected", owner.getMacroController().isMacroSelected(macroId)); // all its members are
    into.setProperty("renaming", isRenamingTitle());
    into.setProperty("leavingPortRows", getLeavingPortRowCountForTest()); // ghost rows still fading out
    into.setProperty("colour", macro != nullptr ? macro->colour.toDisplayString(false) : juce::String());
    // The open macro's outline in canvas coordinates as `x y w h` (empty while collapsed): what a size check compares.
    const auto hull = macro != nullptr ? owner.getMacroController().macroHullBounds(macroId) : juce::Rectangle<int>();
    into.setProperty("hull", hull.isEmpty() ? juce::String() : hull.toString());
    addCableDropHintState(into, macro, cableDropHint_);
    // The face: shown or not, how many controls it draws, its width step and the card's width in px.
    into.setProperty("face", isShowingFace());
    into.setProperty("faceControls", getFaceControlCount());
    into.setProperty("faceWidthStep", isShowingFace() && macro != nullptr ? macro->shownFace()->widthStep : 0.0);
    into.setProperty("faceWidth", isShowingFace() ? getWidth() : 0);
}

void MacroCardComponent::paint(juce::Graphics& g) {
    const auto* macro = owner.getMacros().find(macroId);
    if (macro == nullptr)
        return;

    auto bounds = getLocalBounds().toFloat();
    const bool selected = owner.getMacroController().isMacroInSelection(macroId);

    const auto macroColour = owner.getMacroController().drawnMacroColour(macroId, macro->colour); // eases on an undo
    // The body is the picked colour at full strength; every ink on it is black or white (MacroCardInk.h).
    const auto ink = macro_card::inkOn(macroColour);
    const auto themeColors = macro_card::inkedColours(synth::theme::themeOf(*this).colors, ink);
    g.setColour(macro_card::bodyFill(macroColour));
    g.fillRoundedRectangle(bounds, synth::ui::kMacroCardCornerRadius);
    g.setColour(selected ? ink : macroColour);
    g.drawRoundedRectangle(bounds.reduced(1.0f), synth::ui::kMacroCardCornerRadius, selected ? 2.0f : 1.5f);
    synth::theme::paintCardInnerShade(g, bounds.reduced(1.0f), synth::ui::kMacroCardCornerRadius,
                                      synth::theme::themeOf(*this)); // Rich only

    const bool faced = isShowingFace();
    if (faced)
        paintFace(g);
    paintHeader(g, *macro, themeColors);

    if (!faced) {
        const auto countRow = getContentArea().removeFromBottom(14);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.setColour(themeColors.textMuted);
        g.drawText(getModuleCountText(), countRow, juce::Justification::bottomLeft);
    }

    // ---- Content preview ----------------------------
    // A collapsed macro used to be an opaque box with nothing but a name and a count. Draw a
    // small "minimap" of the member module boxes — their LIVE canvas bounds (still tracking, even
    // hidden — see syncMacroCards), scaled to fit the strip left between the title and the count
    // line, one filled rect per member coloured by module CATEGORY so it echoes what expanding
    // the macro would show, and one box per nested macro (macro_preview::paintMacroBox). Drawn in the middle column
    // between the two port strips.
    const auto previewArea = getPreviewArea();
    if (!faced && !previewArea.isEmpty()) { // a face draws its controls instead of the member boxes
        const auto members = owner.getMacroController().macroMemberPreviews(macroId);
        std::vector<juce::Rectangle<int>> memberBounds;
        for (const auto& member : members)
            memberBounds.push_back(member.bounds);
        const auto boxes = macro_preview::boxes(memberBounds, previewArea);
        for (size_t i = 0; i < boxes.size(); ++i) {
            if (members[i].isMacro()) {
                macro_preview::paintMacroBox(g, boxes[i], ink, macroColour); // a nested macro is one box
                continue;
            }
            g.setColour(macro_preview::memberBoxColour(ink));
            g.fillRoundedRectangle(boxes[i], 1.5f);
        }
    }
    // ---- End content preview ----

    // On the face's panel the jacks and their names take the theme's own inks, as on a module card.
    const auto& portColors = faced ? synth::theme::themeOf(*this).colors : themeColors;
    paintPortStrips(g, *macro, portColors);
    paintCableDropHint(g, *macro, portColors);
}

juce::Rectangle<int> MacroCardComponent::getContentArea() const {
    // The middle column between the two port strips: title, member preview and count live here.
    const auto [inW, outW] = owner.getMacroController().macroCardStripWidths(macroId);
    return getLocalBounds().withTrimmedLeft(inW).withTrimmedRight(outW).reduced(10, 6);
}

// The strip left between the title row and the member-count line; the preview boxes (macro_preview::boxes) are laid
// out inside it, and the fold animation flies each module onto its box in it.
juce::Rectangle<int> MacroCardComponent::getPreviewArea() const {
    auto area = getContentArea();
    area.removeFromTop(20);
    area.removeFromBottom(14);
    return area.reduced(0, 2);
}

void MacroCardComponent::mouseDown(const juce::MouseEvent& e) {
    owner.commitAnyOpenTitleRename();
    finishRename(true);
    heldCmdPress_ = false;
    // The canvas takes the keyboard, as on a module card. JUCE would offer it to the header chips, which refuse it on a
    // click, and Alt+C or Delete would go to whatever held it before.
    owner.grabKeyboardFocus();

    if (e.mods.isRightButtonDown()) {
        // Captured BEFORE the reselect below, which otherwise destroys any external batch
        // (or a partial subset of this macro's own members, picked for a targeted "Remove
        // Selection from Macro") the user chose before right-clicking this card — see
        // buildMacroMenu's own comment on addCandidateSelection. Only reselect when there was
        // NO prior selection at all: any non-empty selection, whether it's an addable outside
        // module or a subset of members meant for removal, must survive untouched so its
        // border keeps showing the user what the menu is about to act on.
        const auto priorSelection = owner.getSelectedNodes();
        if (priorSelection.empty())
            owner.getMacroController().selectMacro(macroId, false);
        showContextMenu(priorSelection);
        return;
    }

    if (pressSnapshotsDot(e))
        return;

    // A side's '+' opens the add-port choice menu and its '-' removes the bottom port - checked before Shift/Cmd
    // multi-select and the drag-arm fallback, so neither steals a card body drag. A press on a port dot arms a port
    // press below instead of the body drag: a drag pulls a cable out of the jack, a click opens the port connections
    // panel (armPortPress, mouseUp).
    for (const bool isInput : {true, false}) {
        if (getAddPortButtonBounds(isInput).contains(e.position)) {
            auto menu = buildAddPortMenu(isInput);
            showContextMenuHook_(menu);
            return;
        }
        if (getRemovePortButtonBounds(isInput).contains(e.position)) {
            removeBottomPort(isInput);
            return;
        }
    }

    // Cmd is held until the pointer moves (the card drags) or releases (adds or removes the macro, as Shift-click
    // does).
    if (e.mods.isCommandDown()) {
        heldCmdPress_ = true;
        return;
    }
    if (e.mods.isShiftDown()) {
        owner.getMacroController().toggleMacroInSelection(macroId);
        return;
    }

    if (armPortPress(e))
        return; // a jack, like a module's: never moves the card

    startBodyDrag(e);
}

void MacroCardComponent::startBodyDrag(const juce::MouseEvent& e) {
    owner.getMacroController().selectMacroForDrag(macroId); // kept when it is selected with others: they all move

    dragStartPosition = getPosition();
    bodyDragActive = true;
    dragger.startDraggingComponent(this, e);
    owner.getEdgeScroll().beginCardDrag(*this, e.getEventRelativeTo(this).getMouseDownPosition());
    owner.beginMacroCardDrag(macroId);
}

void MacroCardComponent::mouseDrag(const juce::MouseEvent& e) {
    if (snapshotsHost_->dragDot(e))
        return;
    if (portPress_.has_value()) {
        dragPortPress(e);
        return;
    }
    if (heldCmdPress_) {
        if (e.getDistanceFromDragStart() < synth::ui::kHeldPressDragThreshold)
            return;
        heldCmdPress_ = false;
        startBodyDrag(e);
    }
    if (!bodyDragActive)
        return;
    owner.getEdgeScroll().notePointer(e); // before the card moves under the event
    dragger.dragComponent(this, e, nullptr);
    // Held at the canvas origin: the drop slides the rest of the patch instead (GraphEditor::slidePatchForEdgeDrop).
    setTopLeftPosition(dragStartPosition + owner.clampDragDeltaToCanvas(getPosition() - dragStartPosition));
    setTopLeftPosition(owner.getEdgeScroll().keepGrabInView(*this)); // stays in view
    if (getPosition() != dragStartPosition)
        synth::ui::showDragCursor(*this); // the move has really started
    // dragMacroCardBy is the one repaint call for this gesture (via GraphEditor::repaintCanvas,
    // which also invalidates the cable cache so boundary cables track this card mid-drag — see
    // its own comment for why a bare getParentComponent()->repaint() here would leave them stale).
    owner.dragMacroCardBy(macroId, getPosition() - dragStartPosition);
}

void MacroCardComponent::mouseUp(const juce::MouseEvent& e) {
    if (snapshotsHost_->releaseDot(e))
        return;
    if (portPress_.has_value()) {
        dragPortPress(e); // a release past the threshold with no drag heard before it still pulls the cable
        if (const auto press = std::exchange(portPress_, std::nullopt); press.has_value() && press->cableStarted)
            owner.endConnectionDrag(e.getScreenPosition()); // a no-op when Esc already dropped the cable
        else
            portReleased(e);
        return;
    }
    if (std::exchange(heldCmdPress_, false)) {
        owner.getMacroController().toggleMacroInSelection(macroId);
        return;
    }
    if (!bodyDragActive)
        return;
    bodyDragActive = false;
    owner.getEdgeScroll().end();
    synth::ui::endDragCursor(*this);

    if (getPosition() != dragStartPosition)
        owner.finalizeMacroCardDrag(macroId, getPosition());
    else
        owner.cancelMacroCardDrag(macroId);
}

// The rest of the gesture's mouseDrag/mouseUp then find no armed drag and do nothing.
void MacroCardComponent::abandonBodyDrag() {
    if (!bodyDragActive)
        return;
    bodyDragActive = false;
    setTopLeftPosition(dragStartPosition);
    synth::ui::endDragCursor(*this);
}

void MacroCardComponent::mouseDoubleClick(const juce::MouseEvent& e) {
    // Double-click on the title row renames in place — the same affordance ModuleComponent gives
    // its own title. Anywhere else on the card still expands, as before.
    if (getTitleRowBounds().contains(e.getPosition())) {
        // mouseDown already armed a card drag (dragStartPosition/bodyDragActive/dragger.
        // startDraggingComponent/owner.beginMacroCardDrag) before this second press resolves.
        // Opening the inline editor here — rather than expanding, which used to make the whole
        // card (and its stuck drag state) go away — leaves this card alive, so the armed drag
        // must be cancelled explicitly or the next drag anywhere moves this macro instead of
        // whatever was actually grabbed. Mirrors the equivalent fix on the hull-chip path
        // (GraphEditor::mouseDoubleClick's macroChipDragId handling).
        if (bodyDragActive) {
            owner.cancelMacroCardDrag(macroId);
            owner.getEdgeScroll().end();
            bodyDragActive = false;
            synth::ui::endDragCursor(*this);
        }
        beginRename();
        return;
    }

    closeOwnPortPanel(); // the first click of this double-click may have opened (or queued) a port panel
    if (disconnectOnlyCableAt(e))
        return;
    owner.getMacroController().setMacroCollapsed(macroId, false);
}

void MacroCardComponent::mouseMove(const juce::MouseEvent& e) {
    // The ONE place hoveredPortUuid_ is armed — macroCardPortForPoint() is the SAME hit-test the
    // drop-target path (GraphEditor::endConnectionDrag) and the tooltip both read, so hovering,
    // pointing and clicking can never disagree about which jack the mouse is on. Nothing is painted for a hover.
    hoveredCutTitle_ = titleIsCut() && getTitleRowBounds().contains(e.getPosition());
    const auto hit = owner.getMacroController().macroCardPortForPoint(macroId, e.getPosition());
    const std::optional<juce::String> newHover =
        hit.has_value() ? std::optional<juce::String>(hit->nodeUuid) : std::nullopt;
    const int newJack = hit.has_value() ? hit->visibleJack : -1;
    if (newHover != hoveredPortUuid_ || newJack != hoveredPortJack_) {
        hoveredPortUuid_ = newHover;
        hoveredPortJack_ = newJack;
    }
}

void MacroCardComponent::mouseExit(const juce::MouseEvent&) {
    hoveredPortUuid_.reset();
    hoveredCutTitle_ = false;
}

void MacroCardComponent::finishRename(bool commit) {
    if (nameEditor == nullptr)
        return;

    // Detach FIRST — destroying the editor moves focus off it, which fires onFocusLost, which
    // would otherwise re-enter here (same ordering as ModuleComponent::finishTitleRename).
    auto editor = std::move(nameEditor);
    const juce::String typed = editor->getText();
    editor.reset();

    if (commit)
        owner.getMacroController().renameMacro(macroId, typed.trim());
    repaint();
}

void MacroCardComponent::showContextMenu(const std::vector<juce::AudioProcessorGraph::NodeID>& priorSelection) {
    // owner.buildMacroMenu is the ONE shared builder — this card's own right-click menu and the
    // expanded-macro hull's right-click menu (GraphEditor::mouseDown) both go through it, so they
    // cannot drift apart. This card is the one caller that overrides the
    // default "Rename..." handler: it has a real MacroCardComponent to host the nicer inline
    // TextEditor rename, which nothing else building this menu has. `priorSelection` is
    // whatever was selected right before mouseDown's own reselect — see buildMacroMenu's
    // addCandidateSelection comment.
    juce::Component::SafePointer<MacroCardComponent> safeThis(this);
    auto menu = owner.buildMacroMenu(
        macroId,
        [safeThis] {
            if (safeThis != nullptr)
                safeThis->beginRename();
        },
        &priorSelection);
    showContextMenuHook_(menu);
}

void MacroCardComponent::showCardMenuFromKeyboard() {
    menuAnchor_ = getScreenBounds();
    showContextMenu({}); // as a right-click on an unselected card: no outside module was picked to add
    menuAnchor_.reset();
}

juce::String MacroCardComponent::getModuleCountText() const {
    // Counts MODULES, not graph MEMBERS (which include the auto-created port nodes for the crossing
    // cable). synth::Macro::moduleMemberCount() is the one place that
    // exclusion lives now (MacroSet.h) — every other user-facing count/list routes through it or
    // through memberIsPort(), so this can never drift back out of sync with the tooltip below.
    //
    // A plain macro with no ports reads just "2 modules". A macro that DOES have ports names the port count
    // alongside it, rather than silently hiding a real quantity: "2 modules, 2 ports" is more
    // honest than either "4 modules" or a bare "2 modules" that pretends the ports
    // aren't there.
    const auto* macro = owner.getMacros().find(macroId);
    if (macro == nullptr)
        return {};

    const int moduleCount = macro->moduleMemberCount();
    juce::String text = juce::String(moduleCount) + (moduleCount == 1 ? " module" : " modules");

    const int portCount = (int)macro->ports.size();
    if (portCount > 0)
        text << ", " << portCount << (portCount == 1 ? " port" : " ports");

    return text;
}

juce::String MacroCardComponent::getTooltip() {
    // Over a jack the tooltip is always that jack's (name, direction, what is wired inside), never the card's member
    // list, whether or not its name is shown in full.
    if (hoveredPortUuid_.has_value())
        if (auto tip = portTooltip(*hoveredPortUuid_, hoveredPortJack_); tip.isNotEmpty())
            return tip;

    if (hoveredCutTitle_)
        if (const auto* macro = owner.getMacros().find(macroId))
            return macro->name;

    const auto names = owner.getMacroController().macroMemberNames(macroId);
    constexpr int kMaxNamesShown = 10;

    juce::StringArray shown;
    for (int i = 0; i < names.size() && i < kMaxNamesShown; ++i)
        shown.add(names[i]);
    if (names.size() > kMaxNamesShown)
        shown.add("+" + juce::String(names.size() - kMaxNamesShown) + " more");

    return shown.joinIntoString("\n");
}

// ---- live jack-colour preview (view-layer only; never the stored MacroPort::colour) -------
//
// Per-port, because one card draws EVERY port's jack at once: the armed entry is keyed by nodeUuid, so
// previewing one port cannot recolour its siblings. Both set/clear return whether the card actually
// moved, so GraphEditor::previewMacroPortColour can skip the repaint on an unchanged tick (the picker
// re-fires the same colour on commit) and clearMacroPortColourPreview stays a real no-op when the
// committed port was never previewed. Transient view state only -- it is never written back to
// MacroPort::colour, so dragging the selector pushes no undo step.
bool MacroCardComponent::setPortColourPreview(const juce::String& nodeUuid, juce::Colour c) {
    // Idempotent -- re-arming the same node with the same colour changes nothing, so repaint nothing.
    if (portColourPreview_ && portColourPreview_->first == nodeUuid && portColourPreview_->second == c)
        return false;
    portColourPreview_ = {nodeUuid, c};
    return true;
}

bool MacroCardComponent::clearPortColourPreview(const juce::String& nodeUuid) {
    // Only clear when this entry matches the node told to clear, so a stale clear for a different
    // port (one the picker no longer previews) does not wipe a fresh preview.
    if (!portColourPreview_ || portColourPreview_->first != nodeUuid)
        return false;
    portColourPreview_.reset();
    return true;
}

bool MacroCardComponent::hasPortColourPreviewForTest(const juce::String& nodeUuid) const {
    return portColourPreview_.has_value() && portColourPreview_->first == nodeUuid;
}

juce::Colour MacroCardComponent::resolvePortJackColour(const juce::String& nodeUuid,
                                                       const std::optional<juce::Colour>& stored,
                                                       juce::Colour kindTint) const {
    // A preview for this node wins, else the stored colour, else the kind tint. The glide knows of the preview too, so
    // a picked colour eases here and a dragged one does not.
    const bool previewed = portColourPreview_.has_value() && portColourPreview_->first == nodeUuid;
    const auto resting = previewed ? portColourPreview_->second : stored.value_or(kindTint);
    return owner.getMacroController().drawnPortColour(macroId, nodeUuid, resting);
}

void MacroCardComponent::stepPortGlideForTest(double ms) { portGlide_->stepForTest(ms); }

int MacroCardComponent::getLeavingPortRowCountForTest() const noexcept { return (int)leavingRows_.size(); }
