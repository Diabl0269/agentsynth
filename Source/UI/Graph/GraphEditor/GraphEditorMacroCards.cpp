// GraphEditorMacroCards.cpp
//
// The two macro-presentation pieces that need a genuine GraphEditor& / juce::Component identity
// and so were NOT moved into MacroGroupController — see MacroGroupController.h's
// class comment: syncMacroCards() constructs `new MacroCardComponent(*this, ...)`, and
// categoryPreviewColour() calls juce::Component::getLookAndFeel(). GraphEditor is declared in
// GraphEditor.h; sibling GraphEditor*.cpp files in this directory hold the rest of the class.
//
// Plus the macro-port jack-colour recolour/preview block at the bottom: it lives here because
// every surface it drives is a presentation component this file already owns -- the collapsed
// MacroCardComponent and the port's docked ModuleComponent -- reached through GraphEditor's own
// children. Its one production caller is GraphEditor::changeMacroPortColour in GraphEditorMacroApi.cpp.

#include "GraphEditor.h"
#include "UI/Graph/CardStack.h"
#include "UI/Graph/MacroFoldAnimator/MacroFoldAnimator.h"
#include "UI/Graph/MacroGroupController/MacroColourGlide.h"

#include "GraphEditorInternal.h"
#include "GraphEditorPaintMemo.h"
#include "MacroOwnerIndex.h"
#include "MacroPortRepair.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace {
// A port module that no macro lists as one of its ports. Only the dock places a port's widget (on its macro's hull
// edge); a stray has no hull to sit on, and its saved position can be the canvas origin, so it stays hidden. The node
// is untouched, and so is its cable until GraphEditor::reanchorCablesAroundCollapsedMacros drops the cable from view.
bool isStrayPortIn(const synth::MacroOwnerIndex& owners, const juce::String& uuid, const juce::AudioProcessor* p) {
    if (uuid.isEmpty() || !synth::isMacroPortModule(p))
        return false;
    const auto* owner = owners.ownerOf(uuid);
    return owner == nullptr || !owner->memberIsPort(uuid);
}
} // namespace

// Syncs macro card components with `macros` and the visibility of their (possibly hidden)
// member ModuleComponents. Called at the end of updateComponents(), the same seam that
// syncs ModuleComponents themselves. Stays on GraphEditor — it constructs
// `new MacroCardComponent(*this, ...)`, which needs a genuine GraphEditor&; see
// MacroGroupController.h's class comment. Also GraphCanvasHost::syncMacroCards() —
// MacroGroupController::renameMacro()/setMacroColour() call it through the host afterward.
void GraphEditor::syncMacroCards() {
    ++graph_editor_paint::workCounters().macroCardSyncs;
    // A fold the model has left behind (its macro gone, or toggled back) lands first; any other goes on, so a second
    // Cmd+Z mid-fold leaves the first fold running (docs/layout/macro-fold-motion.md "Interruption").
    cardGlide_.fold().landWhere([this](const MacroFoldAnimator::Plan& plan) {
        const auto* root = macros.find(plan.rootId);
        if (plan.rootRemoved)
            return root != nullptr;
        return root == nullptr || root->collapsed != plan.rootCollapsed || !macros.isVisible(plan.rootId);
    });
    auto& cards = content.getMacroCards();
    synth::nameMacroSnapshotNodes(graph(), macros);
    // The colours the cards, borders and port jacks draw ease on an undo, a redo or a colour pick
    // (MacroColourGlide.h); the tints are the ones an unset port colour falls back to.
    macroController_.bindColourGlide(*this, undoManager, [this] { content.repaint(); });
    if (auto* colourGlide = macroController_.getColourGlide()) {
        const auto& colours = synth::theme::themeOf(*this).colors;
        colourGlide->sync(macros, colours.audioWire, colours.accent);
    }

    // 1. Remove cards for macros that no longer exist.
    for (int i = cards.size(); --i >= 0;) {
        auto* card = cards.getUnchecked(i);
        if (macros.find(card->getMacroId()) == nullptr) {
            // This card's own mouseDown may have armed a live body drag (beginMacroCardDrag ->
            // selectionDragActive) — its macro just vanished entirely (every member gone, so
            // MacroSet::retainOnly erased it), and no mouseUp is ever coming once the card is
            // destroyed below. Cancel now rather than leaving selectionDragActive stuck.
            if (card->isBodyDragActive())
                cancelLiveDragGestures();
            // A collapsed macro's card shrinks away (a no-op for an open one, whose card is hidden, and outside a
            // delete or undo Scope).
            cardGlide_.noteExit(card, CardGlideAnimator::macroKey(card->getMacroId()));
            content.removeChildComponent(card);
            const auto gone = card->getMacroId();
            cards.remove(i);
            canvasMemo_->snapshotPanels().macroGone(gone);
        }
    }

    // 2. Add cards for new macros; every card's bounds/visibility follow its macro's collapsed
    //    state (bounds are meaningless while expanded — see synth::Macro's comment).
    for (const auto& macro : macros.getAll()) {
        MacroCardComponent* card = nullptr;
        for (auto* c : cards) {
            if (c->getMacroId() == macro.id) {
                card = c;
                break;
            }
        }
        const bool isNew = card == nullptr;
        if (isNew) {
            card = cards.add(new MacroCardComponent(*this, macro.id));
            content.addAndMakeVisible(card);
            synth::ui::raiseOnPress(*card);
        }
        card->setName("macroCard:" +
                      macro.name); // test mode tells several cards apart (docs/development/test-mode.md#ids)
        // The card's height is derived from its port rows (one 16px row each on the busier side; a
        // two-jack Stereo port takes two), never persisted: macro.bounds keeps whatever height it was saved with.
        // A folded macro with a face is sized by its face instead: the width step, and the body below its jacks.
        card->syncFace();
        if (card->isShowingFace()) {
            const auto size = card->getFaceSize();
            card->setBounds(macro.bounds.withSize(size.x, size.y));
        } else {
            int inputs = 0, outputs = 0;
            for (const auto& p : macroController_.macroCardPortLayout(macro.id))
                (p.isInput ? inputs : outputs) = juce::jmax(p.isInput ? inputs : outputs, p.row + 1);
            card->setBounds(macro.bounds.withHeight(detail::macroCardHeightFor(juce::jmax(inputs, outputs))));
        }
        // A nested macro inside a collapsed ancestor shows no card: the ancestor's card stands in for
        // it. Its own collapsed flag is kept, so it comes back as a card when the ancestor expands.
        const bool wasShown = !isNew && card->isVisible();
        const bool shown = macro.collapsed && macros.isVisible(macro.id);
        card->setVisible(shown);
        card->refreshPortRows(wasShown && shown); // a row that came or went fades; a fold or expand just takes them
        card->settleFaceGrowth(wasShown && shown);
        card->syncSnapshots();
    }

    // 3. A member's own ModuleComponent is hidden exactly while any macro in its owner chain is
    //    collapsed — kept alive (not removed), so its position keeps tracking a card drag underneath. Owners come from
    //    one index for the pass: a search of every macro per card made each sync O(cards x macros x members).
    const synth::MacroOwnerIndex owners(macros);
    for (auto* comp : content.getModules()) {
        if (comp == nullptr)
            continue;
        const juce::String uuid = macroController_.nodeUuidFor(comp->getNodeId());
        const bool hidden =
            !uuid.isEmpty() && (owners.hiddenByCollapse(uuid) || isStrayPortIn(owners, uuid, comp->getModule()));
        comp->setVisible(!hidden);
    }
    cardGlide_.fold().reassertHolds(); // this pass showed every card the model shows; a running fold holds its own
}

// Theme colour for a module category, matching how the canvas colours cables/cards by
// category (synth::ui::themeColourForCategory) — used by the collapsed card's content
// preview so its boxes read as the same colours expanding the macro would show. Falls back
// to token defaults under the stock LookAndFeel headless tests install, same as
// colourForCable.
juce::Colour GraphEditor::categoryPreviewColour(synth::ui::ModuleCategory category) const {
    // Force the BySourceCategory branch of resolveCableBaseColour regardless of the user's actual
    // cableColourMode: the task asks for the preview to echo the module's CATEGORY specifically,
    // and this is also the one call that folds in a user's Appearance Settings category colour
    // override (cableColourOverrides) -- without it, a customised category palette would make the
    // collapsed-card preview lie about what expanding the macro shows. CableSignal::Audio is inert
    // here; the BySourceCategory branch never reads it.
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    static const synth::theme::Colors fallbackColors{};
    const auto& colors = lf != nullptr ? lf->getTheme().colors : fallbackColors;
    return synth::ui::resolveCableBaseColour(synth::ui::CableColourMode::BySourceCategory,
                                             synth::ui::CableSignal::Audio, category, colors, cableColourOverrides);
}

// Live macro-port jack-colour preview.
// The colour lives on a macro SET, not the graph, so no listener repaints the two surfaces that draw
// the jack on their own -- the collapsed card and the port's docked widget. The preview is view-layer
// only (never MacroPort::colour, so a drag pushes no undo); the single commit on close stores it.
GraphEditor::MacroPortRecolourTargets GraphEditor::findMacroPortRecolourTargets(const juce::String& macroId,
                                                                                const juce::String& nodeUuid) {
    MacroPortRecolourTargets targets;

    // The collapsed card draws EVERY port's jack, so it alone must repaint to show a new colour.
    targets.card = macroController_.getMacroCard(macroId);

    // The port fronts a docked ModuleComponent; while the macro is collapsed it is hidden, so a repaint is
    // a harmless no-op until it expands -- its first expand-time paint already reads the colour.
    const auto nodeId = macroController_.resolveMemberNodeId(nodeUuid);
    if (nodeId.uid != 0)
        targets.widget = moduleComponentFor(nodeId);

    return targets;
}

GraphEditor::MacroPortRecolourTargets GraphEditor::repaintMacroPortColourTargets(const juce::String& macroId,
                                                                                 const juce::String& nodeUuid) {
    // A bare canvas repaint reaches the card but not the docked widget; force BOTH — thin over the
    // shared finder so a preview and a commit can never target different surfaces.
    auto targets = findMacroPortRecolourTargets(macroId, nodeUuid);
    if (targets.card != nullptr)
        targets.card->repaint();
    if (targets.widget != nullptr)
        targets.widget->repaint();
    return targets;
}

void GraphEditor::previewMacroPortColour(const juce::String& macroId, const juce::String& nodeUuid,
                                         juce::Colour colour) {
    // Arm the view-layer preview and repaint only the changed surfaces, so a picker drag touches no
    // MacroPort::colour. Two guards: (1) resolve ONCE when this node's session first arms and reuse the
    // pair for every later tick, re-resolving on a new node -- but hold each surface through a
    // SafePointer, NEVER raw. The modal does NOT freeze the graph: the dialog's own callbacks run via
    // callAsync and land while the CallOutBox is still open (see MacroPortConfigDialogInternal.h's
    // buildColourPicker comment), and a reshaped or removed port -- like any clearGraph(), e.g. a preset
    // load or an AI patch apply -- destroys the very ModuleComponent resolved here. A destroyed surface
    // then reads back null and is skipped, exactly as re-resolving every tick would have skipped it.
    // (2) setPortColourPreview reports the changed surfaces, so a redundant re-press repaints nothing.
    if (previewSessionNode_ != nodeUuid) {
        const auto targets = findMacroPortRecolourTargets(macroId, nodeUuid);
        previewSessionNode_ = nodeUuid;
        previewSessionCard_ = targets.card;
        previewSessionWidget_ = targets.widget;
    }
    if (auto* colourGlide = macroController_.getColourGlide())
        colourGlide->previewPort(macroId, nodeUuid, colour);
    if (auto* card = previewSessionCard_.getComponent()) {
        if (card->setPortColourPreview(nodeUuid, colour))
            card->repaint();
    }
    if (auto* widget = previewSessionWidget_.getComponent()) {
        if (widget->setPortColourPreview(colour))
            widget->repaint();
    }
}

void GraphEditor::clearMacroPortColourPreview(const juce::String& macroId, const juce::String& nodeUuid) {
    // Disarm the preview so the jack falls back to the now-stored colour. clearPortColourPreview reports
    // whether a surface actually disarmed, so a commit to an unpreviewed port issues no repaint. End this
    // picker's session so a later arm re-resolves; route the repaint through the same finder.
    auto targets = findMacroPortRecolourTargets(macroId, nodeUuid);
    endMacroPortPreviewSession();
    if (auto* colourGlide = macroController_.getColourGlide())
        colourGlide->endPortPreview(macros, nodeUuid);

    bool cleared = false;
    if (auto* card = targets.card)
        cleared |= card->clearPortColourPreview(nodeUuid);
    if (auto* widget = targets.widget)
        cleared |= widget->clearPortColourPreview();
    if (!cleared)
        return;
    if (targets.card != nullptr)
        targets.card->repaint();
    if (targets.widget != nullptr)
        targets.widget->repaint();
}

// Teardown backstop for a picker abandoned without committing: its CallOutBox can outlive the dialog,
// which the commit path's own clear can't reach. Disarm whatever THIS session armed, by the node/targets
// it cached -- no node arg; a no-op when nothing is armed.
void GraphEditor::cancelArmedMacroPortColourPreview() {
    if (previewSessionNode_.isEmpty())
        return;
    const auto node = previewSessionNode_;
    // Null for a surface destroyed since it was armed -- the whole reason these are SafePointers.
    auto* card = previewSessionCard_.getComponent();
    auto* widget = previewSessionWidget_.getComponent();
    endMacroPortPreviewSession();
    if (auto* colourGlide = macroController_.getColourGlide())
        colourGlide->endPortPreview(macros, node);

    bool cleared = false;
    if (card != nullptr)
        cleared |= card->clearPortColourPreview(node);
    if (widget != nullptr)
        cleared |= widget->clearPortColourPreview();
    if (!cleared)
        return;
    if (card != nullptr)
        card->repaint();
    if (widget != nullptr)
        widget->repaint();
}

void GraphEditor::endMacroPortPreviewSession() {
    previewSessionNode_.clear();
    previewSessionCard_ = nullptr;
    previewSessionWidget_ = nullptr;
}

// What the mini map draws: the cards the canvas shows (a folded macro stands in as its own card), plus the visible
// cables.
synth::ui::MinimapModel GraphEditor::buildMinimapModel() {
    synth::ui::MinimapModel model;

    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    static const synth::theme::Colors fallbackColors{};
    const auto& colors = lf != nullptr ? lf->getTheme().colors : fallbackColors;

    // The map draws what the canvas draws: a folded macro hides its members (setVisible(false) in syncMacroCards) and
    // stands in as its own card, so a hidden member would be a card on the map under the view box with nothing
    // behind it on the canvas.
    for (auto* comp : content.getModules()) {
        if (comp == nullptr || comp->getModule() == nullptr || !comp->isVisible())
            continue;

        // Per-category theme colour, the same source buildVisibleCables()/colourForCable() use for
        // "By source module" cable colouring — there is no cheap per-instance colour on
        // ModuleComponent itself, but category IS available cheaply via ModuleBase::getModuleType().
        auto category = synth::ui::ModuleCategory::Utility;
        if (auto* mb = dynamic_cast<ModuleBase*>(comp->getModule()))
            category = synth::ui::categoryFor(mb->getModuleType());

        synth::ui::MinimapModel::Node node;
        node.bounds = comp->getBounds().toFloat();
        node.colour = synth::ui::themeColourForCategory(colors, category);
        node.selected = isNodeSelected(comp->getNodeId());
        model.nodes.push_back(node);
    }

    for (auto* card : content.getMacroCards()) {
        if (card == nullptr || !card->isVisible())
            continue;
        synth::ui::MinimapModel::Node node;
        node.bounds = card->getBounds().toFloat();
        node.colour = colors.accent;
        node.selected = macroController_.isMacroSelected(card->getMacroId());
        model.nodes.push_back(node);
    }

    for (const auto& cable : buildVisibleCables()) {
        synth::ui::MinimapModel::Cable mc;
        mc.p1 = cable.p1;
        mc.p2 = cable.p2;
        mc.colour = colourForCable(cable);
        model.cables.push_back(mc);
    }

    model.viewport = getVisibleCanvasRect();
    return model;
}
