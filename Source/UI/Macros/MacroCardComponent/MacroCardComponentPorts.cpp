// MacroCardComponentPorts.cpp
//
// The collapsed card's port sidebars: the two strips, jack dots, names, the '+'/'-' pair at each
// strip's foot, the add-port menu and the bottom-port removal. Everything here reads
// MacroGroupController::macroCardPortLayout / macroCardStripWidths, the one layout that paint,
// hit-testing and boundary-cable anchoring share (docs/macros/ports.md#how-a-port-is-drawn).
// MacroCardComponent is declared in MacroCardComponent.h; MacroCardComponent.cpp holds the rest.

#include "AudioEngine/AudioEngine.h"
#include "MacroCardComponent.h"
#include "MacroFaceGeometry.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CanvasEdgeScroll/CanvasEdgeScrollDriver.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/ModuleComponent/DualIOJackGlide.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PortPanel/PortConnectionList.h"
#include "UI/Graph/PortPanel/PortConnectionsPanel.h"
#include "UI/Graph/PortPanel/PortPanelController.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

using namespace detail;

float MacroCardComponent::portNameAlpha() const {
    // The parent is the canvas content component, whose transform is the zoom (scale + pan).
    const float zoom = getParentComponent() != nullptr ? getParentComponent()->getTransform().getScaleFactor() : 1.0f;
    return macroPortNameAlphaAtZoom(zoom);
}

bool MacroCardComponent::portNameIsTruncated(const juce::String& name) const {
    const juce::Font font{juce::FontOptions(kMacroPortNameFontSize)};
    return juce::GlyphArrangement::getStringWidth(font, name) > (float)kMacroPortNameRoom;
}

juce::Rectangle<float> MacroCardComponent::getAddPortButtonBounds(bool isInput) const {
    if (isShowingFace())
        return {}; // a face has no '+': ports are added from the open macro or by dropping a cable on the card
    // At the strip's foot: kMacroPortStripFooter below the last row a card of this height holds, so
    // the button can never sit on a jack row. The card's height follows its port count
    // (macroCardHeightFor), so the foot follows the card's own bottom edge.
    const float y = (float)getHeight() - kMacroPortFooterButtonFromBottom;
    const float x =
        isInput ? kMacroPortAddButtonInset : (float)getWidth() - kMacroPortAddButtonInset - kMacroPortFooterButtonSize;
    return {x, y, kMacroPortFooterButtonSize, kMacroPortFooterButtonSize};
}

juce::Rectangle<float> MacroCardComponent::getRemovePortButtonBounds(bool isInput) const {
    if (portNameAlpha() < 0.5f)
        return {};
    return removePortButtonSlot(isInput);
}

juce::Rectangle<float> MacroCardComponent::removePortButtonSlot(bool isInput) const {
    if (isShowingFace())
        return {};
    bool hasPort = false;
    for (const auto& port : owner.getMacroController().macroCardPortLayout(macroId))
        hasPort = hasPort || port.isInput == isInput;
    if (!hasPort)
        return {};
    const float y = (float)getHeight() - kMacroPortFooterButtonFromBottom;
    const float x = isInput ? kMacroPortRemoveButtonInset
                            : (float)getWidth() - kMacroPortRemoveButtonInset - kMacroPortFooterButtonSize;
    return {x, y, kMacroPortFooterButtonSize, kMacroPortFooterButtonSize};
}

void MacroCardComponent::removeBottomPort(bool isInput) {
    hoveredPortUuid_.reset();
    owner.getMacroController().deleteBottomMacroPort(macroId, isInput);
}

void MacroCardComponent::portReleased(const juce::MouseEvent& e) {
    auto& controller = owner.getMacroController();
    const auto hit = controller.macroCardPortForPoint(macroId, e.getMouseDownPosition());
    if (!hit.has_value())
        return;
    const auto node = controller.resolveMemberNodeId(hit->nodeUuid);
    if (node.uid == 0)
        return;
    // The cables drawn to the card land on the port node's OUTSIDE jack: an inlet's input, an outlet's output.
    const bool midi = hit->kind == synth::MacroPortKind::Midi;
    const synth::ui::PortRef ref{
        node, midi ? juce::AudioProcessorGraph::midiChannelIndex : juce::jmax(0, hit->visibleJack), hit->isInput, midi};
    constexpr int kDot = 10; // the painted dot (see the hover ring in paintPortStrips)
    const auto dot = juce::Rectangle<int>(kDot, kDot).withCentre(hit->jackPos);
    owner.getPortPanel().jackReleased(*this, dot, ref, e);
}

bool MacroCardComponent::armPortPress(const juce::MouseEvent& e) {
    auto& controller = owner.getMacroController();
    const auto hit = controller.macroCardPortForPoint(macroId, e.getPosition());
    if (!hit.has_value())
        return false;
    const auto node = controller.resolveMemberNodeId(hit->nodeUuid);
    if (node.uid == 0)
        return false;
    // The jack the card's cables land on is the port node's OUTSIDE one, named the way portReleased names it.
    const bool midi = hit->kind == synth::MacroPortKind::Midi;
    portPress_ = PortPress{node, midi ? juce::AudioProcessorGraph::midiChannelIndex : juce::jmax(0, hit->visibleJack),
                           hit->isInput, midi};
    return true;
}

void MacroCardComponent::dragPortPress(const juce::MouseEvent& e) {
    auto& press = *portPress_;
    owner.getEdgeScroll().notePointer(e);
    if (!press.cableStarted) {
        if (e.getDistanceFromDragStart() < (int)synth::ui::PortPanelController::kClickThresholdPx)
            return; // still a click: its release opens the panel
        // The port's own node is hidden under the card; the cable is drawn from the card's dot
        // (MacroGroupController::collapsedCardJackAnchor) and drops by the module jack's rules.
        ModuleComponent* source = nullptr;
        for (auto* comp : owner.getModuleComponents())
            if (comp != nullptr && comp->getNodeId() == press.node)
                source = comp;
        if (source == nullptr) {
            portPress_.reset();
            return;
        }
        owner.getPortPanel().cancelPendingOpen();
        owner.beginConnectionDrag(source, press.jack, press.isInput, press.isMidi, e.getMouseDownScreenPosition());
        press.cableStarted = true;
    }
    owner.dragConnection(e.getScreenPosition());
}

// The same rule as a module card's jack: one cable goes, none or several leave the double-click to the card.
bool MacroCardComponent::disconnectOnlyCableAt(const juce::MouseEvent& e) {
    if (!owner.getDoubleClickPortDisconnectEnabled())
        return false;
    auto& controller = owner.getMacroController();
    const auto hit = controller.macroCardPortForPoint(macroId, e.getPosition());
    if (!hit.has_value())
        return false;
    const auto node = controller.resolveMemberNodeId(hit->nodeUuid);
    if (node.uid == 0)
        return false;
    const bool midi = hit->kind == synth::MacroPortKind::Midi;
    const synth::ui::PortRef ref{
        node, midi ? juce::AudioProcessorGraph::midiChannelIndex : juce::jmax(0, hit->visibleJack), hit->isInput, midi};
    if (synth::ui::listPortConnections(owner, ref).size() != 1)
        return false;
    owner.getPortPanel().disconnectAll(ref);
    return true;
}

void MacroCardComponent::closeOwnPortPanel() {
    auto& portPanel = owner.getPortPanel();
    portPanel.cancelPendingOpen();
    if (auto* open = portPanel.getPanel()) {
        const auto portOwner = owner.getMacroController().macroPortOwnerFor(open->port().node);
        if (portOwner.macro != nullptr && portOwner.macro->id == macroId)
            portPanel.close();
    }
}

void MacroCardComponent::paintPortStrips(juce::Graphics& g, const synth::Macro& macro,
                                         const synth::theme::Colors& themeColors) {
    auto& controller = owner.getMacroController();
    const auto [inW, outW] = controller.macroCardStripWidths(macro.id);
    const float nameAlpha = portNameAlpha();
    const auto layout = controller.macroCardPortLayout(macro.id);
    const float w = (float)getWidth();
    const float h = (float)getHeight();
    constexpr float kRadius = 8.0f;                  // the card's own corner radius, followed on the outer corners
    const bool faced = macro_face::drawsFace(macro); // a face has jacks along the top: no strips, no '+' / '-'

    // Strips: a tint of surface-hi so the macro colour still shows through. Both are always drawn
    // (a side with no ports still holds its '+').
    juce::Path left, right;
    left.addRoundedRectangle(0.0f, 0.0f, (float)inW, h, kRadius, kRadius, true, false, true, false);
    right.addRoundedRectangle(w - (float)outW, 0.0f, (float)outW, h, kRadius, kRadius, false, true, false, true);
    if (!faced) {
        g.setColour(themeColors.surfaceHi.withAlpha(macroStripFillAlpha(nameAlpha)));
        g.fillPath(left);
        g.fillPath(right);
        g.setColour(themeColors.border.withMultipliedAlpha(nameAlpha)); // the inner dividers fade with the names
        g.drawLine((float)inW - 0.5f, 1.0f, (float)inW - 0.5f, h - 1.0f, 1.0f);
        g.drawLine(w - (float)outW + 0.5f, 1.0f, w - (float)outW + 0.5f, h - 1.0f, 1.0f);
    }

    // Jack dots. Colour follows ModuleComponent::paint's own jack convention (audioWire for a MIDI
    // port, accent for Audio/CV); a JACK dot is not a cable, so this is not the *Wire-at-a-paint-site
    // the cable-colour invariant forbids. A port's user colour, or an armed picker preview, wins.
    g.setFont(juce::Font(juce::FontOptions(kMacroPortNameFontSize)));
    const auto paintRow = [&](const juce::String& uuid, synth::MacroPortKind kind,
                              const std::optional<juce::Colour>& colour, juce::Point<float> at, float radius,
                              float alpha) {
        const juce::Colour kindTint = kind == synth::MacroPortKind::Midi ? themeColors.audioWire : themeColors.accent;
        g.setColour(resolvePortJackColour(uuid, colour, kindTint).withMultipliedAlpha(alpha));
        g.fillEllipse(at.x - radius, at.y - radius, radius * 2.0f, radius * 2.0f);
    };
    // A name rides with its jack while a port shape change glides the rows.
    const auto paintName = [&](const juce::String& name, bool isInput, juce::Rectangle<int> area,
                               juce::Point<int> laidOut, juce::Point<float> at, float alpha) {
        if (nameAlpha <= 0.0f || name.isEmpty())
            return;
        g.setColour(themeColors.textPrimary.withMultipliedAlpha(nameAlpha * alpha));
        g.drawFittedText(name, area.translated(0, juce::roundToInt(at.y) - laidOut.y),
                         isInput ? juce::Justification::centredLeft : juce::Justification::centredRight, 1, 1.0f);
    };
    for (const auto& port : layout) {
        // A row growInPort is fading in: its dot grows from nothing as it fades (a plain fade under Reduce Motion).
        const float shown = getPortShown(port.nodeUuid);
        const float radius = 5.0f * (synth::ui::prefersReducedMotion() ? 1.0f : shown);
        const auto at = portGlide_->jack(port.nodeUuid, port.visibleJack, port.jackPos);
        paintRow(port.nodeUuid, port.kind, port.colour, at, radius,
                 shown * portGlide_->dotAlpha(port.nodeUuid, port.visibleJack));
        // Names fade in with zoom; the strip keeps its width and shows dots alone when they are hidden.
        paintName(port.name, port.isInput, port.labelArea, port.jackPos, at,
                  shown * portGlide_->nameAlpha(port.nodeUuid, port.visibleJack));
    }
    for (const auto& ghost : portGlide_->ghosts()) {
        const auto& row = ghost.row;
        if (ghost.dot)
            paintRow(row.nodeUuid, row.kind, row.colour, ghost.at, 5.0f, ghost.alpha);
        paintName(row.name, row.isInput, row.labelArea, row.jackPos, ghost.at, ghost.alpha);
    }
    paintLeavingRows(g, themeColors);

    // '+' always; '-' only when its side has a port, fading with the names.
    const auto glyphColour = themeColors.textMuted.withAlpha(0.75f);
    for (const bool isInput : {true, false}) {
        if (faced)
            break;
        paintMacroPortFooterButton(g, getAddPortButtonBounds(isInput), glyphColour, true);
        const auto minus = removePortButtonSlot(isInput);
        if (nameAlpha > 0.0f && !minus.isEmpty())
            paintMacroPortFooterButton(g, minus, glyphColour.withMultipliedAlpha(nameAlpha), false);
    }
    // A hovered jack draws nothing extra, as on a module card: the pointer and the tooltip (portTooltip) show it. A
    // click on it opens the port connections panel.
}

// What a hovered jack is: its name and direction, then what is wired on its inner side (the macro's members), which is
// the part the card alone does not show. An outlet's inner side is the node's input, an inlet's its output.
juce::String MacroCardComponent::portTooltip(const juce::String& nodeUuid, int visibleJack) {
    const auto layout = owner.getMacroController().macroCardPortLayout(macroId);
    const auto found = std::find_if(layout.begin(), layout.end(), [&](const auto& p) {
        return p.nodeUuid == nodeUuid && p.visibleJack == visibleJack;
    });
    if (found == layout.end())
        return {};
    const auto& port = *found;
    const bool midi = port.kind == synth::MacroPortKind::Midi;
    juce::String text = port.name + ": " + (midi ? "MIDI " : "") + (port.isInput ? "input" : "output");
    if (port.visibleJack == 0 || port.visibleJack == 1)
        text << (port.visibleJack == 0 ? " (left)" : " (right)");
    const auto node = owner.getMacroController().resolveMemberNodeId(port.nodeUuid);
    if (node.uid == 0)
        return text;
    // The inside is read from the graph itself: a folded macro hides its inner cables, so the visible-cable list the
    // port panel reads is empty there. An outlet is fed by its members (its input side), an inlet feeds them.
    auto& graph = owner.getAudioEngine().getGraph();
    juce::StringArray inside;
    bool modulation = false;
    for (const auto& c : graph.getConnections()) {
        const bool innerLeg = port.isInput ? c.source.nodeID == node : c.destination.nodeID == node;
        if (!innerLeg)
            continue;
        const auto other = port.isInput ? c.destination.nodeID : c.source.nodeID;
        auto* otherNode = graph.getNodeForId(other);
        if (otherNode == nullptr)
            continue;
        const auto* module = dynamic_cast<ModuleBase*>(otherNode->getProcessor());
        if (module != nullptr && module->getModuleType() == ModuleType::Attenuverter)
            modulation = true;
        else
            inside.addIfNotAlreadyThere(owner.getModuleTitle(other, otherNode->getProcessor()));
    }
    if (modulation)
        inside.add("a modulation");
    return text + ". " +
           (inside.isEmpty() ? juce::String("Nothing connected inside") : "Inside: " + inside.joinIntoString(", "));
}

// The drag tick sets this from MacroGroupController::cardCableDropAt, the answer the drop commits through, so the hint
// can never promise a landing the release does not make. It fades in like a hover (120 ms easeOutCubic) and out in
// 90 ms easeInCubic; ShownFade makes that a plain 80 ms fade under Reduce Motion and instant under Animations Off or
// off screen. While it fades out the last hint stays drawn. A drop that lands clears it `instant`, so a glide's picture
// of the card never carries a half-faded outline.
void MacroCardComponent::setCableDropHint(std::optional<CableDropHint> hint, bool instant) {
    if (hint == cableDropHint_ && !instant)
        return;
    cableDropHint_ = hint;
    if (hint.has_value())
        paintedHint_ = hint;
    if (hintFade_ == nullptr) {
        hintFade_ = std::make_unique<synth::ui::ShownFade>(*this);
        hintFade_->onFrame = [this] {
            if (!cableDropHint_.has_value() && hintFade_->alpha() <= 0.0f)
                paintedHint_.reset();
            repaint();
        };
    }
    const float target = hint.has_value() ? 1.0f : 0.0f;
    if (instant)
        hintFade_->jumpTo(target);
    else if (hint.has_value())
        hintFade_->fadeTo(target, 120.0, synth::ui::easeOutCubic);
    else
        hintFade_->fadeTo(target, 90.0, synth::ui::easeInCubic);
}

float MacroCardComponent::getCableDropHintAlphaForTest() const {
    return hintFade_ != nullptr ? hintFade_->alpha() : 0.0f;
}

// A port a dropped cable just made grows in instead of appearing: 170 ms easeOutCubic, landing a little before the
// cable's 220 ms slide reaches its jack. ShownFade makes it a plain 80 ms fade under Reduce Motion (paint then keeps
// the dot full size) and lands it at once under Animations Off or off screen. One row at a time: a second call moves
// the fade to the newer port and shows the older one fully.
void MacroCardComponent::growInPort(const juce::String& portUuid) {
    if (portEnterFade_ == nullptr) {
        portEnterFade_ = std::make_unique<synth::ui::ShownFade>(*this);
        portEnterFade_->onFrame = [this] {
            if (portEnterFade_->alpha() >= 1.0f)
                enteringPortUuid_.clear();
            repaint();
        };
    }
    enteringPortUuid_ = portUuid;
    portEnterFade_->jumpTo(0.0f);
    portEnterFade_->fadeTo(1.0f, 170.0, synth::ui::easeOutCubic);
}

float MacroCardComponent::getPortShown(const juce::String& portUuid) const {
    if (portEnterFade_ == nullptr || enteringPortUuid_.isEmpty() || portUuid != enteringPortUuid_)
        return 1.0f;
    return portEnterFade_->alpha();
}

void MacroCardComponent::stepPortEnterForTest(double ms) {
    if (portEnterFade_ != nullptr)
        portEnterFade_->stepForTest(ms);
}

std::vector<MacroCardComponent::RowPicture> MacroCardComponent::currentRowPictures() const {
    std::vector<RowPicture> out;
    if (owner.getMacros().find(macroId) == nullptr)
        return out;
    auto& controller = owner.getMacroController();
    for (const auto& p : controller.macroCardPortLayout(macroId))
        out.push_back({p.nodeUuid, controller.resolveMemberNodeId(p.nodeUuid).uid, p.isInput, p.kind, p.order,
                       p.visibleJack, p.name, p.jackPos, p.labelArea, p.row, p.colour});
    return out;
}

// A port that goes (Cmd+Z of a cable drop, the '-' button, Delete port) does not vanish: the row it had at the bottom
// of its side is kept as a picture and fades out, its dot shrinking, over 170 ms easeInCubic, while the cable retracts
// (ShownFade: a plain 80 ms fade under Reduce Motion, at once under Animations Off or off screen). A row with rows
// below it is not kept: the rows below would move up through it. A new port, redo of a removal included, grows in
// through growInPort. A second change lands the rows still fading and starts the new ones; a port that comes back
// mid-fade drops its ghost. A pass that finds the card hidden (folded away, expanded) or new only takes the rows.
void MacroCardComponent::refreshPortRows(bool animate) {
    auto rows = currentRowPictures();
    int perSide[2] = {0, 0};
    for (const auto& r : rows)
        perSide[r.isInput] = juce::jmax(perSide[r.isInput], r.row + 1);
    portGlide_->update(rows, isShowingFace() ? getFaceSize().y : macroCardHeightFor(juce::jmax(perSide[0], perSide[1])),
                       animate);
    setSize(getWidth(), portGlide_->height()); // the sync pass gave the final height; a glide starts from the old one
    const auto has = [](const std::vector<RowPicture>& list, const juce::String& uuid) {
        return std::any_of(list.begin(), list.end(), [&](const auto& r) { return r.nodeUuid == uuid; });
    };
    if (!animate) {
        if (!leavingRows_.empty() && portExitFade_ != nullptr)
            portExitFade_->jumpTo(0.0f);
        leavingRows_.clear();
        shownRows_ = std::move(rows);
        return;
    }
    for (const auto& row : rows)
        if (!has(shownRows_, row.nodeUuid) && !portGlide_->replaced(row.nodeUuid))
            growInPort(row.nodeUuid);
    std::erase_if(leavingRows_, [&](const auto& r) { return has(rows, r.nodeUuid); });

    std::vector<RowPicture> gone;
    for (const auto& old : shownRows_) {
        if (has(rows, old.nodeUuid) || portGlide_->replacedAway(old.nodeUuid))
            continue;
        const bool rowsBelow = std::any_of(shownRows_.begin(), shownRows_.end(), [&](const auto& o) {
            return o.isInput == old.isInput && o.row > old.row && has(rows, o.nodeUuid);
        });
        if (!rowsBelow)
            gone.push_back(old);
    }
    shownRows_ = std::move(rows);
    if (gone.empty())
        return;
    if (portExitFade_ == nullptr) {
        portExitFade_ = std::make_unique<synth::ui::ShownFade>(*this);
        portExitFade_->onFrame = [this] {
            if (portExitFade_->alpha() <= 0.0f)
                leavingRows_.clear();
            repaint();
        };
    }
    leavingRows_ = std::move(gone);
    portExitFade_->jumpTo(1.0f);
    portExitFade_->fadeTo(0.0f, 170.0, synth::ui::easeInCubic);
}

void MacroCardComponent::paintLeavingRows(juce::Graphics& g, const synth::theme::Colors& themeColors) {
    if (leavingRows_.empty() || portExitFade_ == nullptr)
        return;
    const float shown = portExitFade_->alpha();
    const float nameAlpha = portNameAlpha();
    const float radius = 5.0f * (synth::ui::prefersReducedMotion() ? 1.0f : shown);
    for (const auto& port : leavingRows_) {
        const juce::Colour kindTint =
            port.kind == synth::MacroPortKind::Midi ? themeColors.audioWire : themeColors.accent;
        g.setColour(resolvePortJackColour(port.nodeUuid, port.colour, kindTint).withMultipliedAlpha(shown));
        g.fillEllipse((float)port.jackPos.x - radius, (float)port.jackPos.y - radius, radius * 2.0f, radius * 2.0f);
        if (nameAlpha > 0.0f && port.name.isNotEmpty()) {
            g.setColour(themeColors.textPrimary.withMultipliedAlpha(nameAlpha * shown));
            g.drawFittedText(port.name, port.labelArea,
                             port.isInput ? juce::Justification::centredLeft : juce::Justification::centredRight, 1,
                             1.0f);
        }
    }
}

float MacroCardComponent::getLeavingPortShownForTest() const {
    return portExitFade_ != nullptr && !leavingRows_.empty() ? portExitFade_->alpha() : 0.0f;
}

void MacroCardComponent::stepPortExitForTest(double ms) {
    if (portExitFade_ != nullptr)
        portExitFade_->stepForTest(ms);
}

// The card outlined in the accent colour with a soft glow, and its port row marked: a ring round the jack of the port
// that takes the cable, or a hollow dot in the next free row of the side a new port is added to (the '+' of that side
// when the row would fall on it). Positions come from macroCardPortLayout and the '+' bounds, the same layout paint
// and the drop's hit test read.
void MacroCardComponent::paintCableDropHint(juce::Graphics& g, const synth::Macro& macro,
                                            const synth::theme::Colors& themeColors) {
    const float alpha = hintFade_ != nullptr ? hintFade_->alpha() : 0.0f;
    if (!paintedHint_.has_value() || alpha <= 0.0f)
        return;
    const auto& hint = *paintedHint_;
    const auto accent = themeColors.accent;
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(accent.withMultipliedAlpha(0.25f * alpha));
    g.drawRoundedRectangle(bounds.reduced(2.0f), synth::ui::kMacroCardCornerRadius, 4.0f);
    g.setColour(accent.withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(bounds.reduced(1.0f), synth::ui::kMacroCardCornerRadius, 2.0f);

    constexpr float kDot = 10.0f;
    const auto layout = owner.getMacroController().macroCardPortLayout(macro.id);
    if (!hint.newPort) {
        for (const auto& port : layout) {
            if (port.nodeUuid != hint.portUuid || (hint.visibleJack >= 0 && port.visibleJack != hint.visibleJack))
                continue;
            const auto dot = juce::Rectangle<float>(kDot, kDot).withCentre(port.jackPos.toFloat());
            g.drawEllipse(dot.expanded(3.0f), 2.0f); // a whole two-row Stereo port rings both rows
        }
        return;
    }
    int rows = 0;
    for (const auto& port : layout)
        rows += port.isInput == hint.isInput ? 1 : 0;
    const float x = (float)synth::ui::jackCentreX(getWidth(), hint.isInput);
    const float y = isShowingFace() ? (float)macro_face::jackY(rows)
                                    : (float)(kMacroPortRowsTop + rows * kMacroPortRowHeight + kMacroPortRowHeight / 2);
    const auto plus = getAddPortButtonBounds(hint.isInput);
    const auto slot = juce::Rectangle<float>(kDot, kDot).withCentre({x, y});
    if (plus.isEmpty() || slot.getBottom() + 2.0f <= plus.getY())
        g.drawEllipse(slot.reduced(0.75f), 1.5f);
    else
        g.drawEllipse(plus.expanded(3.0f), 2.0f);
}

// One menu for the card's '+' and the open macro's hull '+': MacroGroupController::buildAddPortMenu.
juce::PopupMenu MacroCardComponent::buildAddPortMenu(bool isInput) {
    return owner.getMacroController().buildAddPortMenu(macroId, isInput);
}

// A port shape change swaps the port's node, so every cable on it changes id and the diff would retract one and grow
// another; a cable still wired after the change is the card glide's to move, so it is left out on both sides.
void MacroCardComponent::dropCablesPortGlidesCarry(
    std::vector<graph_editor_types::VisibleCable>& cables, const juce::OwnedArray<MacroCardComponent>& cards,
    const std::vector<juce::AudioProcessorGraph::Connection>& connections) {
    for (auto* card : cards) {
        const auto& glide = card->portGlide();
        const auto carried = [&](const graph_editor_types::VisibleCable& c) {
            const bool onSource = glide.owns(c.id.srcUid);
            if (!onSource && !glide.owns(c.id.dstUid))
                return false;
            const auto port = glide.newNodeFor(onSource ? c.id.srcUid : c.id.dstUid);
            const auto other = onSource ? c.id.dstUid : c.id.srcUid;
            return std::any_of(connections.begin(), connections.end(), [&](const auto& e) {
                return (onSource ? e.source : e.destination).nodeID.uid == port &&
                       (onSource ? e.destination : e.source).nodeID.uid == other;
            });
        };
        cables.erase(std::remove_if(cables.begin(), cables.end(), carried), cables.end());
    }
}

bool MacroCardComponent::followerIsCarried(const ModuleComponent* src, const ModuleComponent* dst,
                                           const juce::OwnedArray<MacroCardComponent>& cards,
                                           const juce::AudioProcessorGraph::Connection& c) {
    if (DualIOJackGlide::carriesEdge(src, dst, c))
        return true;
    return std::any_of(cards.begin(), cards.end(), [&c](const MacroCardComponent* card) {
        return card->portGlide().carriesRightLeg(c.source.nodeID.uid, c.source.channelIndex) ||
               card->portGlide().carriesRightLeg(c.destination.nodeID.uid, c.destination.channelIndex);
    });
}
