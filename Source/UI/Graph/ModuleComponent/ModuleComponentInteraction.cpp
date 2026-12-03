// ModuleComponentInteraction.cpp -- automation/parameter callback reflection, macro/poly/dual-IO
// state application, the module and macro-port right-click context menus, mouse handling (drag,
// connection, selection, right-click-any-knob automate), and the inline title-rename editor.
// ModuleComponent is declared in ModuleComponent.h; the rest of its implementation lives in the
// sibling ModuleComponent*.cpp units next to this one.
#include "AI/AIStateMapper/AIStateMapper.h" // kMaxModuleDisplayNameChars — one cap for typed and loaded titles
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "CutoffNoteSnap.h"
#include "DualIOJackGlide.h"
#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/MacroControlModule.h"
#include "Modules/MasterModule.h"
#include "Modules/ModuleBase.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "ReplaceWithPicker.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CanvasEdgeScroll/CanvasEdgeScrollDriver.h"
#include "UI/Graph/CardBody/CardHeightGlide.h"
#include "UI/Graph/CardBody/CardLayoutQuickEdit.h"
#include "UI/Graph/ControlStyle/ControlStyleMenu.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/PortPanel/PortPanelController.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/Layout/PopoverPointer.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"
#include <cmath>

using namespace detail;

// Automation -> UI reflection. `sliderParams`/`comboParams` are index-parallel to
// `sliders`/`comboBoxes` (see the header), so this is a straight linear scan for pointer identity —
// no name matching, no ambiguity between two params that happen to share a display name. A `param`
// nobody built a control for (nullptr entries included) simply matches nothing and returns.
void ModuleComponent::reflectParameterValue(const juce::AudioProcessorParameter* param, float normalized) {
    if (param == nullptr || module == nullptr)
        return; // nothing to reflect into, or this component is mid-teardown (detachFromProcessor)

    // Hosted Plugin card: its widgets have null entries in sliderParams/comboParams, so they are
    // matched by the attachment that owns each one instead. Automation writes a hosted parameter with a plain setValue,
    // which its listeners never hear, so this feed is the only thing that moves the widget.
    for (auto* attachment : hostedAttachments_) {
        if (attachment->getParameter() == param) {
            attachment->reflectValue(normalized);
            return;
        }
    }

    for (int i = 0; i < sliderParams.size(); ++i) {
        if (sliderParams[i] != param)
            continue;
        // Denormalise via the SAME RangedAudioParameter the slider's own NormalisableRange mirrors
        // (see SliderParameterAttachment's ctor) — the slider's range is already in these units, so
        // this is exactly the value the attachment itself would have pushed.
        const double denormalised = static_cast<double>(sliderParams[i]->convertFrom0to1(normalized));
        sliders[i]->setValue(denormalised, juce::dontSendNotification);
        return;
    }

    for (int i = 0; i < comboParams.size(); ++i) {
        if (comboParams[i] != param)
            continue;
        if (auto* choiceParam = dynamic_cast<juce::AudioParameterChoice*>(comboParams[i])) {
            const int index = juce::jlimit(0, choiceParam->choices.size() - 1,
                                           static_cast<int>(std::lround(choiceParam->convertFrom0to1(normalized))));
            comboBoxes[i]->setSelectedItemIndex(index, juce::dontSendNotification);
        }
        return;
    }
}

// Right-click-any-knob -> "Automate '<Param>'" plus the MIDI Learn block
// (appendMidiLearnMenuItems, ModuleComponentMidiLearn.cpp). This component is a MouseListener on every generic
// slider (addMouseListener(this, false) in createControls()), so mouseDown() reaches here when e.eventComponent is
// one of `sliders`, matched by identity. `param` may be null (a control this
// component built without a real RangedAudioParameter behind it, e.g. the ExternalMidiModule
// device/channel combos — never true for anything reaching here through `sliders`, but checked
// anyway since sliderParams can hold a null entry per its own header comment).
// `screenAnchor` (screen coordinates) opens the menu beside a control that is not the slider itself (a morph map
// slider), like showContextMenu's.
void ModuleComponent::showAutomateMenuForSlider(juce::RangedAudioParameter* param,
                                                std::optional<juce::Rectangle<int>> screenAnchor) {
    if (param == nullptr)
        return;

    // The popup's actions run asynchronously, so `this` is re-checked, never captured raw: the module (and its
    // selection) may be gone by the time an item is picked (a delete, an undo, a preset load while the menu is open).
    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    const auto nodeIdCopy = nodeId;
    const juce::String paramId = param->paramID;

    juce::PopupMenu menu;
    appendModulateItem(menu, param);
    menu.addItem("Automate '" + param->getName(100) + "'", [safeThis, nodeIdCopy, paramId] {
        if (safeThis == nullptr)
            return;
        if (safeThis->owner.onAutomateParameterRequested)
            safeThis->owner.onAutomateParameterRequested(nodeIdCopy, paramId);
    });
    appendMidiLearnMenuItems(menu, param);
    synth::ui::cutoffsnap::appendMenuItems(menu, module, param, sliders[sliderParams.indexOf(param)]);
    synth::appendCardLayoutMenuItems(menu, owner, undoManager, nodeId, cardBody_.get(), paramId);
    // Through showContextMenuHook_, not showMenuAsync, so a test can capture the built menu headlessly.
    menuAnchor_ = screenAnchor;
    showContextMenuHook_(menu);
    menuAnchor_.reset();
}

void ModuleComponent::parameterValueChanged(int parameterIndex, float newValue) {
    juce::ignoreUnused(newValue);

    // When bypass or mute changes, schedule a repaint on the message thread.
    // parameterValueChanged can be called from the audio thread — NEVER call
    // repaint() directly here.  SafePointer ensures the lambda is a no-op if
    // the component has been destroyed before the async call fires.
    if (module == nullptr)
        return;

    const auto& params = module->getParameters();
    if (parameterIndex < 0 || parameterIndex >= params.size())
        return;

    auto* param = dynamic_cast<juce::AudioProcessorParameterWithID*>(params[parameterIndex]);
    if (param == nullptr)
        return;

    if (param->paramID == "bypassed" || param->paramID == "muted") {
        juce::Component::SafePointer<ModuleComponent> safeThis(this);
        juce::MessageManager::callAsync([safeThis] {
            if (safeThis != nullptr)
                safeThis->repaint();
        });
    } else if (param->paramID == "poly") {
        // The module's channel layout just changed underneath its existing cables — re-anchor them
        // so a poly pair fans out to all voices and a mono pair collapses back to one.
        // Graph mutation is message-thread-only. The toggle-button path is already on that thread,
        // and running inline there keeps the rewire inside the parameter gesture's undo snapshot.
        if (juce::MessageManager::existsAndIsCurrentThread()) {
            applyPolyStateChange();
        } else {
            juce::Component::SafePointer<ModuleComponent> safeThis(this);
            juce::MessageManager::callAsync([safeThis] {
                if (safeThis == nullptr || safeThis->module == nullptr)
                    return;
                // Deferred, so the gesture's snapshot has already closed — take our own transaction.
                if (auto* undo = safeThis->undoManager)
                    undo->recordStructuralChange(safeThis->owner.getAudioEngine().getGraph(),
                                                 [safeThis] { safeThis->applyPolyStateChange(); });
                else
                    safeThis->applyPolyStateChange();
            });
        }
    } else if (param->paramID == "dualIO") {
        // Dual I/O only remaps visible jacks onto the same raw ch0/ch1 — tearing cables down
        // and rebuilding through resolvePolyLink would drop the right leg.
        if (juce::MessageManager::existsAndIsCurrentThread()) {
            applyDualIOLayoutChange();
        } else {
            juce::Component::SafePointer<ModuleComponent> safeThis(this);
            juce::MessageManager::callAsync([safeThis] {
                if (safeThis != nullptr)
                    safeThis->applyDualIOLayoutChange();
            });
        }
    } else if (param->paramID == "macroCount") {
        // Resizing touches the component tree and the graph, so it must happen on the message
        // thread even though this callback can arrive from the audio thread.
        juce::Component::SafePointer<ModuleComponent> safeThis(this);
        juce::MessageManager::callAsync([safeThis] {
            if (safeThis != nullptr)
                safeThis->applyMacroCountChange();
        });
    } else if (getType(module) == ModuleType::ADSR &&
               (param->paramID == "attack" || param->paramID == "hold" || param->paramID == "decay" ||
                param->paramID == "sustain" || param->paramID == "release" || param->paramID == "attackCurve" ||
                param->paramID == "decayCurve" || param->paramID == "releaseCurve" || param->paramID == "attackDiv" ||
                param->paramID == "holdDiv" || param->paramID == "decayDiv" || param->paramID == "releaseDiv" ||
                param->paramID == "tempoSync")) {
        // Ms params, *Div and tempoSync (tempo mode): keep the envelope graph in sync with knob
        // drags, combo picks, automation, undo/redo and preset loads. syncEnvelopeCurveFromParams
        // itself no-ops while envelopeCurveGestureActive (a live graph drag is already the source
        // of truth for that span); a combo pick never sets that flag, so it always rebuilds here.
        if (juce::MessageManager::existsAndIsCurrentThread()) {
            syncEnvelopeCurveFromParams();
        } else {
            juce::Component::SafePointer<ModuleComponent> safeThis(this);
            juce::MessageManager::callAsync([safeThis] {
                if (safeThis != nullptr)
                    safeThis->syncEnvelopeCurveFromParams();
            });
        }
    } else if (getType(module) == ModuleType::LFO && (param->paramID == "shape" || param->paramID == "bipolar")) {
        // Shape decides whether the Custom-wave section shows at all; bipolar decides its
        // fill baseline. Both funnel into the same visibility+resize pass (combo click, preset
        // load, undo, automation).
        if (juce::MessageManager::existsAndIsCurrentThread()) {
            syncLfoCustomSectionVisibility();
        } else {
            juce::Component::SafePointer<ModuleComponent> safeThis(this);
            juce::MessageManager::callAsync([safeThis] {
                if (safeThis != nullptr)
                    safeThis->syncLfoCustomSectionVisibility();
            });
        }
    }
}

void ModuleComponent::applyMacroCountChange() {
    if (module == nullptr || dynamic_cast<MacroControlModule*>(module) == nullptr)
        return;

    // The jacks fade with the count (MacroJackFade); a glide that began (or runs) already made room and dropped the
    // routings left on vanished jacks, and the cables on them retract (their picture was taken as the gesture began).
    auto* jacks = heightGlideForTest().jacks();
    if (auto* bank = dynamic_cast<ModuleBase*>(module); jacks != nullptr && bank != nullptr)
        jacks->changeCount(bank->getVisibleOutputPortCount());
    if (!updateLayoutGliding())
        owner.handleModuleResized(this);
    if (jacks != nullptr)
        if (auto retract = std::exchange(jacks->afterChange, {}))
            retract();
    repaint();
}

void ModuleComponent::captureLogicalPortMaps() {
    cachedInputPortMap.clear();
    cachedOutputPortMap.clear();

    auto* modBase = dynamic_cast<ModuleBase*>(module);
    if (modBase == nullptr)
        return;

    for (int raw = 0; raw < modBase->getTotalNumInputChannels(); ++raw)
        cachedInputPortMap.push_back(modBase->mapInputChannel(raw));
    for (int raw = 0; raw < modBase->getTotalNumOutputChannels(); ++raw)
        cachedOutputPortMap.push_back(modBase->mapOutputChannel(raw));
}

void ModuleComponent::applyPolyStateChange() {
    if (module == nullptr)
        return;

    const auto previousInputMap = cachedInputPortMap;
    const auto previousOutputMap = cachedOutputPortMap;
    captureLogicalPortMaps(); // adopt the new layout before the graph is touched
    owner.rewireForPolyChange(this, previousInputMap, previousOutputMap);
    updateLayout();
    owner.handleModuleResized(this);
    repaint();
}

void ModuleComponent::updateDualIOTooltip() {
    if (dualIOButton == nullptr)
        return;
    const bool dual = dynamic_cast<ModuleBase*>(module) != nullptr && static_cast<ModuleBase*>(module)->isDualIO();
    // Master's two stereo blocks (Mix and Direct) each fold into one jack, so its wording names them.
    if (dynamic_cast<MasterModule*>(module) != nullptr) {
        dualIOButton->setTooltip(dual ? "Dual I/O on - separate Left and Right jacks for Mix and Direct"
                                      : "Dual I/O off - one Mix jack and one Direct jack (Left + Right)");
        return;
    }
    dualIOButton->setTooltip(dual ? "Dual I/O on - separate Left and Right jacks"
                                  : "Dual I/O off - one Audio jack (Left + Right)");
}

void ModuleComponent::applyDualIOLayoutChange() {
    if (module == nullptr)
        return;

    // The jacks and their cables glide from where they are drawn (DualIOJackGlide): the old layout is read before the
    // card adopts the new one, the glide starts once it is laid out there, and the card's height glides with them. A
    // multi-output plugin's strip moves its own jacks (HostedOutputsStrip), so its card takes no second glide.
    auto* glide = hostedOutputs_ == nullptr ? dualIOGlide_.get() : nullptr;
    if (glide != nullptr)
        glide->captureBefore();
    captureLogicalPortMaps();
    updateDualIOTooltip();
    owner.completeStereoPairConnections(this);
    if (!updateLayoutGliding())
        owner.handleModuleResized(this);
    if (glide != nullptr)
        glide->start();
    repaint();
}

void ModuleComponent::parameterGestureChanged(int parameterIndex, bool gestureIsStarting) {
    // A Controllers gesture: the cables are pictured before the count changes, so the ones on a jack that goes retract.
    if (gestureIsStarting && module != nullptr && getType(module) == ModuleType::MacroControl &&
        juce::MessageManager::existsAndIsCurrentThread()) {
        auto* jacks = heightGlideForTest().jacks();
        auto* param = juce::isPositiveAndBelow(parameterIndex, module->getParameters().size())
                          ? dynamic_cast<juce::AudioProcessorParameterWithID*>(module->getParameters()[parameterIndex])
                          : nullptr;
        if (jacks != nullptr && param != nullptr && param->paramID == "macroCount")
            jacks->afterChange = [this, before = owner.snapshotCablesForRetract()] {
                owner.retractCablesGoneSince(before, false);
            };
    }
    if (!undoManager || module == nullptr)
        return;

    if (gestureIsStarting) {
        // Capture full graph snapshot at gesture start
        gestureStartValues[parameterIndex] = 1.0f; // flag that gesture is active
        undoManager->captureBeforeState(owner.getAudioEngine().getGraph());
    } else {
        auto it = gestureStartValues.find(parameterIndex);
        if (it != gestureStartValues.end()) {
            // Capture after snapshot and push as undo action
            undoManager->pushSnapshotFromCapture(owner.getAudioEngine().getGraph());
            gestureStartValues.erase(it);
        }
    }
}

juce::PopupMenu ModuleComponent::buildMacroPortContextMenu() {
    juce::PopupMenu m;
    const auto ownership = owner.getMacroController().macroPortOwnerFor(nodeId);

    if (ownership.macro != nullptr && ownership.port != nullptr) {
        const juce::String macroId = ownership.macro->id;
        const juce::String uuid = ownership.port->nodeUuid;
        m.addItem("Rename Port...", [this, macroId, uuid] { owner.promptRenameMacroPort(macroId, uuid); });
        m.addItem("Configure I/O...", [this, macroId] { owner.promptConfigureMacroIO(macroId); });
        // A stereo port switches between one stereo jack and two (Left/Right) jacks in one undo step; both legs stay
        // wired on both sides of the port (MacroGroupController::changeMacroPortShape).
        if (const auto shape = owner.getMacroController().stereoPortShape(uuid); shape.has_value()) {
            m.addItem(*shape == MacroPortShape::Stereo ? "Join into One Stereo Jack" : "Split into Left/Right Jacks",
                      [this, macroId, uuid] { owner.getMacroController().toggleStereoPortSplit(macroId, uuid); });
        }
        m.addSeparator();
        // Drops the cable by default, splicing it back together only when the "splice the
        // cable back" preference is on — MacroGroupController::deleteMacroPortManually, the SAME
        // entry point Configure I/O's own Delete Port button uses, so the two never disagree.
        m.addItem("Delete Port",
                  [this, macroId, uuid] { owner.getMacroController().deleteMacroPortManually(macroId, uuid); });
    } else {
        // Defensive: macroPortOwnerFor's own header comment says this shouldn't happen (every
        // port node is constructed as a macro member with a matching MacroPort entry), but a port
        // node still needs SOME way out of the graph rather than none at all if it ever does.
        m.addItem("Delete Port", [this] {
            owner.setSelectedNodes({nodeId});
            owner.deleteSelection();
        });
    }

    return m;
}

juce::PopupMenu ModuleComponent::buildModuleContextMenu() {
    juce::PopupMenu m;

    // Selection actions. Offered whenever this module is selected — a
    // single-module snippet is legal, it is just a group of one.
    const int selectionCount = owner.getSelectionCount();
    const juce::String groupSuffix =
        selectionCount > 1 ? " " + juce::String(selectionCount) + " Modules" : juce::String();

    m.addItem("Copy" + groupSuffix, [this] { owner.copySelection(); });
    m.addItem("Duplicate" + groupSuffix, [this] { owner.duplicateSelection(); });

    // Paste lands next to whatever was copied, not on this module — pasting on top of the
    // card the menu was opened from would hide the thing that just arrived.
    const int clipboardCount = owner.getClipboardModuleCount();
    juce::PopupMenu::Item paste(clipboardCount > 1 ? "Paste " + juce::String(clipboardCount) + " Modules" : "Paste");
    paste.setEnabled(clipboardCount > 0);
    paste.action = [this] { owner.pasteClipboard(); };
    m.addItem(paste);

    m.addItem(selectionCount > 1 ? "Save Selection as Snippet..." : "Save as Snippet...", [this] {
        if (owner.onSaveSnippetRequested)
            owner.onSaveSnippetRequested();
    });
    if (selectionCount > 1) {
        // Deliberately calls requestGroupSelectionIntoMacro() directly, NOT the Cmd+G dispatch
        // (GraphEditor::groupOrToggleSelectionMacros) — a menu item names one verb
        // ("Create Macro") and must keep doing exactly what it says, even for a selection of
        // whole macros that Cmd+G would only toggle (grouping them nests them).
        // requestGroupSelectionIntoMacro() gates the auto-port-preference modal
        // (docs/macros/auto-ports.md#auto-creating-ports-when-grouping) the same way Cmd+G does.
        m.addItem("Create Macro from " + juce::String(selectionCount) + " Modules",
                  [this] { owner.requestGroupSelectionIntoMacro(); });
        m.addItem("Delete " + juce::String(selectionCount) + " Selected Modules",
                  [this] { owner.getMacroController().requestDeleteSelection(); });
    }

    // "Make Channel" for the chain this selection belongs to (shown only when one resolves, disabled once it already
    // has a channel), and "Duplicate into Channel" when this module is shared into a channel macro from outside it
    // (see docs/mixer/mixer.md#make-channel-and-shared-modules).
    owner.addMakeChannelMenuItem(m);
    owner.addDuplicateIntoChannelMenuItems(m, nodeId);

    // Cmd+Alt+G's toggle, reachable from a member module's own menu too: an expanded
    // macro's card (the collapsed card's own menu) doesn't exist while expanded, so this
    // is the only always-reachable UI for the round trip. Shown for either state now —
    // toggleSelectionMacrosCollapsed() picks the right direction from the touched
    // macro's own current state, matching the label offered here.
    const auto* macro = owner.getMacroController().macroForNode(nodeId);
    if (macro != nullptr)
        m.addItem(macro->collapsed ? "Expand Macro" : "Collapse Macro",
                  [this] { owner.getMacroController().toggleSelectionMacrosCollapsed(); });
    // A top-level escape hatch for the single most common macro-membership gesture — right-
    // click a member module you want OUT, without hunting for the nested "Macro: <name>" submenu's
    // own "Remove from Macro" item.
    // Acts on THIS module alone via removeNodeFromMacro(nodeId), never the live selection — so it
    // behaves the same whether or not this module happens to be selected, unlike the submenu's own
    // item (which reads live selection, correctly retargeted to just this module by mouseDown()
    // above before this menu was ever built). Never reached for a port module in the first place —
    // mouseDown() routes isMacroPortType(getType(module)) to buildMacroPortContextMenu() instead,
    // this method's own early-return above — so `macro != nullptr` here always means an ordinary
    // member.
    if (macro != nullptr)
        m.addItem("Remove from Macro", [this] { owner.getMacroController().removeNodeFromMacro(nodeId); });

    m.addSeparator();

    // Bypass toggle (only for actual modules)
    if (auto* mod = dynamic_cast<ModuleBase*>(module)) {
        m.addItem(mod->isBypassed() ? "Enable Module" : "Bypass Module", [this] {
            if (auto* mod = dynamic_cast<ModuleBase*>(module)) {
                mod->setBypassed(!mod->isBypassed());
                repaint();
            }
        });
        m.addSeparator();
    }

    // "Edit Layout...", "Control Style..." and a hosted plugin's "Add control from plugin window...".
    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    synth::appendLayoutAndStyleMenuItems(m, *this);

    // "Rename" and "Replace with..." (a searchable picker of every module type and scanned hosted plugin) show their
    // live keyboard bindings; each appears only where its command is allowed (canRename / canReplace).
    const auto keyText = [this](const char* actionId) {
        const auto* shortcuts = owner.getCardKeyboard().getShortcutManager();
        const auto key = shortcuts != nullptr ? shortcuts->getBinding(actionId) : juce::KeyPress();
        return key.isValid() ? key.getTextDescriptionWithIcons() : juce::String();
    };
    if (canRename()) {
        juce::PopupMenu::Item renameItem("Rename");
        renameItem.shortcutKeyDescription = keyText("renameSelectedModule");
        renameItem.action = [safeThis] {
            if (safeThis != nullptr)
                safeThis->beginTitleRename();
        };
        m.addItem(renameItem);
    }
    if (canReplace()) {
        juce::PopupMenu::Item replaceItem("Replace with...");
        replaceItem.shortcutKeyDescription = keyText("replaceSelectedModule");
        replaceItem.action = [safeThis] {
            if (safeThis != nullptr)
                safeThis->beginReplace(safeThis->menuPopoverAnchor());
        };
        m.addItem(replaceItem);
    }
    if (canRename() || canReplace())
        m.addSeparator();

    // Greyed out, with the reason in the label (PopupMenu items have no tooltip), for the output dock's protected
    // cards.
    const auto deleteRefusal = owner.outputDockDeleteRefusal(nodeId);
    juce::PopupMenu::Item deleteItem(deleteRefusal.isEmpty() ? juce::String("Delete Module")
                                                             : "Delete Module (" + deleteRefusal + ")");
    deleteItem.setEnabled(deleteRefusal.isEmpty());
    deleteItem.action = [this] { owner.deleteModule(this); };
    m.addItem(deleteItem);

    // This module's own menu also offers the macro it belongs to, as an appended submenu — never folded into the items
    // above, and never built when this module is in no macro (a module in no macro sees no change at all).
    // buildMacroMenu itself selects THIS macro before running its "Ungroup"/"Save as Snippet..." items (see its
    // own comment), which is what makes it safe to graft on here without disturbing the module selection the rest of
    // this menu (Copy/Duplicate/Delete Module, above) acts on: nothing in THIS method calls selectMacro, so the module
    // retargeted at the top of mouseDown() stays selected right up until a macro submenu item actually fires
    // (see docs/macros/menu-and-membership.md#the-macro-menus-entry-points).
    if (macro != nullptr)
        m.addSubMenu("Macro: " + macro->name, owner.buildMacroMenu(macro->id));

    return m;
}

// A double-click on a jack: the knob's mod dot answers a knob-bound CV jack; several cables keep the port connections
// panel open (nothing disconnected); a single cable is disconnected. An unconnected jack does nothing.
void ModuleComponent::portDoubleClicked(const Port& port) {
    if (!owner.isPortConnected(this, port.index, port.isInput, port.isMidi))
        return;
    auto& portPanel = owner.getPortPanel();
    if (port.isInput && !port.isMidi && handleModJackDoubleClick(port.index)) {
        portPanel.cancelPendingOpen(); // the knob's own panel answers this double-click
        portPanel.close();
    } else if (!portPanel.keepPanelForDoubleClick(*this, port)) {
        owner.disconnectPort(this, port.index, port.isInput, port.isMidi);
    }
}

void ModuleComponent::mouseDown(const juce::MouseEvent& e) {
    // Clicking anywhere on a card commits an open inline title editor — this card's or another's.
    // FIRST, before the child-control guard below returns, so a press on a knob dismisses it too.
    // A press inside the editor itself never reaches here: it is a plain child with no mouse
    // listener registered on it, so JUCE delivers that press to the editor.
    owner.commitAnyOpenTitleRename();

    // A press on the card's own body (header, a label, empty space) selects the card without
    // stepping inside it. JUCE would otherwise hand focus to the card's first focusable child, which
    // then wears a focus ring nobody asked for; keyboard entry is Return / Tab (enterFromKeyboard).
    // A press on a control keeps the focus that control just took.
    if (!isOnKeyboardControl(e.eventComponent))
        focusForKeyboard(&owner);

    // A click that landed on a CHILD control this component attached itself to as a
    // MouseListener (currently just the generic auto-UI sliders — see createControls()) rather
    // than on this component's own body. e.getPosition() below is in THAT CHILD's local space, not
    // this one's, so none of the body-click geometry further down may run against it — checked
    // first, by identity against `sliders` (index-parallel to `sliderParams`, exactly like
    // reflectParameterValue()'s lookup).
    if (e.eventComponent != this) {
        if (e.mods.isPopupMenu() && showMacroWidgetMenu(*e.eventComponent))
            return;
        for (int i = 0; i < sliders.size(); ++i) {
            if (sliders[i] == e.eventComponent) {
                if (e.mods.isPopupMenu()) {
                    if (sliderParams[i] != nullptr) {
                        showAutomateMenuForSlider(sliderParams[i]);
                    } else if (const auto* entry = midiLearnableRegistry_.find(e.eventComponent);
                               entry != nullptr && entry->hosted && entry->param != nullptr) {
                        // A hosted-plugin card knob -- sliderParams[i] is always null for
                        // these (a hosted parameter is not a RangedAudioParameter), so the registry
                        // is what supplies its identity for "Automate..." + MIDI Learn.
                        showHostedKnobMenu(entry->paramId, entry->param->getName(100));
                    }
                }
                return;
            }
        }
        // Every other learnable control (toggles, combos, header buttons, bespoke-
        // card knobs already matched above via `sliders`, hosted toggles/choices) -- ONE registry
        // lookup rather than a new per-kind identity loop
        // (docs/control/midi-remote-ui.md#right-click-midi-learn--coverage, Source/UI/CLAUDE.md).
        // No "Automate" item here: that has only ever existed for sliders (built-in or hosted knob,
        // both handled above).
        if (e.mods.isPopupMenu()) {
            // A part of a composite control (a stepper's buttons) resolves to the registered control.
            const MidiLearnableRegistry::Entry* found = nullptr;
            for (auto* c = e.eventComponent; found == nullptr && c != nullptr && c != this; c = c->getParentComponent())
                found = midiLearnableRegistry_.find(c);
            if (const auto* entry = found) {
                if (entry->hosted) {
                    if (entry->param != nullptr)
                        showMidiLearnOnlyMenu(entry->paramId, entry->param->getName(100));
                } else if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(entry->param)) {
                    showMidiLearnOnlyMenu(ranged);
                }
            }
        }
        return; // some other attached child's own click — nothing for the module body to do
    }

    if (!e.mods.isPopupMenu() && pickUpParkedDot(e)) // a parked end's dot picks its cable up, as a knob's does
        return;
    auto port = getPortForPoint(e.getPosition());
    if (port) {
        if (e.mods.isPopupMenu()) {
            // Right click -> Disconnect
            juce::PopupMenu m;
            m.addItem("Disconnect",
                      [this, port] { owner.disconnectPort(this, port->index, port->isInput, port->isMidi); });

            m.showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
        } else if (e.getNumberOfClicks() >= 2 && owner.getDoubleClickPortDisconnectEnabled()) {
            // Intercept the second click so it does not start another cable drag.
            portDoubleClicked(*port);
            return;
        } else {
            // Start Connection Drag
            owner.beginConnectionDrag(this, port->index, port->isInput, port->isMidi, e.getScreenPosition());
        }
    } else {
        // Click on Body
        if (getType(module) == ModuleType::Attenuverter)
            return; // cannot drag

        // Docked macro-port widget: not individually selectable or draggable via a
        // LEFT click — its position is fully derived by GraphEditor::dockMacroPortWidgets()
        // against its macro's hull (docs/macros/ports.md#how-a-port-is-drawn), and a body drag/select here would fight
        // that on every layout pass. A WHOLE-macro drag (via the collapsed card, or selecting the
        // macro through selectMacro()) still carries it along: that path adds every member —
        // ports included — to the selection directly, never through this component's own
        // mouseDown, so it is unaffected by this early return.
        //
        // RIGHT-click is the one deliberate exception — falls through to the right-button branch below, which opens
        // buildMacroPortContextMenu() instead of the generic module menu, rather than leaving the
        // port with no delete affordance of its own once its macro is gone (ungroup) or Configure
        // I/O is otherwise inconvenient to reach.
        if (isMacroPortType(getType(module)) && !e.mods.isRightButtonDown())
            return;

        // Double-click the HEADER opens the inline rename. Intercepted here, before any drag is
        // armed, exactly like the port double-click above: the first click of the pair has already
        // armed (and its mouseUp disarmed) a body drag, and letting the second click arm another one
        // would leave bodyDragActive set under an open editor, so the next stray mouseDrag would
        // move the card out from under the cursor. Returning before dragStartPosition/bodyDragActive
        // are touched is what keeps the two gestures from fighting.
        if (e.getNumberOfClicks() >= 2 && !e.mods.isRightButtonDown() && e.getPosition().y < kHeaderHeight) {
            beginTitleRename();
            return;
        }

        // TRUE right button only, deliberately not isPopupMenu(): on macOS JUCE defines
        // popupMenuClickModifier as (rightButtonModifier | ctrlModifier), so isPopupMenu() is also
        // true for Ctrl+LEFT-click — and Ctrl+left-click is the insert-between drag modifier plus
        // the additive-selection toggle (see below). A card cannot open a menu and start a drag from
        // the same press, so the legacy one-button-mouse affordance loses here; right-click and
        // two-finger tap still open the menu on every platform.
        if (e.mods.isRightButtonDown()) {
            showContextMenu();
        } else {
            // ---- Selection semantics + Ctrl insert-between -----------------
            //
            // Ctrl+CLICK is an additive-select toggle and Ctrl+DRAG is an insert-between move, and
            // at mouse-down those are indistinguishable — so we arm BOTH and let mouse-up decide,
            // the same deferred classification the piano roll uses for Cmd on a note body
            // (cmdToggleNote_). The drag has to win at press time because it needs state (dragger,
            // undo capture, landing ghost) that cannot be conjured later; the toggle is the one that
            // can be completed retroactively, so mouseUp finishes it only if nothing moved.
            //
            // The selection is COLLAPSED onto this module for the duration, not added to: a group
            // drag suppresses smart connections entirely (shouldOfferSmartConnections) and moves
            // every member, so a leftover multi-selection would silently disable insert. The
            // pre-press selection is restored in mouseUp if the press turns out to be a click.
            //
            // Ctrl is tested BEFORE the additive modifiers and that ordering is load-bearing: on
            // Windows/Linux JUCE defines commandModifier AS ctrlModifier, so isCommandDown() is true
            // whenever Ctrl is down. Testing additive first would early-return there and a Ctrl+drag
            // could never arm the dragger — insert would be macOS-only. Taking this branch keeps
            // Ctrl+click toggling on those platforms anyway, via the deferred completion below. The
            // SAME reasoning is why the Cmd branch just below can never fire on Windows/Linux either
            // — this Ctrl branch already claimed the press there.
            //
            // reparentArmed is decided AFTER this chain (see computeReparentArmed), from Cmd or the
            // drag-without-Cmd preference — deliberately NOT from "which branch fired"
            // (ctrlTogglePending || cmdReparentPending), which is also true for a PLAIN macOS
            // Ctrl+drag (Ctrl and Cmd are genuinely distinct keys there). Gating on that instead
            // would silently compound the shipped insert-between gesture with a join/leave it was
            // never designed to also do — exactly what this member exists to
            // prevent. On Windows/Linux the two keys cannot be told apart at press time at all
            // (isCommandDown() is true whenever Ctrl is), so reparentArmed is true there and mouseUp
            // arbitrates by whether the drag actually crossed a hull (see mouseUp's own comment).

            plainClickCollapsePending = !e.mods.isCtrlDown() && !e.mods.isCommandDown() && !e.mods.isShiftDown() &&
                                        owner.isNodeSelected(nodeId) && owner.getSelectedNodes().size() > 1;

            if (e.mods.isCtrlDown()) {
                ctrlTogglePending = true;
                ctrlPressSelection = owner.getSelectedNodes();
                owner.selectModule(nodeId, false);
            } else if (e.mods.isCommandDown()) {
                // Cmd+drag across an expanded macro's hull JOINS/LEAVES that macro; Cmd+CLICK
                // (no movement) is still an additive-select toggle. Mirrors ctrlTogglePending exactly
                // — arm BOTH the deferred toggle and the drag, collapse the selection onto this
                // module, and fall through to the shared arming code below (never `return` here).
                cmdReparentPending = true;
                cmdPressSelection = owner.getSelectedNodes();
                owner.selectModule(nodeId, false);
            } else if (e.mods.isShiftDown()) {
                // Shift-click toggles membership and does NOT begin a drag: a modifier-click is
                // an edit to the selection, not a move.
                owner.selectModule(nodeId, true);
                return;
            } else if (!owner.isNodeSelected(nodeId)) {
                // A plain click on an already-selected module keeps the whole group intact so it can
                // be dragged; clicking anything else collapses the selection onto it.
                owner.selectModule(nodeId, false);
            }

            // After the selection handling above, so the preference's single-module gate sees the
            // selection this press actually leaves behind.
            reparentArmed = computeReparentArmed(e.mods);

            dragStartPosition = getPosition();
            bodyDragActive = true;
            // The macro borders as they are at press, before the card moves; kept even when reparent is not
            // armed yet, since Cmd can arm it mid-drag.
            owner.beginMacroDragFreeze(nodeId);
            if (undoManager)
                undoManager->captureBeforeState(owner.getAudioEngine().getGraph());
            dragger.startDraggingComponent(this, e);
            owner.getEdgeScroll().beginCardDrag(*this, e.getEventRelativeTo(this).getPosition());
            // Record every selected module's origin so they can all follow this one.
            owner.beginSelectionDrag(nodeId);
            // Show grid + ghost for this module-body drag.
            owner.getDragDropController().beginDragPreview(getWidth(), getHeight(), getNodeId());
        }
    }
}

juce::String ModuleComponent::cardTitle() const { return owner.getModuleTitle(nodeId, module); }

// No header means nothing to rename here -- Configure I/O renames the PORT (its own name).
bool ModuleComponent::canRename() const {
    return module != nullptr && getType(module) != ModuleType::Attenuverter && !isMacroPortType(getType(module));
}

// Shared by the context menu and the Replace Module command so the two cannot disagree. Audio Input is a
// ModuleBase but a singleton I/O node: replacing it would leave the patch with no way to get the device's
// input in, and the library row it came from greyed out.
bool ModuleComponent::canReplace() const {
    return dynamic_cast<ModuleBase*>(module) != nullptr && !GraphEditor::isSingletonIOModule(module->getName());
}

void ModuleComponent::beginReplace(std::optional<juce::Rectangle<int>> anchor) {
    if (!canReplace())
        return;
    std::optional<synth::PluginIdentity> hostedIdentity;
    if (auto* hosted = dynamic_cast<synth::HostedPluginModule*>(module))
        hostedIdentity = hosted->getIdentity();
    synth::ui::showReplacePicker(owner, *this, getType(module), hostedIdentity, anchor);
}

void ModuleComponent::beginTitleRename() {
    if (!canRename())
        return;

    // Any editor already open commits first, and that mutates the graph — so nothing may hold state
    // across it. Same ordering as TimelineRulerComponent::beginRenameMarker.
    finishTitleRename(true);

    titleEditor = std::make_unique<juce::TextEditor>("moduleTitleRenameEditor");
    titleEditor->setComponentID("moduleTitleRenameEditor");
    titleEditor->setMultiLine(false);
    titleEditor->setReturnKeyStartsNewLine(false);
    titleEditor->setJustification(juce::Justification::centred);
    titleEditor->setInputRestrictions(synth::kMaxModuleDisplayNameChars);
    // Seeded with what the header currently SHOWS, so a first rename starts from "Chorus 2" rather
    // than from an empty box the user has to retype.
    titleEditor->setText(cardTitle(), juce::dontSendNotification);
    titleEditor->setBounds(2, 1, std::max(40, getWidth() - 4), kHeaderHeight - 2);
    titleEditor->onReturnKey = [this] { finishTitleRename(true); };
    titleEditor->onEscapeKey = [this] { finishTitleRename(false); };
    // Clicking away commits; Escape is the only cancel. Matches every other in-place rename here.
    titleEditor->onFocusLost = [this] { finishTitleRename(true); };
    addAndMakeVisible(*titleEditor);
    titleEditor->selectAll();
    titleEditor->grabKeyboardFocus();
}

void ModuleComponent::finishTitleRename(bool commit) {
    if (titleEditor == nullptr)
        return;

    // Detach FIRST: destroying the editor moves focus off it, which fires onFocusLost, which
    // re-enters here and finds a null editor and stops.
    auto editor = std::move(titleEditor);
    const juce::String typed = editor->getText();
    editor.reset();

    if (!commit)
        return;

    // Typing the auto-numbered name back is the same as having no custom title, so it stores as
    // blank and keeps following the numbering instead of freezing today's number in place.
    owner.setModuleDisplayName(
        nodeId, typed.trim() == synth::moduleTitle(juce::NamedValueSet(), module) ? juce::String() : typed);
    setTitle(cardTitle());
    setComponentID("card:" + cardTitle());
    repaint();
}

void ModuleComponent::moved() {
    // JUCE dropped the card's picture for a move while not showing; a move changes nothing it draws.
    if (rasterCache != nullptr)
        rasterCache->noteMoved();
    if (module != nullptr)
        owner.updateModulePosition(this);
}

// The ONE decision for "can this body drag reparent right now", shared by mouseDown's latch and
// mouseDrag's live re-derivation so the two can never drift apart.
//
// Cmd always arms it. The drag-without-Cmd preference arms it for a plain drag too, with two
// exclusions that are correctness rules, not taste:
//  - Ctrl held never arms it via the preference: on macOS a Ctrl+drag is the shipped insert-between
//    gesture and must stay that alone (on Windows/Linux Ctrl IS Cmd, so isCommandDown() above
//    already covers it and mouseUp arbitrates by hull crossing).
//  - Only a SINGLE-module drag arms it. A plain press on an already-selected module of a
//    multi-selection keeps the whole group (mouseDown), and a latched reparentArmed would then
//    reparent just the grabbed module in mouseUp and skip finalizeSelectionDrag, leaving the
//    group's drag state armed and the other members unresolved. Cmd cannot hit this, because a
//    Cmd press collapses the selection onto the module first.
bool ModuleComponent::computeReparentArmed(const juce::ModifierKeys& mods) const {
    if (owner.isOutputDockNode(nodeId))
        return false; // the output dock never joins or leaves a macro
    if (mods.isCommandDown())
        return true;
    return owner.getMacroDragWithoutCmdEnabled() && !mods.isCtrlDown() && owner.getSelectionCount() <= 1;
}

void ModuleComponent::mouseDrag(const juce::MouseEvent& e) {
    owner.getEdgeScroll().notePointer(e); // before the card moves under the event
    // A cable first: the press point is re-read against the card's current spot, so one a row pushed misses its jack.
    if (owner.isCableDragFrom(*this) || getPortForPoint(e.getMouseDownPosition())) {
        owner.dragConnection(e.getScreenPosition());
    } else {
        if (!bodyDragActive)
            return; // modifier-click toggled selection; the dragger was never armed
        dragger.dragComponent(this, e, nullptr);
        // Held at the canvas origin: the drop slides the patch instead (GraphEditor::slidePatchForEdgeDrop).
        setTopLeftPosition(dragStartPosition + owner.clampDragDeltaToCanvas(getPosition() - dragStartPosition));
        setTopLeftPosition(owner.getEdgeScroll().keepGrabInView(*this)); // stays in view
        // An output-dock card only moves vertically (its x is derived); the rest of the dock follows its y.
        if (owner.isOutputDockNode(nodeId)) {
            setTopLeftPosition(dragStartPosition.x, getY());
            owner.carryOutputDockWith(this);
        }
        if (getPosition() != dragStartPosition)
            synth::ui::showDragCursor(*this); // the move has really started
        // Carry every other selected module by the same delta from its own recorded origin.
        owner.dragSelectionBy(getPosition() - dragStartPosition, this);
        // Update the landing ghost to follow the live drag position.
        owner.getDragDropController().updateDragPreview(getPosition());
        owner.refreshCanvasFrame(CanvasFrame::Mode::GrowOnly); // the frame steps out ahead of the card

        // Gap 3: re-derive reparentArmed live for a SINGLE-module drag, so Cmd pressed or released
        // mid-drag arms/disarms reparent on the spot instead of only whatever mouseDown latched —
        // see reparentArmed's own comment on ModuleComponent.h. A multi-selection group drag never
        // touches the flag here; it keeps mouseDown's latch for its whole gesture, unchanged (and
        // computeReparentArmed never latches it true for a group in the first place).
        if (!owner.isSelectionDragActive())
            reparentArmed = computeReparentArmed(e.mods);

        // Gated on reparentArmed, NOT on ctrlTogglePending || cmdReparentPending — the latter is also true for a plain
        // macOS Ctrl+drag, which must never highlight or act on a hull crossing (see reparentArmed's own comment on
        // ModuleComponent.h). The CENTRE, not the top-left, is what macroDragJoinOrLeaveTarget tests against
        // (docs/macros/ports.md). A group drag outlines its own target (updateGroupDropCandidate): left alone here.
        if (reparentArmed)
            owner.updateMacroDragCandidate(nodeId, getBounds().getCentre());
        else if (!owner.isSelectionDragActive())
            owner.clearMacroDragCandidate(/*keepFrozenBorders=*/true);

        if (auto* p = getParentComponent())
            p->repaint();
    }
}

void ModuleComponent::showContextMenu(std::optional<juce::Rectangle<int>> screenAnchor) {
    menuAnchor_ = screenAnchor;
    // The popovers this menu's items open point where the menu was opened, not where the pointer is when an item runs.
    if (screenAnchor.has_value())
        menuPopoverAnchor_.reset();
    else
        menuPopoverAnchor_ = synth::ui::popoverAreaAtPoint(synth::ui::popoverPointerPosition());

    // A docked macro-port widget gets its OWN small menu (Delete, plus Rename/Configure
    // I/O when its macro is still alive) rather than the generic module menu below — it
    // has no Copy/Duplicate/Bypass/Replace concept, and is never part of the ordinary
    // module selection, so there is nothing for a selection retarget to do here either.
    if (isMacroPortType(getType(module))) {
        auto menu = buildMacroPortContextMenu();
        showContextMenuHook_(menu);
        menuAnchor_.reset();
        return;
    }

    // Right-clicking outside the current selection retargets it to this module, so the
    // menu always acts on something the user can see is selected. This has to run BEFORE
    // buildModuleContextMenu() below reads owner.getSelectionCount() / builds its items,
    // not folded into that method itself: it is a real side effect of the CLICK, whereas
    // buildModuleContextMenu() also needs to be callable standalone (from a test) without
    // repeating a gesture that already happened.
    if (!owner.isNodeSelected(nodeId))
        owner.selectModule(nodeId, false);

    auto menu = buildModuleContextMenu();
    showContextMenuHook_(menu);
    menuAnchor_.reset();
}

void ModuleComponent::showRealContextMenu(juce::PopupMenu& menu) {
    const auto options = synth::ui::contextMenuOptions(menuAnchor_);
    menu.showMenuAsync(menuAnchor_ ? options.withInitiallySelectedItem(kModulateItemId) : options);
}

void ModuleComponent::mouseUp(const juce::MouseEvent& e) {
    // A release heard as a control's listener is in that control's space, never a jack click.
    const auto port = e.eventComponent == this ? getPortForPoint(e.getMouseDownPosition()) : std::nullopt;
    if (!port && e.eventComponent == this && owner.isCableDragFrom(*this)) {
        owner.endConnectionDrag(e.getScreenPosition());
        return;
    }
    if (port) {
        owner.endConnectionDrag(e.getScreenPosition());
        owner.getPortPanel().jackReleased(*this, *port, e); // a plain click on the jack opens its connections panel
        return;
    }

    if (!bodyDragActive)
        return;
    bodyDragActive = false;
    owner.getEdgeScroll().end();
    synth::ui::endDragCursor(*this); // first: the release below may rebuild and destroy this card

    const bool moved = getPosition() != dragStartPosition;
    const bool collapseOnClick = plainClickCollapsePending && !moved;
    plainClickCollapsePending = false;

    // Captured into a local BEFORE clearing the member below — mouseUp's own reparent-vs-plain-finalize choice further
    // down still needs it, and this is the ONE gate for that choice (see reparentArmed's own comment on
    // ModuleComponent.h for why it is NOT `ctrlTogglePending || cmdReparentPending`).
    const bool wasReparentArmed = reparentArmed;
    reparentArmed = false;

    // Ctrl/Cmd-press armed a drag AND a pending selection toggle at once; the press turning out to be a click is what
    // decides it was really the toggle. Restore the selection the press collapsed and flip this module's membership. A
    // Ctrl/Cmd+DRAG leaves the collapsed single selection alone, exactly like a plain drag does.
    if (ctrlTogglePending) {
        if (!moved) {
            owner.setSelectedNodes(ctrlPressSelection);
            owner.selectModule(nodeId, true); // additive: toggles membership
        }
        ctrlTogglePending = false;
        ctrlPressSelection.clear();
    }
    if (cmdReparentPending) {
        // Cmd+CLICK (no movement) mirrors Ctrl's deferred toggle exactly.
        if (!moved) {
            owner.setSelectedNodes(cmdPressSelection);
            owner.selectModule(nodeId, true);
        }
        cmdReparentPending = false;
        cmdPressSelection.clear();
    }

    if (!moved) {
        // Click without movement: drop the recorded origins without re-resolving positions.
        owner.cancelSelectionDrag();
        owner.clearMacroDragCandidate();
        owner.getDragDropController().endDragPreview();
        // A plain click on one member of a group picks just that module (a drag kept the group).
        if (collapseOnClick)
            owner.selectModule(nodeId, false);
        return;
    }

    std::optional<InsertGap::Commit> insertCommit; // a drag-opened gap is undone and re-made in one step (InsertGap.h)
    if (auto& gap = owner.getMacroController().insertGap(); gap.isOpen())
        insertCommit.emplace(gap);
    // The Windows/Linux Ctrl-vs-Cmd arbitration (see mouseDown's/reparentArmed's own
    // comments): a reparent-armed drag that crossed a macro hull boundary reparents, landing
    // position + membership + port splicing in ONE undo step. The LIVE candidate every mouseDrag
    // tick computed above IS the answer — mouseUp never re-queries geometry of its own, so what
    // gets finalized is exactly what was highlighted. Anything else (reparent not armed at all —
    // a plain drag, or on macOS a Ctrl-only drag — or a reparent-armed drag that never crossed a
    // hull) keeps the plain finalize path below, which is also what already carries Ctrl's
    // insert-between behaviour (SmartConnectionEngine samples isInsertModifierDown() live, from
    // inside finalizeModuleDrag) — on Windows/Linux that means a Ctrl-drag over a cable INSIDE a
    // hull performs BOTH insert-between and join/leave from the one gesture, because the platform
    // has no way to ask for one without the other (docs/macros/menu-and-membership.md#cmd-drag-across-a-hull-border).
    const juce::String leaveId = wasReparentArmed ? owner.getMacroDragLeaveId() : juce::String();
    const juce::String joinId = wasReparentArmed ? owner.getMacroDragJoinId() : juce::String();
    if (leaveId.isNotEmpty() || joinId.isNotEmpty() || owner.hasLiveMacroMembershipChange()) {
        // This capture was never going to be consumed by a pushSnapshotFromCapture — the reparent
        // finalize below consumes it itself instead (GraphEditor::finalizeMacroMembershipDrag's
        // own comment has the full story on why it needs the ORIGINAL mousedown-time capture
        // rather than a fresh one). Finalize is the LAST thing this call does — nothing below may
        // touch `this` again.
        owner.finalizeMacroMembershipDrag(this, leaveId, joinId);
        return;
    }

    // Snap to grid and resolve overlap BEFORE the undo snapshot so the snapped/cleared final
    // position is what gets captured in the diff.
    //
    // A group drag resolves as one rigid body (finalizeSelectionDrag); resolving each member
    // independently would spiral them apart and destroy the arrangement.
    //
    // The group finalize records graph AND macros as one step, because the drop can shift a carried
    // nested collapsed macro's `bounds`; its "before" is the mouseDown capture, for the reason
    // finalizeMacroMembershipDrag documents.
    if (owner.isSelectionDragActive()) {
        auto doFinalize = [this] { owner.finalizeSelectionDrag(); };
        if (undoManager)
            undoManager->recordGraphAndMacroChange(owner.getAudioEngine().getGraph(), owner.getMacros(), doFinalize,
                                                   undoManager->takeCapturedGraphBeforeState());
        else
            doFinalize();
    } else {
        // Graph AND macros too: a drop held at the canvas origin slides collapsed macro cards (their `bounds`).
        auto doFinalize = [this] { owner.finalizeModuleDrag(this); };
        if (undoManager)
            undoManager->recordGraphAndMacroChange(owner.getAudioEngine().getGraph(), owner.getMacros(), doFinalize,
                                                   undoManager->takeCapturedGraphBeforeState());
        else
            doFinalize();
    }
    owner.clearMacroDragCandidate();
    owner.getDragDropController().endDragPreview();
}
