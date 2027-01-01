#pragma once

#include "AppUndoManager.h"
#include "Modules/MidiKeyboardModule.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Graph/CardBody/CardBlockFade.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModuleComponent/HostedParameterAttachment.h"
#include "UI/Graph/ModuleComponent/ModRingFades.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "UI/Graph/PickTargetOverlay/PickCandidate.h"
#include "UI/Layout/AutomatedMarker.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/SplitButton.h"
#include "UI/Library/SoundBrowser/SoundDropAdapter.h"
#include "UI/ModuleViews/ScopeComponent.h"
#include "UI/ModuleViews/ThresholdControlComponent.h"
#include "UI/ModuleViews/WavetableDisplayComponent.h"
#include <array>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class AudioEngine;
namespace synth::cardbody {
struct BodyGeometry; // Forward declaration — see UI/Graph/CardBody/CardBodyGeometry.h
}
class GraphEditor;                // Forward declaration
class EQCurveComponent;           // Forward declaration — see UI/ModuleViews/EQCurveComponent.h
class FrequencyResponseComponent; // Forward declaration — see UI/ModuleViews/FrequencyResponseComponent.h
class ExternalMidiModule;         // Forward declaration — see Modules/ExternalMidiModule.h
struct ModuleComponentJackMemo;   // Forward declaration — see ModuleComponentJackMemo.h
class DualIOJackGlide;            // Forward declaration -- see DualIOJackGlide.h
namespace synth {
class CardHeightGlide; // Forward declaration -- see UI/Graph/CardBody/CardHeightGlide.h
}
namespace synth::ui {
class ZoomFrozenCachedImage; // Forward declaration — see ZoomFrozenCachedImage.h
class CardControlGestures;   // Forward declaration — see UI/Graph/CardWidgets/CardControlGestures.h
struct CurveHitResult;       // Forward declaration — see UI/ModuleViews/CurveEditor/CurveEditorGeometry.h
class CurveEditorComponent;  // Forward declaration — see UI/ModuleViews/CurveEditor/CurveEditorComponent.h
class EQCardCompare;         // Forward declaration — see ModuleComponentEQCompare.h
class CardStepper;           // Forward declaration — see UI/Graph/CardWidgets/CardStepper.h
class MotionFramePump;       // Forward declaration — see UI/Layout/MotionFramePump.h
class PlayheadFollower;      // Forward declaration — see UI/ModuleViews/CurveEditor/PlayheadFollower.h
class MorphShapesCard;       // Forward declaration — see MorphShapesCard/MorphShapesCard.h
class ShapedOutputRing;      // Forward declaration — see ShapedOutputRing.h
struct ShapedOutput;         // Forward declaration — see ShapedOutputRing.h
class MidiLearnableRegistry; // Forward declaration -- see UI/MidiRemote/MidiLearnableRegistry.h
class NoteLengthBox;         // Forward declaration — see UI/Layout/NoteLengthMenu/NoteLengthBox.h
class ModReadoutCard;        // Forward declaration — see UI/ModuleViews/ModReadout/ModReadoutCard.h
class WavetableTableBox;     // Forward declaration -- see WavetableTable/WavetableTableBox.h
class HostedOutputsStrip;    // Forward declaration — see UI/Graph/HostedOutputs/HostedOutputsStrip.h
class SnapshotsCard;         // Forward declaration -- see UI/Graph/Snapshots/SnapshotsCard.h
} // namespace synth::ui

namespace synth::ui::asksynthy {
struct ControlRef; // Forward declaration: see UI/Assistant/AskSynthyControl.h
}
namespace synth::theme {
class AppLookAndFeel; // Forward declaration — see Theme/AppLookAndFeel.h
}

namespace synth {
struct MacroPort;         // Forward declaration — see ../MacroSet.h
class HostedPluginModule; // Forward declaration — see Plugin/Hosting/HostedPluginModule.h
class CardBody;           // Forward declaration — see UI/Graph/CardBody/CardBody.h
} // namespace synth

class ModuleComponent
    : public juce::Component
    , public juce::Timer
    , public juce::FileDragAndDropTarget
    , public synth::ui::SoundDropAdapter
    , public juce::TooltipClient
    , public juce::AudioProcessorParameter::Listener
    , public synth::testmode::StateSource {
public:
    ModuleComponent(juce::AudioProcessor* module, juce::AudioProcessorGraph::NodeID nodeId, GraphEditor& owner,
                    AppUndoManager* undoMgr = nullptr);

    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    ~ModuleComponent() override;

    /** The Audio Output "L / Mono" jack's hover explanation (and Right's "borrows Left"
     *  reply), found via getPortForPoint() against the current mouse position -- the same jack
     *  hit-test paint()/mouseDown() already share. Empty everywhere else, so juce::TooltipWindow
     *  falls through to any per-control setTooltip() as before. See ModuleComponentPaint.cpp. */
    juce::String getTooltip() override;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override; // hover chip, above the knob labels
    void resized() override;
    void childBoundsChanged(juce::Component* child) override;
    void timerCallback() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void moved() override;

    /** Test mode: selected, moduleType, title and nodeId (docs/development/test-mode.md). */
    void addTestModeState(juce::DynamicObject& into) const override;
    juce::AudioProcessor* getModule() const { return module; }
    bool isBoundTo(const juce::AudioProcessor* live) const; // `live` is this card's very processor
    // Where the body may go: the card's width, less the jack-label gutter on the Macros card.
    synth::cardbody::BodyGeometry bodyGeometry() const;
    juce::Rectangle<int> freePlaceArea(); ///< Below title and jacks: where a lane control may be placed freely.
    juce::AudioProcessorGraph::NodeID getNodeId() const { return nodeId; }
    synth::ui::EQCardCompare* getEqCompareForTest() const { return eqCompare_.get(); }

    // Detach from the processor before a graph rebuild: drops listeners and attachments, stops the timer.
    void detachFromProcessor();

    /** A docked macro-port widget's jack colour: the port's own colour when set, else `kindTint` (same rule as
     *  MacroCardComponent::paint). A null `port` counts as unset. */
    static juce::Colour resolveMacroPortJackColour(const synth::MacroPort* port, juce::Colour kindTint);

    // Live jack-colour preview while the Configure I/O picker is open: view-layer, no undo step.
    bool setPortColourPreview(juce::Colour c);
    bool clearPortColourPreview();

    // The jack's actual colour (preview > stored > tint), as paint draws it.
    juce::Colour effectiveMacroPortJackColour(const synth::MacroPort* port, juce::Colour kindTint) const;
    bool hasPortColourPreviewForTest() const noexcept { return portColourPreview_.has_value(); }

    /** Re-measures the card after its visible port count changed outside a parameter gesture. */
    void refreshPortLayout();
    void setLayoutHeld(bool held) noexcept { layoutHeld_ = held; } // resized() leaves the body, not the blocks
    void layOutAtWidth(int width); // a whole layout at another width, for Edit Layout to read; stores nothing
    synth::CardHeightGlide& heightGlideForTest();                                   // creates it on first use
    DualIOJackGlide* getDualIOGlide() const noexcept { return dualIOGlide_.get(); } // null until first painted

    /** Audio Output card only: sets the muted destination line under its title (empty hides it); a no-op on
     *  any other module. Pushed in by GraphEditor::refreshOutputDeviceInfo(); message thread. */
    void setOutputDeviceInfoText(const juce::String& text);
    const juce::String& getOutputDeviceInfoTextForTest() const noexcept { return outputDeviceInfoText; }

    // Interaction Logic
    struct Port {
        juce::Rectangle<int> area;
        int index;
        bool isInput;
        bool isMidi = false;
    };

    /** Plugin cards: shows each modulated knob's resting value. Called on the canvas' 30 Hz tick. */
    void reflectHostedRestingValues();

    /** Drop channel of a plugin card's body: the whole card is outlined (a drop opens the parameter search). */
    static constexpr int kHostedCardBodyDropChannel = -2;
    /** Drop channel of a plugin knob with no modulation slot yet: this minus its slider index. */
    static constexpr int kUnboundHostedKnobChannelBase = -1000;
    static constexpr int kSnapshotsButtonDropChannel = -3; // a cable held over the Snapshots button (SnapshotsCard.h)
    /** The parameter id a stand-in drop channel names (a plugin knob, or a pad knob), or empty for a real channel. */
    juce::String hostedParamForDropChannel(int channel) const;
    /** Drop channel of a pad knob with no pad cable slot yet: this minus its registry entry index. */
    static constexpr int kUnboundPadKnobChannelBase = -2000;
    /** A pad knob a cable on a Drum Kit pad slot channel rings: the knob and its card-local bounds, null when the
     *  card shows another pad's knobs (the cable still moves its own pad). */
    struct PadKnob {
        juce::Slider* slider = nullptr;
        juce::Rectangle<int> bounds;
    };
    PadKnob padKnobForTarget(const ModulationTarget& target) const;
    std::optional<Port> padSlotPortForPoint(juce::Point<int> localPoint) const;

    /** Header band the card title is drawn in, and the double-click-to-rename hit zone. */
    static constexpr int kHeaderHeight = 24;
    /** What the header paints: the custom title, else the auto-numbered name (GraphEditor::getModuleTitle). */
    juce::String cardTitle() const;

    /** Opens the inline rename editor over the title. Public so a test can drive it without
     *  synthesising a double-click. No-op for an Attenuverter (it has no header). */
    void beginTitleRename();

    /** True when the card has a header title to rename (not an Attenuverter or a macro port). */
    bool canRename() const;

    /** True when "Replace with..." applies: a real module that is not the Audio Input/Output singleton. */
    bool canReplace() const;

    /** Opens the "Replace with..." picker over the card, or at `anchor` (a screen area). No-op unless canReplace(). */
    void beginReplace(std::optional<juce::Rectangle<int>> anchor = {});

    /** Closes the inline editor, committing the typed text or discarding it. */
    void finishTitleRename(bool commit);

    /** True while the inline rename editor is open. */
    bool isRenamingTitle() const noexcept { return titleEditor != nullptr; }

    /** Height of the header strip above the port gutter. Shared with
     *  GraphEditor::estimatePortCenter, which has to place a drag GHOST's jacks at exactly the same
     *  y as a real card's: the two carried separate literals (38 here, 30 there) and every smart
     *  connection preview cable terminated 8px above the jack dot it claimed to land on. One
     *  constant so they cannot drift again. */
    static constexpr int kPortGutterHeaderHeight = 38;

    /** The y below the Wavetable's chrome (display, Table selector, load row, file caption) on a
     *  double-width card, where it sits beside the jack gutter; the body starts no higher. The size
     *  estimate (CardBodyMeasure) reads the same number. */
    static int wavetableChromeBottomY();

    /** Docked-widget row geometry for the four macro-port types (Macro In/Out, Macro MIDI In/Out —
     *  docs/macros/ports.md#how-a-port-is-drawn). A widget is one 16px row per jack row inside its
     *  macro's sidebar strip; its size is set by GraphEditor::dockMacroPortWidgets from
     *  MacroGroupController::macroHullPortLayout, so only the row geometry lives here. Equal to
     *  detail::kMacroPortRowHeight (static_assert in ModuleComponentLayout.cpp), which this header
     *  cannot include. */
    static constexpr int kMacroPortWidgetRowStep = 16;
    /** y of the first (or only) jack row's centre, and the fixed y a MIDI port's single jack sits at. */
    static constexpr int kMacroPortWidgetHeaderY = kMacroPortWidgetRowStep / 2;
    /** Inset of a widget's jacks from its left/right edge: the boundary jack sits on the hull border
     *  and the widget overhangs the hull by exactly this much. */
    static constexpr int kMacroPortWidgetJackInset = 5;

    std::optional<Port> getPortForPoint(juce::Point<int> localPoint);
    juce::Point<int> getPortCenter(int index, bool isInput);
    /** Where a cable being dragged from jack `index` starts: a knob-only target's own landing, not a clamped jack. */
    juce::Point<int> cableDragAnchor(int index, bool isInput);

    /** Drawn/hit-tested visible INPUT jack indices, packed (gap-free) order. See .cpp. */
    std::vector<int> drawnInputJackIndices() const;
    /** Message thread only. While alive, each card reads its modulation targets, its jack column and each jack's knob
     *  anchor once; nothing may change a card's controls or ports meanwhile. A nested pass joins the outer one. */
    struct JackLayoutPass {
        JackLayoutPass();
        ~JackLayoutPass();
        JackLayoutPass(const JackLayoutPass&) = delete;
        JackLayoutPass& operator=(const JackLayoutPass&) = delete;
    };

    /** True when visible input `index` renders as a knob's landing dot, not a gutter jack. See .cpp. */
    bool isInputJackKnobBound(int index) const;
    /** Card-LOCAL gutter place `destChannel`'s jack takes once its knob is hidden, or nullopt. See .cpp. */
    std::optional<juce::Point<float>> foldedJackCentre(int destChannel) const;

private:
    /** getModulationTargets(), read once per JackLayoutPass; outside one, filled into `fresh`. */
    const std::vector<ModulationTarget>& modulationTargetsForPass(std::vector<ModulationTarget>& fresh) const;
    /** Visible input `index`: its knob's anchor, or nullopt; the More button when a knob-only one is folded. */
    std::optional<juce::Point<float>> knobAnchorForVisibleInputJack(int index) const;
    const juce::Component* moreRowButtonForKnobOnlyJack(int index) const;
    const juce::Slider* tabbedKnobFor(const ModulationTarget& target) const; // shown or not; null when untabbed
    const juce::Slider* handleFor(const ModulationTarget& target) const;     // a Sampler handle; null otherwise
    std::optional<std::pair<juce::Rectangle<int>, int>> parkedPlaceFor(const ModulationTarget& target) const;
    juce::Component* parkedHandleControl() const; // where a handle cable parks; null when not on the card
    std::optional<juce::Point<float>> offWaveHandleJack(int index) const; // a handle's jack while it has no handle
    std::optional<std::pair<juce::Rectangle<int>, int>> parkedTabPlaceFor(const juce::Slider& knob) const;
    // A press on a parked dot: a release without a drag opens its panel, a drag picks the cable up.
    bool pressParkedDot(const juce::MouseEvent& e);
    void dragParkedDot(const juce::MouseEvent& e);
    bool releaseParkedDot(const juce::MouseEvent& e);
    struct ParkedPress {
        int slot = 0;
        int channel = 0;         // the cable connected last, the one a drag picks up
        juce::Point<int> downAt; // on screen
        bool dragging = false;
        bool depth = false; // the drag sets the modulation depth instead
    };
    std::optional<ParkedPress> parkedPress_;
    int snapshotsSlot() const;                                   // the parked slot of the Snapshots button, or -1
    juce::OwnedArray<synth::ui::ModDotButton> parkedDotButtons_; // the keyboard face of each parked tab / tile dot
    juce::Point<int> gutterInputJackCentre(const std::vector<int>& drawn, int clamped) const;

public:
    /** Fixed MIDI jack anchor, in local coordinates: the single ground truth paint() and getPortForPoint()
     *  read; anything anchoring a MIDI cable/preview must go through it too, or it drifts from the drawn jack. */
    juce::Point<int> getMidiPortCenter(bool isOutput) const;

    /** Re-lays the card after its Dual I/O parameter changed; a split-block module's collapse hides its kRightBase leg,
     *  so GraphEditor drops the cables left on it (the card gets one jack row shorter, see
     *  ModuleBase::getReservedInputPortCount). Called synchronously by GraphEditor too. Message thread only. */
    void applyDualIOLayoutChange();
    /** Lays the card out for the jacks it shows now, gliding there; `rewire` runs once they are adopted. */
    void glidePortLayout(const std::function<void()>& rewire = {});

    /** Serum-style modulation drop: the visible knob under `localPoint` as the input Port its CV jack would be (`index`
     *  is the RAW channel). Not part of getPortForPoint: a press on a knob must keep starting a value drag, so this
     *  is consulted only while a cable is in flight and no real jack was hit. */
    std::optional<Port> getModTargetPortForPoint(juce::Point<int> localPoint) const;
    /** Every knob that function answers for, on show now, each once. */
    std::vector<Port> modTargetPorts() const;

    /** Highlights a knob as the pending modulation drop target (-1 clears); true when the highlight changed. */
    bool setModDropTargetChannel(int channelIndex);

    /** A cable dragged over the card at `localPoint`: unfolds a folded More row under it. */
    bool unfoldMoreRowForCableDrag(juce::Point<int> localPoint);
    /** Null for a card whose widgets are not built by a card body. */
    synth::CardBody* getCardBody() const noexcept { return cardBody_.get(); }
    static void showModuleOnCanvas(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id);
    int getModDropTargetChannel() const noexcept { return modDropTargetChannel; }
    synth::ui::ModRingFades& getModRingFades() noexcept { return ringFades_; }
    /** The ring round an output jack with a bent curve (ModuleComponentShapedRing.cpp). */
    synth::ui::ShapedOutputRing& getShapedRing() const;
    /** The editor's tick: output jack -> its bent cables and knob curve; repaints only what changed. */
    void setShapedOutputs(const std::map<int, synth::ui::ShapedOutput>& now, bool enabled);
    void syncPastEndNotice(const std::vector<ModulationDisplayInfo>& infos); // the Sampler's "No sound" warning
    bool tickModulationRings(); // follows the routings and repaints each ring that draws differently; true if any did
    synth::ui::MorphShapesCard* getMorphCard() const noexcept { return morphCard_.get(); }
    synth::ui::SnapshotsCard* getSnapshotsCard() const noexcept { return snapshotsCard_.get(); } // null without
    /** The display-rate frames of the card's curve marker (null until it first moves); tests step them. */
    synth::ui::MotionFramePump* getMarkerPump() const noexcept { return markerPump.get(); }
    synth::ui::ShapeDropTarget* shapeDropTarget() override;
    /** A SamplerChrome or DrumKitChrome; null unless the module is a Sampler or a Drum Kit. */
    synth::ui::InstrumentChrome* getInstrumentChrome() const noexcept { return instrumentChrome_.get(); }

    // --- Audio-file drag and drop (Sampler only): replaces its sample. False for every other type, so the drop
    // falls through to GraphEditor, which creates a new Sampler for it.
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // Test/inspection helper: true while a valid audio file is hovering over this module.
    bool isFileDragHighlighted() const noexcept { return fileDragHighlight; }
    void setClipDropOver(bool over); // the same light while a timeline clip that fits hovers over a sequencer card

    /** Index of the knob a modulation ring for `paramName` should be drawn on, or -1 when no ring belongs on the
     *  card right now: a knob on an unselected tab or a folded row answers -1. */
    int getModRingSliderIndex(const juce::String& paramName) const;

    /** getModRingSliderIndex for a ModulationTarget, via its bound parameter; -1 if no visible knob. */
    int sliderIndexForModTarget(const ModulationTarget& target) const;
    /** `si` when that slider is a rotary a ring may be drawn on right now, else -1. */
    int shownRingSliderIndex(int si) const;

    /** Creates, places, names and shows/hides the mod-dot Tab-stop buttons from the live routings; cheap
     *  and idempotent (GraphEditor calls it every tick and the card on every layout). */
    void syncModDotButtons();
    /** The mod-dot button for raw `destChannel`, or null when that knob has none right now. */
    synth::ui::ModDotButton* getModDotButton(int destChannel) const;
    /** A double-click on visible CV jack `visibleInputIndex`: handled by the knob's mod dot when it drives a
     *  modulated knob (true), else false and the caller disconnects. */
    bool handleModJackDoubleClick(int visibleInputIndex);
    void portDoubleClicked(const Port& port);

    /** Card-LOCAL ring-anchor point for `destChannel`, or nullopt -- see .cpp. */
    std::optional<juce::Point<float>> getModTargetKnobAnchor(int destChannel) const;
    /** Card-LOCAL end of a cable parked on its hidden knob's tab button or pad tile; `rank` is its place on it. */
    std::optional<juce::Point<float>> parkedCableEnd(int destChannel, int rank) const;
    int parkedCableSlot(int destChannel) const;
    std::optional<int> parkedDotChannelAt(juce::Point<int> local) const;
    /** The knob channels parked on the tab or tile `slot`, its tab title or pad name, and where the keys go once its
     *  dot is gone (the strip or the pad grid). */
    std::vector<int> parkedChannels(int slot) const;
    juce::String parkedName(int slot) const;
    juce::Component* parkedFocusFallback(int slot) const;
    /** Brings the parked knob on `destChannel` back into view (its tab, or its pad) and returns it. */
    juce::Component* revealParkedKnob(int destChannel);
    bool hasTabbedBody() const;
    /** Keeps one focusable button on each parked tab or tile dot; cheap and idempotent. */
    void syncParkedDotButtons();
    synth::ui::ModDotButton* getParkedDotButton(int slot) const;
    /** Call just before something moves this card's cable ends without a fade of its own (a tab or pad pick). */
    void glideCableEnds();
    /** Diameter of the knob cable-landing dot. See GraphEditorCables.cpp's paintOverChildren. */
    static constexpr float kKnobLandingDotDiameter = 7.0f;
    /** How far outside the ring's radius the landing point sits. See .cpp. */
    float knobLandingRadiusOffset() const;
    /** True when `e` starts a mod-amount drag on `param`'s knob (its local bounds) rather than moving it; see .cpp. */
    bool wantsModAmountGestureFor(juce::RangedAudioParameter* param, const juce::Slider& knob,
                                  const juce::MouseEvent& e) const;

    /** Applies an automation-driven value to whichever slider/combo was built for `param`,
     *  denormalised via that parameter's own range, via setValue(..., dontSendNotification) — never
     *  touches the parameter, never fires the attachment, so there is no write-back loop and
     *  AutomationRecorder (a parameter listener) hears nothing. A `param` this component never built
     *  a control for (custom chrome, or a stale event for the wrong node) is a silent no-op. */
    void reflectParameterValue(const juce::AudioProcessorParameter* param, float normalized);

    /** Pins/unpins this card's raster scale for the duration of a canvas zoom gesture.
     *  Owned by GraphEditor; never call from the card itself. */
    void setRasterFrozen(bool frozen);
    /** The module's sample or wavetable landed after this card was built (a project opened on screen). */
    void refreshLoadedFileLabels();
    bool isRasterFrozen() const noexcept;
    const synth::ui::ZoomFrozenCachedImage* getRasterCacheForTest() const noexcept { return rasterCache; }

    /** Output-card identity glyph bounds (see paint()'s isAudioOutputIONode block): proportional
     *  to the title's own cap-height rather than the full 24px header band, right-aligned to the
     *  activity LED's own right edge so the gap before the title text matches the header's
     *  existing padding rhythm. A pure function of the title font, pulled out of paint() so a test
     *  can assert the exact geometry painted without inspecting pixels. */
    static juce::Rectangle<float> outputCardIconBoundsForTest(const synth::theme::AppLookAndFeel& lf);

    /** The menu a body right-click shows (docs/macros/menu-and-membership.md#the-macro-menus-entry-points). Public
     *  for tests, which cannot see a popup headless. */
    juce::PopupMenu buildModuleContextMenu();

    /** This card, and the learnable control on it that is or holds a component, for the AI panel. */
    synth::ui::asksynthy::ControlRef controlOwner() const;
    std::optional<synth::ui::asksynthy::ControlRef> controlAt(const juce::Component& within) const;

    /** A macro port node's right-click menu: "Delete Port", plus "Rename Port..." and "Configure I/O..." while its
     *  macro is live. Public for tests, like buildModuleContextMenu. */
    juce::PopupMenu buildMacroPortContextMenu();

    /** Tests: receives the menu a body right-click built instead of opening it (a headless popup crashes). A null
     *  hook restores the real popup. */
    void setShowContextMenuHookForTest(std::function<void(juce::PopupMenu&)> hook) {
        showContextMenuHook_ = hook ? std::move(hook) : [this](juce::PopupMenu& m) { showRealContextMenu(m); };
    }
    /** Tests: the area a key-opened menu is anchored to (empty: at the pointer); read inside the show hook. */
    std::optional<juce::Rectangle<int>> getMenuAnchorForTest() const { return menuAnchor_; }

    /** What a body right-click does: retargets the selection onto this module when it is outside it,
     *  builds the menu (the small port menu for a macro port node) and shows it. `screenAnchor`
     *  (screen coordinates) places the menu at the card instead of at the mouse; GraphEditor passes
     *  the card's bounds for the keyboard path. */
    void showContextMenu(std::optional<juce::Rectangle<int>> screenAnchor = {});

    // ---- MIDI Learn (ModuleComponentMidiLearn.cpp -- see its file comment for the design) ----

    /** Arms/clears (empty id) the breathing outline for the control bound to `paramId`. Message thread only. */
    void setMidiLearnArmedParam(const juce::String& paramId);

public:
    std::function<void()> onChooseKnobsRequested; // Hosted-plugin card only; empty otherwise

    /** No-op unless this is a live Hosted Plugin card: opens the parameter list picker beside the split button.
     *  See ModuleComponentHostedPluginCard.cpp. */
    void showPluginKnobPicker();
    /** Asks for the parameter picker (onChooseKnobsRequested), pointing at `anchor` (a screen area) not the button. */
    void requestChooseKnobsAt(const std::optional<juce::Rectangle<int>>& anchor);
    /** Where the last right-click menu opened (about the pointer), for the popovers its items open; empty for a
     * keyboard menu. Read it in a menu item's action: the pointer is on the item by then. */
    const std::optional<juce::Rectangle<int>>& menuPopoverAnchor() const { return menuPopoverAnchor_; }
    synth::ui::HostedOutputsStrip* getHostedOutputs() const { return hostedOutputs_.get(); } // multi-bus plugins
    /** Hosted Plugin card only: turns "add by moving a control in the plugin" on (opens the plugin's window, adds
     *  each control moved there) or off. Lights the split button's hand half and asks the owner to show or hide
     *  the window's "Adding controls" tab. Off is a no-op when it was not on. */
    void setPluginTouchToAdd(bool on);
    bool isPluginTouchToAdd() const;
    /** Opens the card layout editor beside this card; the hosted plugin's picker on a hosted card,
     *  nothing on a bespoke card. See ModuleComponentLayoutEditor.cpp. */
    void showCardLayoutEditor();
    /** Test seam: while set (non-null), every card hands its layout editor here instead of opening a
     *  window. Message thread only. */
    static void setCardLayoutEditorLauncherForTest(std::function<void(std::unique_ptr<juce::Component>)> launcher);

protected:
    /** Virtual test seam; see ModuleComponentLayoutEditor.cpp. */
    virtual void launchCardLayoutEditorCallOutBox(std::unique_ptr<juce::Component> editor, juce::Rectangle<int> anchor);

public:
    void driveEqKnobGlideForTest(bool force, double stepMs); ///< Test: the EQ knob glide, lane slide and height glide.
    /** Test/inspection: the param a right-click on `component` would open MIDI Learn for, or null
     *  (also null for a hosted entry -- see findMidiLearnableEntryForTest() below). */
    juce::RangedAudioParameter* findMidiLearnableParamForTest(const juce::Component* component) const;

    /** Test/inspection: a registered control's paramId + hosted flag, or nullopt if unregistered. */
    struct MidiLearnableEntryForTest {
        juce::String paramId;
        bool hosted = false;
    };
    std::optional<MidiLearnableEntryForTest> findMidiLearnableEntryForTest(const juce::Component* component) const;
    std::vector<MidiLearnableEntryForTest> midiLearnableEntriesForTest() const;

    /** Test/inspection: `component`'s MIDI-mapped badge cache, as of the last timerCallback() tick. */
    bool isMidiLearnBadgeMappedForTest(const juce::Component* component) const;

    // Test seam for the armed breathing outline's per-tick repaint -- see timerCallback().
    int getMidiLearnArmedRepaintCountForTest() const noexcept { return midiLearnArmedRepaintCount_; }
    void collectPickCandidates(std::vector<synth::ui::PickCandidate>& out) const;

    // ---- Keyboard (ModuleComponentKeyboard.cpp) ----
    bool enterFromKeyboard();      // focuses the card's first control; false when it has none
    bool showFocusedControlMenu(); // Shift+F10 on a knob: its right-click menu beside it
    /** The card's controls in the order Tab visits them; header buttons come last. */
    std::vector<juce::Component*> getKeyboardControls();
    bool keyPressed(const juce::KeyPress& key) override;
    // Headless tests: record focus moves instead of grabbing real focus (which needs a peer).
    void setRecordFocusForTest(bool record) noexcept { recordFocusForTest_ = record; }
    juce::Component* getRecordedFocusForTest() const noexcept { return recordedFocus_.getComponent(); }

    // ---- Accessibility (ModuleComponentAccessibility.cpp) ----
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    std::unique_ptr<juce::ComponentTraverser> createFocusTraverser() override; // rule-disabled controls included
    void makeAccessibilityContainer(); // the card is the tree container of its controls (constructor)
    const juce::OwnedArray<juce::Component>& getPortAccessiblesForTest() const noexcept { return portAccessibles_; }

private:
    void focusForKeyboard(juce::Component* target);
    // True when `hit` is one of the card's keyboard controls (or inside one): a press there keeps its own focus.
    bool isOnKeyboardControl(const juce::Component* hit);
    juce::Component* currentKeyboardFocus() const;
    void applyControlAccessibility();
    void syncPortAccessibility();
    bool recordFocusForTest_ = false;
    juce::Component::SafePointer<juce::Component> recordedFocus_;
    juce::OwnedArray<juce::Component> portAccessibles_;

    // Non-owning: the juce::Component base owns this via setCachedComponentImage() (ZoomFrozenCachedImage.h, so a zoom
    // gesture can pin the raster scale). Never call setBufferedToImage() on a ModuleComponent again: JUCE asserts
    // (and silently deletes this cache) if a CachedComponentImage is already installed.
    synth::ui::ZoomFrozenCachedImage* rasterCache = nullptr;

    juce::AudioProcessor* module;
    std::uint64_t moduleSerial_ = 0; // ModuleBase::getInstanceSerial() at construction; 0 for a foreign processor
    juce::AudioProcessorGraph::NodeID nodeId;
    bool nodeWasInGraphAtConstruction_ = false;     // see detachFromProcessor()'s own comment
    std::optional<juce::Colour> portColourPreview_; // live jack-colour preview; view-layer only
    GraphEditor& owner;
    mutable std::unique_ptr<ModuleComponentJackMemo> jackMemo_; // one JackLayoutPass's answers (see the .h)
    juce::ComponentDragger dragger;

    // In-flight ring-drag gesture state -- see handleModAmountGesture (ModuleComponent.cpp).
    juce::AudioProcessorGraph::NodeID modAmountGestureAttenuverterId_;
    juce::Point<int> modAmountGestureLastPos_;
    juce::AudioProcessorGraph::NodeID firstAttenuverterForChannel(int destChannel) const;
    void handleModAmountGesture(juce::RangedAudioParameter* param, const juce::Slider& knob, const juce::MouseEvent& e,
                                int phase);
    void wireCardControlGestures(juce::Slider& control, synth::ui::CardControlGestures& gestures,
                                 juce::RangedAudioParameter* param);

    /** Pick up / redrag / disconnect a knob-landed cable, since its gutter jack is hidden. See .cpp. */
    bool wantsCablePickupGestureFor(juce::RangedAudioParameter* param, const juce::Slider& knob,
                                    const juce::MouseEvent& e) const;
    /** The canvas zoom this card is drawn at (1 when it has no canvas parent). */
    float canvasZoom() const;
    /** Factor (1..2) hit tolerances grow by on a zoomed-out canvas, so a target keeps its on-screen size. */
    float hitToleranceScale() const;
    /** The shared hit zone of the landing dot (mod dot and cable pickup). */
    bool pressIsOnLandingDot(juce::RangedAudioParameter* param, const juce::Slider& knob,
                             const juce::MouseEvent& e) const;
    void handleCablePickupGesture(juce::RangedAudioParameter* param, const juce::Slider& knob,
                                  const juce::MouseEvent& e, int phase);

    /** The RAW channel `param` is bound to, or -1. See ModuleComponent.cpp. */
    int destChannelForBoundParam(juce::RangedAudioParameter* param) const;
    /** The plugin card knob bound to `paramId`, or -1. */
    int hostedKnobSliderIndex(const juce::String& paramId) const;
    /** destChannelForBoundParam, or for a hosted plugin knob (null `param`) its parameter's modulation slot. */
    int destChannelForKnob(juce::RangedAudioParameter* param, const juce::Component& knob) const;

    // The mod dot: ModuleComponentModDot.cpp. One transparent Tab-stop button per knob/fader with an
    // attenuverter routing; the pointer gesture itself lives in synth::ui::ModDotController.
    juce::OwnedArray<synth::ui::ModDotButton> modDotButtons_;
    void wireModDotGesture(juce::Slider& control, synth::ui::CardControlGestures& gestures,
                           juce::RangedAudioParameter* param);

    // Set in the constructor to `[](juce::PopupMenu& m) { m.showMenuAsync(...); }`; a test replaces it via
    // setShowContextMenuHookForTest() so a real right-click can be driven headless (see that setter's comment).
    std::function<void(juce::PopupMenu&)> showContextMenuHook_;
    // Where the real menu opens while showContextMenu() runs with an anchor; empty = at the mouse.
    std::optional<juce::Rectangle<int>> menuAnchor_;
    // Where the last pointer-opened menu opened; kept after it closes.
    std::optional<juce::Rectangle<int>> menuPopoverAnchor_;
    std::optional<juce::Rectangle<int>> knobPickerAnchor_; // only while requestChooseKnobsAt() runs
    void showRealContextMenu(juce::PopupMenu& menu);

    // Auto-UI. Non-owning views over every widget on the card, in build order: a built-in module's
    // are owned by cardBody_, External MIDI's and a hosted plugin's by ownedBespokeWidgets_. Both are
    // declared here, before every member that points at these widgets, so those unwind first.
    friend class synth::CardBody;
    friend class synth::ui::SnapshotsCard;
    juce::Array<juce::Slider*> sliders;
    juce::Array<juce::Label*> sliderLabels;
    juce::Array<juce::ComboBox*> comboBoxes;
    juce::Array<juce::Label*> comboLabels;
    juce::Array<juce::ToggleButton*> toggles;
    void refreshCardConditions();               // the body re-reads which knobs show and why one is greyed
    std::unique_ptr<synth::CardBody> cardBody_; // null for MIDI Keyboard, External MIDI, Hosted Plugin
    juce::OwnedArray<juce::Component> ownedBespokeWidgets_;
    template <typename Widget>
    Widget* adoptBespokeWidget(Widget* widget) {
        ownedBespokeWidgets_.add(widget);
        return widget;
    }

    // Param -> control mapping for reflectParameterValue(), index-parallel to `sliders` / `comboBoxes`. Filled only
    // in createControls()'s generic auto-UI branch; a control built by bespoke chrome, or the ExternalMidiModule
    // device/channel combos, gets a null entry so the arrays stay aligned and a match is a safe no-op.
    juce::Array<juce::RangedAudioParameter*> sliderParams;
    juce::Array<juce::RangedAudioParameter*> comboParams;

    std::unique_ptr<synth::ui::MidiLearnableRegistry> midiLearnableRegistry_;
    juce::String midiLearnArmedParamId_; // the control that should breathe, while armed
    double midiLearnArmedSinceMs_ = 0.0;
    // Backs getMidiLearnArmedRepaintCountForTest() -- test-only, never read in production.
    int midiLearnArmedRepaintCount_ = 0;

    std::unique_ptr<ScopeComponent> scopeComponent;
    std::unique_ptr<juce::ToggleButton> scopeToggle; // a synth::ui::CardIconToggle in the header, next to Mute
    std::unique_ptr<FrequencyResponseComponent> freqResponseComponent;
    std::unique_ptr<juce::ToggleButton> freqResponseToggle;
    std::unique_ptr<EQCurveComponent> eqCurveComponent;
    class EqBandRow;
    std::unique_ptr<synth::ui::EQCardCompare> eqCompare_; // Parametric EQ only; holds on to the curve
    std::unique_ptr<EqBandRow> eqBand_;
    std::unique_ptr<juce::ToggleButton> spectrumToggle;
    // The Show Scope / Show Response panels fade with their height (ModuleComponentCardView.cpp); declared after them.
    synth::CardBlockFade scopeFade_;
    synth::CardBlockFade responseFade_;
    std::unique_ptr<synth::ui::MorphShapesCard> morphCard_;   // Filter, LFO: the Custom map and button
    std::unique_ptr<synth::ui::SnapshotsCard> snapshotsCard_; // the header's Snapshots button and its panel
    bool settlingFootprint_ = false;                      // measuring at the final footprint (CardBlockFade::setShown)
    bool layoutHeld_ = false;                             // see setLayoutHeld
    std::unique_ptr<synth::CardHeightGlide> heightGlide_; // the Macros bank's height, drawn gliding to its count
    std::unique_ptr<DualIOJackGlide> dualIOGlide_;        // the jacks a Dual I/O change moves, drawn gliding
    friend class DualIOJackGlide;
    std::unique_ptr<juce::ToggleButton> eqPopOutButton; // a synth::ui::CardIconToggle (Open EQ Window)
    // Hosted Plugin only: fires owner.onOpenPluginEditorRequested, routed to MainComponent's
    // HostedPluginWindowManager. Enabled only while the module reports hasInstance() — refreshed
    // each timerCallback() tick, since an async load can flip that at any moment.
    std::unique_ptr<juce::TextButton> openPluginEditorButton;
    std::unique_ptr<juce::Label> hostedStatusLabel;           // Hosted Plugin: why the load failed, under Open Editor
    std::unique_ptr<juce::TextButton> turnPluginBackOnButton; // Hosted Plugin: "Turn on", after a crash switched it off

    // --- Hosted Plugin card body (ModuleComponentHostedPluginCard.cpp) ---
    // Declared AFTER the widget arrays above so the attachments are destroyed before the widgets they point at.
    std::unique_ptr<synth::ui::SplitButton> addControlsSplit;
    juce::OwnedArray<synth::ui::HostedParameterAttachment> hostedAttachments_;
    class HostedCardBinding;
    std::unique_ptr<HostedCardBinding> hostedCard_;
    std::unique_ptr<synth::ui::HostedOutputsStrip> hostedOutputs_; // the fold line and aux jack motion; multi-bus only
    std::unique_ptr<juce::MidiKeyboardComponent> keyboardComponent;
    ThresholdControlComponent* thresholdControl = nullptr; // owned by cardBody_ (its Threshold view)

    // --- Envelope (ADSR) card: knob-and-graph panel ---
    // The curve editor is the card body's Envelope view (owned by cardBody_; null when the layout places none); its
    // toggle is not persisted (docs/modules/modules.md#adsr-envelope-module).
    synth::ui::CurveEditorComponent* envelopeCurveEditor = nullptr;
    std::unique_ptr<juce::ToggleButton> envelopeGraphToggle;
    // True during a curve drag (onGestureStart..End): the graph is the source of truth, so no sync rebuilds the model.
    bool envelopeCurveGestureActive = false;
    std::map<juce::String, std::shared_ptr<void>> envelopeHands_; // on each parameter the drag moved, until its end
    std::array<double, 5> envelopeShown{}; // attack, hold, decay, release, sustain last handed to the graph
    double envelopeAxisSeconds = 0.0;      // the time axis grown to hold modulated stages; 0 = fit the knobs
    std::unique_ptr<synth::ui::MotionFramePump> markerPump; // display-rate frames while the marker or a stage moves
    std::unique_ptr<synth::ui::PlayheadFollower> markerFollower;
    int envelopeRestPolls = 0; // follow polls in a row with no stage modulated; enough of them drop the growth

    // --- LFO custom-waveform card -- see ModuleComponentLfoCard.cpp ---
    std::unique_ptr<synth::ui::CurveEditorComponent> lfoCurveEditor; // shown only for shape == Custom
    std::unique_ptr<synth::ui::NoteLengthBox> lfoGridCombo;          // the snap grid of the custom wave editor
    std::unique_ptr<juce::TextButton> lfoShapesButton;
    std::unique_ptr<juce::TextButton> lfoToolsButton;
    synth::CardBlockFade lfoFade_;                          // editor + toolbar, fading with their height
    std::unique_ptr<synth::ui::ModReadoutCard> modReadout_; // LFO and ADSR: the "what this moves" buttons

    std::unique_ptr<WavetableDisplayComponent> wavetableDisplay;
    std::unique_ptr<juce::TextButton> loadWavetableButton;
    std::unique_ptr<juce::FileChooser> wavetableChooser;

    // Wavetable folder browser: pick a directory once, then walk it with prev/next without
    // reopening a file chooser for every table.
    std::unique_ptr<juce::TextButton> wavetableFolderButton;
    std::unique_ptr<juce::TextButton> wavetablePrevButton;
    std::unique_ptr<juce::TextButton> wavetableNextButton;
    std::unique_ptr<juce::Label> wavetableNameLabel;
    std::unique_ptr<juce::FileChooser> wavetableFolderChooser;

    // The Table selector: card chrome beside the display it drives, not a card-body control (the body's
    // plan skips the parameter). Its combo and label are bespoke widgets; the attachment goes first.
    std::unique_ptr<juce::ComboBoxParameterAttachment> wavetableTableAttachment;

    // Instrument chrome: the Sampler's waveform and picker (SamplerChrome), the Drum Kit's picker (DrumKitChrome).
    std::unique_ptr<synth::ui::InstrumentChrome> instrumentChrome_;
    bool fileDragHighlight = false;
    int modDropTargetChannel = -1; // channel of the knob highlighted as the modulation drop target, or -1
    synth::ui::ModRingFades ringFades_{*this};
    mutable std::unique_ptr<synth::ui::ShapedOutputRing> shapedRing_; // made on first use
    bool hasJackMarks() const;
    void paintJackMarks(juce::Graphics& g);
    juce::String shapedTooltipAtPointer();
    bool paintsOutputRings() const;

    std::unique_ptr<juce::DrawableButton> bypassButton;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttachment;
    std::unique_ptr<juce::DrawableButton> muteButton;
    std::unique_ptr<juce::ButtonParameterAttachment> muteAttachment;
    std::unique_ptr<juce::DrawableButton> deleteButton;
    std::unique_ptr<juce::DrawableButton> dualIOButton;
    std::unique_ptr<juce::ButtonParameterAttachment> dualIOAttachment;
    // MIDI Keyboard's Octave row: widgets owned by ownedBespokeWidgets_, the attachment declared after them.
    juce::Label* octaveCaption_ = nullptr;
    synth::ui::CardStepper* octaveStepper_ = nullptr;
    std::unique_ptr<juce::ParameterAttachment> octaveAttachment_;

    AppUndoManager* undoManager = nullptr;
    std::map<int, std::shared_ptr<void>> parameterUndoGestures_;         // open ones, by parameter index
    std::shared_ptr<void> bodyDragUndo_, modAmountUndo_, modAmountHand_; // held while each drag runs
    juce::Point<int> dragStartPosition;

    // True only between a body mouseDown that armed the ComponentDragger and its mouseUp. A Shift-click toggles
    // selection WITHOUT arming the dragger, and this flag stops the next mouseDrag from moving a component the
    // dragger was never started on. A Ctrl/Cmd press sets it with nothing armed yet: see togglePressSelection.
    bool bodyDragActive = false;

    // Whether startBodyDrag() has armed the drag: at once for a plain press, on the first real move of a Ctrl/Cmd one.
    bool bodyDragStarted = false;
    void startBodyDrag(const juce::MouseEvent& e);
    static constexpr int kModifierDragThreshold = 4; // screen px a Ctrl/Cmd press may wobble and still be a click

    // The selection a Ctrl/Cmd press found, set until its release. Such a press is a toggle (completed in mouseUp) or a
    // single-card drag; until it moves the selection on screen stays as it was.
    std::optional<std::vector<juce::AudioProcessorGraph::NodeID>> togglePressSelection;

    // A plain press on a module that is already part of a multi-selection keeps the group so a drag
    // moves it all; if the press turns out to be a click (no movement) mouseUp collapses the
    // selection onto this module instead. Mirrors the Controller Surface's collapse-on-mouseUp.
    bool plainClickCollapsePending = false;

    // Whether THIS drag can reparent right now — NOT "togglePressSelection is set",
    // which is also true for a plain macOS Ctrl+drag. Re-derived every
    // mouseDrag tick for a single-module drag, so Cmd pressed/released mid-drag arms/disarms it.
    bool reparentArmed = false;
    bool computeReparentArmed(const juce::ModifierKeys& mods) const;

    // Inline rename editor, alive only between beginTitleRename and finishTitleRename. A child
    // component, so there is no window seam to stub out for a display-less test run.
    std::unique_ptr<juce::TextEditor> titleEditor;

    float cachedRMS = 0.0f;
    float lastPaintedLedAlpha_ = 0.0f; // the activity LED as last drawn: 0 when off
    std::vector<float> rmsReadBuffer;

    // Output-card identity treatment (Audio Output only — see setOutputDeviceInfoText). Empty
    // means "nothing to show yet" (before the first refresh, or a Hosted build that returned
    // nothing), which paint() treats as "draw no subtitle line" rather than an empty line.
    juce::String outputDeviceInfoText;

    void createControls();
    // Hosted Plugin card (ModuleComponentHostedPluginCard.cpp): builds the chrome, then binds to the module's instance
    // edges.
    void createHostedPluginControls(synth::HostedPluginModule& hosted);
    // Rebuilds the knobs/toggles/choices from the resolved layout; a no-op body while no instance is live.
    void rebuildHostedPluginCard();
    // Unbinds every hosted attachment and removes every hosted widget; `paramsAlive` false = never touch a parameter.
    void unbindHostedPluginCard(bool paramsAlive);
    // detachFromProcessor()'s half: leaves the module's observers and unbinds; safe after the module is gone.
    void releaseHostedPluginCard();
    void relayoutHostedPluginCard(); // re-measures the card and asks the canvas to accept its new size
    // Shows/hides the load-failure reason and Open Editor's tooltip; re-measures on change unless told not to.
    void refreshHostedLoadStatus(bool relayoutOnChange = true);
    void reconcileHostedModKnobs();
    void handleHostedGesture(const juce::AudioProcessorParameter& param, bool starting);
    void syncHostedRoutingButtons(); // Outputs button on a multi-bus plugin, Dual I/O on a plain pair
    // The Open Editor + Edit Layout... row; returns the y below it, `y` unchanged for any other module.
    int layoutHostedPluginChrome(int y, int narrowX, int narrowW, bool apply);
    // External MIDI's device + channel combos, extracted out of createControls to keep
    // that function under its own line-count ratchet. Neither combo is
    // ComboBoxParameterAttachment-driven (plain module state, not AudioParameters).
    void createExternalMidiControls(ExternalMidiModule* extMidi);
    // MIDI Keyboard's Octave stepper row and its card geometry (ModuleComponentMidiKeyboardCard.cpp); the
    // card builds no CardBody, so these are card code.
    void createMidiKeyboardOctaveRow();
    void layoutMidiKeyboardCard();
    void updateLayout();

    // The optional panels (Scope / Response / Spectrum), ModuleComponentCardView.cpp: a click and restoreCardView().
    void setScopeShown(bool show);
    void setResponseShown(bool show, bool remember = true); // `remember`: write it to the module (false on restore)
    void setSpectrumShown(bool show);
    void restoreCardView();
    void createMorphShapesCard(); // ModuleComponentMorphCard.cpp
    void createFilterPicture();   // ModuleComponentFilterPicture.cpp
    int blockHeight(const synth::CardBlockFade& block, int full) const;
    void fadeBlock(synth::CardBlockFade& block, bool show);
    void attachBlockFade(synth::CardBlockFade& block, std::vector<juce::Component*> targets);
    void rememberCardView(const std::function<void(synth::CardViewState&)>& edit);

    // Compact docked widget for the four macro-port types
    // (docs/macros/ports.md#how-a-port-is-drawn) — no header chrome, no body. layoutMacroPortWidget sizes the
    // card's height from the module's own visible jack count (updateLayout's early branch); its
    // canvas POSITION and width are decided separately, by GraphEditor::dockMacroPortWidgets against the
    // owning macro's hull sidebar. paintMacroPortWidget draws the jacks and the resolved MacroPort name
    // (paint()'s early branch); the strip behind it is the canvas's.
    void layoutMacroPortWidget();
    void paintMacroPortWidget(juce::Graphics& g);
    // Opacity of the docked widget's name at the canvas zoom (0 = dots only; the tooltip is the name), and whether
    // the name would be ellipsised in its column.
    float macroPortNameAlpha() const;
    // The docked widget's jack x for `isInput`: the boundary jack stays put, the interior jack slides onto it as the
    // canvas zooms out (macroPortInteriorJackX). getPortCenter, the MIDI jack and the hit-test all go through it.
    int macroPortJackX(bool isInput) const;
    // True when the widget's own (boundary) jack is an output, so a press on the merged dot picks that side first.
    bool macroPortBoundaryIsOutput() const;
    juce::Rectangle<int> macroPortNameArea(bool boundaryIsInput) const;
    bool macroPortNameIsTruncated(const juce::String& name, bool boundaryIsInput) const;

    // The drop-target ring and the modulation rings; `overKnobs`: draw each ringed knob again over its ring.
    void paintModulationRings(juce::Graphics& g, ModuleBase* mod, juce::Colour accent, bool overKnobs = false);
    void paintModHoverChip(juce::Graphics& g); // ModuleComponentModChip.cpp
    static juce::String knobNameForModTarget(const ModuleBase* mod, const ModulationTarget& target);
    // ---- The modulation menu from the control itself (ModuleComponentModDot.cpp) ----
    struct ModControl {
        juce::Component* control = nullptr;
        juce::RangedAudioParameter* param = nullptr;
        int channel = -1;
        juce::String slotParamId, slotParamName; // a slot knob's parameter; `channel` is -1 until it holds a slot
        bool canOpen() const { return control != nullptr && (channel >= 0 || slotParamId.isNotEmpty()); }
    };
    ModControl modControlFor(juce::Component* component);
    void openModMenu(const ModControl& target);
    bool openModMenuFromKey(const juce::KeyPress& key, juce::Component& focused);
    void appendModulateItem(juce::PopupMenu& menu, const ModControl& target, const juce::String& name);
    void appendModulateItem(juce::PopupMenu& menu, juce::RangedAudioParameter* param);
    // A slider's menu (Modulate, Automate, MIDI Learn) at the mouse or `anchor`; `extraItems` adds items at the end.
    void showAutomateMenuForSlider(juce::RangedAudioParameter* param, std::optional<juce::Rectangle<int>> anchor = {},
                                   const std::function<void(juce::PopupMenu&)>& extraItems = {});

    // ---- MIDI Learn (ModuleComponentMidiLearn.cpp) ----
    /** A control whose right-click offers MIDI Learn, registered once; a null `param` is ignored. */
    void registerMidiLearnable(juce::Component& control, juce::RangedAudioParameter* param);
    /** `control` now drives `param` (registers on first call): the Drum Kit's re-binding pad knobs. */
    void rebindMidiLearnable(juce::Component& control, juce::RangedAudioParameter* param);

    // The hosted-card counterpart (ModuleComponentHostedPluginCard.cpp), and its clear before a rebuild.
    void registerHostedMidiLearnable(juce::Component& control, juce::AudioProcessorParameter& param,
                                     const juce::String& paramId);
    void clearHostedMidiLearnable();
    // Right-click on any other registered control, then on a hosted toggle or choice (no RangedAudioParameter).
    void showMidiLearnOnlyMenu(juce::RangedAudioParameter* param);
    void showMidiLearnOnlyMenu(const juce::String& paramId, const juce::String& displayName);
    bool showMacroWidgetMenu(juce::Component& widget); ///< Right-click on an XY pad or button; false for others.
    /** Right-click on a hosted-card KNOB: "Automate..." plus the shared MIDI Learn block. */
    void showHostedKnobMenu(const juce::String& paramId, const juce::String& displayName);

    /** Appends the MIDI Learn block (docs/control/midi-remote-ui.md#the-learn-interaction); no-op with no host. */
    void appendMidiLearnMenuItems(juce::PopupMenu& menu, juce::RangedAudioParameter* param);
    void appendMidiLearnMenuItems(juce::PopupMenu& menu, const juce::String& paramId, const juce::String& displayName);

    /** Refreshes every registered control's MIDI-mapped badge cache (ONE query per module) and
     *  repaints only if something changed. Called from the existing gated 15 Hz timerCallback. */
    void refreshMidiLearnBadges();

    /** The automation-lane marker (ModuleComponentAutomationMarker.cpp): one query per module on the same gated tick,
     *  a repaint only while a marker fades or changes. */
    void refreshAutomatedMarkers();
    void paintAutomatedMarkers(juce::Graphics& g);
    std::unique_ptr<synth::ui::AutomatedMarkerTicker> automatedTicker_;

public:
    /** Test/inspection: whether `component`'s parameter was automated as of the last tick, and its marker's level now.
     */
    bool isAutomatedMarkerShownForTest(const juce::Component* component) const;
    float automatedMarkerLevelForTest(const juce::Component* component) const;

    // ---- LFO custom-waveform card (ModuleComponentLfoCard.cpp) ----
    // Public so a menu item and a test call the same code as each other.
    void applyLfoWavePreset(int presetIndex); // replaces the whole wave, one undo step
    void applyLfoWaveTool(int toolIndex);     // 0-3: LfoCustomWave::Tool; 4: Reset to Default
    void setLfoGridDivisions(int n);          // 0: grid Off (no snap); else {n, min(n, 8)}, snap on
    /** Opens (or raises) the shape list editor on `shapeIndex`; null without one or when a test hook took it. */
    juce::DialogWindow* openShapesWindow(int shapeIndex = 0);

    // ---- Parametric EQ card ----
    /** Shows this EQ in the All EQs window (synth::ui::AllEqsHost). */
    void openEqWindow();
    /** The button that opens this card's editor window now; null when the card offers none. */
    juce::Button* cardEditorButton() const;

private:
    /** Paints the "mapped" badge on every registered control that has one, and the armed control's
     *  breathing outline. Called from paint() (ModuleComponentPaint.cpp). */
    void paintMidiLearnOverlays(juce::Graphics& g);

    // Raw->LogicalPort snapshots of the channel layout BEFORE a "poly"/"dualIO" toggle (the listener sees the new one).
    std::vector<LogicalPort> cachedInputPortMap;
    std::vector<LogicalPort> cachedOutputPortMap;
    void captureLogicalPortMaps();

    // Re-anchors this module's connections onto its new channel layout after a poly toggle.
    void applyPolyStateChange();

    void updateDualIOTooltip();

    void applyMacroCountChange(); // Macro bank only: re-lays out for the new "Controllers" count, the height gliding
    /** updateLayout() with a height (Macros) or width change gliding; true when one began or runs (room is made). */
    bool updateLayoutGliding();
    void makeRoomAtFinalSize(); // neighbours move for the size a running glide ends at

    // First y below header, MIDI row and every visible jack (from getPortCenter()): content never lands on a label.
    int getContentTopY();

    // The default (non-Sequencer/ADSR/keyboard) body layout; apply == false only measures. Returns the height needed.
    int layoutDefaultContent(bool apply);

    // The body's controls: the card body's sections, or (no card body) the widget arrays as runs.
    int layoutBodyControls(int y, int width, bool apply);
    int layoutWavetableChrome(int y, int contentX, int contentW, bool apply);
    int layoutChromeRows(int y, int contentX, int contentW, bool apply, bool applyFooter);
    // Every block outside the body that spans the card is placed by one of these two and nowhere else.
    int layoutBlocksAboveBody(int y, int contentX, int contentW, int narrowX, int narrowW, bool apply);
    int layoutBlocksBelowBody(int y, int contentX, int contentW, bool apply, bool applyFooter);
    void layoutHeldBlocks(); // both, at the drawn size, while the layout is held
    int layoutFilterPicture(int y, int contentX, int contentW, bool apply); // the Filter's picture, FilterPicture.cpp

    // Builds the Sampler's or Drum Kit's instrument chrome. No-op for other modules.
    void createSamplerControls();

    // Repoints the file-name label at whatever the module currently holds.
    void refreshSampleLabel(const juce::String& fallbackMessage = {});

    // Builds the Wavetable module's frame display, Table selector and load row. No-op for other modules.
    void createWavetableControls();
    void createWavetableTableSelector(juce::AudioParameterChoice& table);
    void wireWavetableFormula(synth::ui::WavetableTableBox& box, juce::AudioParameterChoice& table);

    // Opens an async file chooser; the chosen file loads into the Wavetable and turns its Table to "Loaded File".
    void openWavetableChooser();

    // Opens an async directory chooser and points the module's browser at the result.
    void openWavetableFolderChooser();

    // Loads a wavetable file into the module and selects the "Loaded File" table choice.
    // Shared by the load button, the folder browser and the file drop handler.
    bool loadWavetableIntoModule(const juce::File& file);

    // Steps the folder browser by delta entries and refreshes the caption.
    void stepWavetableBrowser(int delta);

    // Repoints the wavetable caption at whatever the module currently holds.
    void refreshWavetableLabel(const juce::String& fallbackMessage = {});

    // True for cards whose jack count justifies a split (left-edge + right-edge) input gutter.
    int getInputPortColumns() const;

    // --- Sequencer card (ModuleComponentSequencerCard.cpp) ---
    // Hands the step grid view the undo hook and the card's height hooks; called once after the body built its views.
    void wireSequencerCard();
    // The 15 Hz tick: lets the step grid read the module (playhead, pattern generation, parameters).
    void pollSequencerCard();
    void pollDrumSequencerCard(); // ModuleComponentDrumSequencerCard.cpp; wires the view on its first call

    // --- Parametric EQ card ---
    // Curve, strip, the selected band's controls (EqBandRow), trim, buttons; height from parametricEQHeight().
    void layoutParametricEQ();
    int parametricEQHeight();
    int parametricEQContentTop(); // where the strip starts: under the curve and the lowest jack
    std::optional<std::pair<juce::Point<int>, int>> eqLaneStop(const juce::Component* stop) const;
    /** Tells a Parametric EQ card which band channels' cables land on a chip now; no-op on any other card. */
    void setEqChipBadges(const std::vector<int>& channels);
    // Brackets a curve's edits in one undo step. Uses a SafePointer, so a pop-out window that
    // outlives this component becomes a no-op rather than a dangling call.
    void wireEqGestureCallbacks(EQCurveComponent& curve);

    // --- Envelope (ADSR) card ---
    // Wires the body's Envelope view (the curve editor, fixed 5-node topology) to the parameters and builds
    // the Show Envelope Graph toggle; called from the constructor for ADSR only, after createControls()
    // and the body's views. A no-op when the layout places no Envelope view.
    void createEnvelopeCardControls();
    // Brackets a whole curve drag in one undo step (mirrors wireEqGestureCallbacks) and toggles
    // envelopeCurveGestureActive around it.
    void wireEnvelopeGestureCallbacks();
    void placeEnvelopeGraphToggle(int bodyTop, int contentX, int contentW);
    // Forward sync: writes the graph's change since envelopeShown (the modulated values it was drawn from) onto the
    // stored stage/sustain/*Curve params, epsilon-gated; installed as onNodeChanged/onBendChanged.
    void writeEnvelopeParamsFromCurve();
    // Reverse sync: hands envelopeCurveEditor a fresh model of the values the module plays; no-op mid-drag or without
    // a curve editor. With followModulation it redraws (gliding) only when a modulated value moved since last drawn.
    // True when it drew (always, outside the follow); `countsAsPoll` is false for the display-rate frames.
    bool syncEnvelopeCurveFromParams(bool followModulation = false, bool countsAsPoll = true);
    // Redraws the graph at the modulated stage values and moves its marker; called from the gated 15 Hz tick.
    void updateEnvelopePlayhead();

    // --- The moving curve marker, LFO and envelope (ModuleComponentEnvelopeCard.cpp) ---
    synth::ui::CurveEditorComponent* markerEditor() const;
    bool stepCurveMarker();
    void pollCurveMarker(bool curveMoved = false);
    juce::PropertiesFile* markerStyleSettings() const;
    void showEnvelopeMarkerMenu();
    bool showCurveMenuFor(juce::Component& focused); // Shift+F10 on the LFO or envelope curve

    // --- LFO custom-waveform card (ModuleComponentLfoCard.cpp) ---
    void createLfoCardControls();          // toolbar + Free-mode curve editor; LFO only
    bool lfoShowsBlend() const;            // the curve is the read-only blend, not one shape
    void syncLfoShapeButtons();            // greys Shapes and Tools on the blend
    void syncLfoCustomSectionVisibility(); // show/hide + fill baseline + relayout; message thread only
    void showLfoWaveContextMenu(synth::ui::CurveHitResult hit);
    int layoutLfoCustomWaveSection(int y, int contentX, int contentW, bool apply); // no-op if hidden

    // Apply SVG icons to bypass/mute/delete DrawableButtons from the active LnF.
    // No-op when the themed LnF is not installed (headless tests).
    void applyHeaderButtonIcons();

    // Rebuild the root-menu items of each waveform ComboBox with fresh icon clones from the now-retinted IconLibrary,
    // then restore the selection without firing the parameter attachment. Called from lookAndFeelChanged().
    void refreshWaveformComboIcons();

    // Active-theme colours for the on-screen keyboard, if any: its ColourIds live in juce_audio_utils, which Core does
    // not link, so AppLookAndFeel::applyTheme cannot set them.
    void applyKeyboardThemeColours();

    // Refresh icon images whenever the LookAndFeel is changed (e.g. theme switch).
    void lookAndFeelChanged() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModuleComponent)
};
