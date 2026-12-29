#pragma once

#include "AudioEngine/NodeUuidCache.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Mixer/PeakMeterLatch.h"
#include "MixerColumnHeader.h"
#include "MixerEqThumbnail.h"
#include "MixerFader.h"
#include "MixerHeader/MixerIconButton.h"
#include "MixerInsertList/MixerInsertList.h"
#include "MixerMeter.h"
#include "MixerMeterReadout.h"
#include "MixerPanValueText.h"
#include "MixerRowFocus.h"
#include "MixerRowsMotion.h"
#include "MixerSendList.h"
#include "MixerStripText.h"
#include "UI/Graph/PickTargetOverlay/PickCandidate.h"
#include "UI/Layout/AutomatedMarker.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Mixer/MixerSections/MixerSectionControls.h"
#include "UI/Mixer/MixerSections/MixerSectionLayout.h"
#include "UI/Mixer/MixerSections/MixerSectionViewport.h"
#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <set>
#include <vector>

class AppUndoManager;
class GraphEditor;
class AudioEngine;
class ModuleBase;
class ChannelStripModule;
namespace synth {
enum class StereoPanMode; // Mixer/StereoPanMode.h
struct OutputPair;        // Mixer/OutputPair.h
} // namespace synth

// MixerColumnComponent.h (docs/mixer/panel.md#what-the-mixer-shows): one ChannelStrip's column --
// header (colour dot, name, sources badge), insert list, pan, fader + meter, dB readout (inside MixerFader), M/S, and
// the tracks-feeding row. A background click (not on a control) selects the strip's macro on the
// canvas (docs/mixer/panel.md#what-the-mixer-shows's "clicking a column selects its macro").
namespace synth::ui {
enum class TrackSwitch; // MixerTrackSelectionHost.h
}
namespace synth::ui::asksynthy {
struct ControlRef; // Forward declaration: see UI/Assistant/AskSynthyControl.h
}
namespace synth::ui {

class MixerColumnComponent
    : public juce::Component
    , public StripBackdrop {
public:
    /** The fader's own minimum draggable height -- see MixerSectionLayout::resolve(). */
    static constexpr int kMinFaderHeight = MixerSectionLayout::kMinFaderHeight;

    MixerColumnComponent();

    /** The panel's shared section layout; must outlive this column. Unset, the column uses its own. */
    void setSectionLayout(MixerSectionLayout& layout);
    /** Repaints the section dividers after the layout's hover/drag state changed. */
    void repaintSectionDividers();

    /** References must outlive this component -- same lifetime contract BottomDockComponent's own
     *  constructor threads down through MixerPanelComponent. `meterReader` defaults to the
     *  pre-existing `MeterReader::Mixer` slot -- pass `MeterReader::MixerMirror` for a column
     *  belonging to the Mixer's optional second live view (MixerMirrorController), so its meter
     *  poll never races the docked view's for the same consume-on-read latch slot. */
    void configure(juce::AudioProcessorGraph& graph, AppUndoManager& undoManager, synth::MacroSet& macros,
                   GraphEditor& graphEditor, AudioEngine& audioEngine,
                   synth::MeterReader meterReader = synth::MeterReader::Mixer);

    /** `sources`: the feeding tracks' names, comma-joined (computed by the caller, which holds the TimelineDoc --
     *  Core's MixerColumn only carries TrackIds); they feed the header's sources badge. */
    void setColumn(const synth::MixerColumn& column, const juce::String& sources);
    /** True when the last setColumn() was given exactly `column` and `sources`. */
    bool showsColumn(const synth::MixerColumn& column, const juce::String& sources) const;
    /** True when the strip or one of the inserts this column binds controls to has its node uid in `uids`. */
    bool bindsAnyOf(const std::set<juce::uint32>& uids) const;

    juce::AudioProcessorGraph::NodeID getNodeId() const noexcept { return nodeId_; }
    /** The strip's stable uuid -- what the panel re-finds a column by across a rebuild. */
    juce::String getUuid() const { return uuid_; }
    /** True when the header shows a sources badge (a source that differs from the channel's name). */
    bool hasSources() const noexcept { return showsSources_; }

    /** Test seam: the header this column owns -- a test drives its inline rename through
     *  MixerColumnHeader::getNameLabelForTest()'s real Label editor gestures. */
    MixerColumnHeader& getHeaderForTest() noexcept { return header_; }

    /** Unbinds the fader/pan/mute/solo/meter from whatever live processor/parameters they
     *  currently reference, and clears this column's own raw pointers into the graph -- called by
     *  MixerPanelComponent::unbindAllColumns() from GraphEditor::onBeforeDetachAllModuleComponents,
     *  i.e. BEFORE a graph-replacing mutation (undo/redo restore, New Patch, Load, AI patch apply)
     *  frees the nodes/parameters this column is bound to. The column itself is left alive --
     *  MixerPanelComponent::rebuild() destroys and replaces it afterwards; this only makes that
     *  eventual destruction (and this method itself, idempotent/null-safe like MixerFader::unbind())
     *  safe to run against freed memory in between. */
    void unbindFromGraph();

    /** True once bind() has run and unbindFromGraph()/rebindControls() hasn't cleared it since. */
    bool isFaderBoundForTest() const noexcept { return fader_.isBoundForTest(); }

    /** A stable handle onto the column's own EQ thumbnail -- null-safe to call regardless of
     *  whether the column currently has an EQ insert (the component always exists; it is just
     *  hidden when there is nothing to show). */
    MixerEqThumbnail& getEqThumbnailForTest() noexcept { return eqThumbnail_; }

    /** The column's own insert list -- juce::PopupMenu never runs in a test process (see
     *  docs/development/test-patterns.md), so a test drives MixerInsertList::removeRow()/moveRow()/
     *  addModule() directly through this, exactly like the row menu's own async callbacks would. */
    MixerInsertList& getInsertListForTest() noexcept { return insertList_; }

    /** Toggles this strip's mute/solo through exactly the same path the M/S buttons'
     *  onClick already used (undo bracket, ChannelStripModule::isSoloed via
     *  AudioEngine::setChannelStripSoloed -- never a direct setSoloed(), root CLAUDE.md's
     *  invariant). Reachable both from a real click and from MixerPanelComponent's keyPressed, so
     *  the two paths can never diverge. A no-op after unbindFromGraph() (graph_/undoManager_/
     *  audioEngine_ null then), same guard the former inline lambdas already had. */
    void toggleMuted();
    /** The Rename key: opens the header's inline name editor; false for a column with nothing to rename. */
    bool beginHeaderRename() { return header_.beginNameEdit(); }
    /** The name the strip's header shows. */
    juce::String stripName() const { return header_.getDisplayName(); }
    /** This strip, and the learnable control on it that is or holds a component, for the AI panel. */
    synth::ui::asksynthy::ControlRef controlOwner() const;
    std::optional<synth::ui::asksynthy::ControlRef> controlAt(const juce::Component& within) const;
    void toggleSoloed();
    /** Set by the panel: M and S run through it, so a press on a selected strip reaches every selected strip. Unset,
     *  they act on this strip. */
    std::function<void(synth::ui::TrackSwitch, const std::function<void()>& actHere)> aroundSwitch;

    /** The fader nudged one undo step, or false when nothing is bound (Direct-column-style
     *  no-op) or the fader has no live param (post-unbind). */
    bool nudgeFader(float deltaDb) { return fader_.nudge(deltaDb); }
    /** Moves the pan by `delta` (the parameter runs -1 left to +1 right) as one gesture; false when unbound. */
    bool nudgePan(float delta);
    /** The pan keys' text for the pan knob's tooltip, e.g. "Option+Shift+Left / Option+Shift+Right"; empty names none.
     */
    void setPanShortcutText(const juce::String& keys);
    /** Adds the Stereo pan mode items (ticked on the current mode) when this column is a Stereo strip; else nothing. */
    void appendStereoPanModeItems(juce::PopupMenu& menu);
    /** Sets the strip's synth::StereoPanMode as one undo step; false when unchanged, Mono, or unbound. */
    bool setStereoPanMode(synth::StereoPanMode mode);
    /** The Output chip in the bottom row (docs/mixer/output-pairs.md): shown on a strip in the app, never in the
     *  plugin. The panel's row walk reaches it as the strip's last row. */
    juce::TextButton& getOutputButton() noexcept { return outputButton_; }
    bool hasOutputButton() const noexcept { return outputButton_.isVisible(); }
    /** Opens the Output menu beside the chip (its click, or Return on its row). */
    void showOutputMenu();
    /** The Output menu's pair items, for the channel menu's Output submenu; adds nothing in the plugin. */
    void appendOutputItems(juce::PopupMenu& menu);
    /** Sets the strip's output pair as one named undo step; false when unchanged or unbound. */
    bool setOutputPair(const synth::OutputPair& pair);
    /** What the chip's row reads out: "Bass output, 3/4", plus the fallback when 3/4 is not playing. */
    juce::String describeOutput() const;
    /** juce::PopupMenu never runs in a test process: a hook receives the built menu instead. Null restores it. */
    void setShowOutputMenuHookForTest(std::function<void(juce::PopupMenu&)> hook) {
        showOutputMenuHook_ = std::move(hook);
    }
    /** Channel link (docs/mixer/channel-link.md). The uuids of every strip in this one's link group, this one included
     *  (empty: not linked), read live from the project's mixer view document when a fader gesture, Mute or Solo starts.
     */
    std::function<std::vector<juce::String>()> linkGroupProvider;
    /** The names of the other strips this one is linked with (empty: not linked): the header's link chip. */
    void setLinkedWith(const juce::StringArray& otherNames) { header_.setLinkedWith(otherNames); }
    void setLinkShortcutText(const juce::String& keys) { header_.setLinkShortcutText(keys); }
    /** The header's chip, pressed to unlink this strip. */
    std::function<void()> onLinkChipClicked;

    /** The fader nudge keys' text for the fader's tooltip. */
    void setFaderShortcutText(const juce::String& keys) { fader_.setNudgeShortcutText(keys); }
    /** The EQ curve, a keyboard row of the panel's row walk while it shows an EQ. */
    const MixerEqThumbnail& getEqThumbnail() const noexcept { return eqThumbnail_; }

    MixerFader& getFaderForTest() noexcept { return fader_; }
    juce::Slider& getPanSliderForTest() noexcept { return *panSlider_; }
    MixerPanValueText& getPanValueTextForTest() noexcept { return panValueText_; }
    juce::Button& getMuteButtonForTest() noexcept { return muteButton_; }
    juce::Button& getSoloButtonForTest() noexcept { return soloButton_; }

    /** The row lists the panel's keyboard row focus walks (MixerPanelRowKeyboard.cpp). */
    MixerInsertList& getInsertList() noexcept { return insertList_; }
    MixerSendList& getSendList() noexcept { return sendList_; }
    /** The node of the first Parametric EQ among the inserts (the one the thumbnail shows); invalid when none. */
    juce::AudioProcessorGraph::NodeID getEqNodeId() const noexcept { return eqNodeId_; }
    juce::String getEqNodeUuid() const { return eqNodeUuid_; }
    /** Toggles the shown EQ's bypass as one undo step; the rebuild it causes may destroy this column. */
    void toggleEqBypass();
    MixerIconButton& getEqBypassButton() noexcept { return eqBypassButton_; }
    const juce::Component& getEqEmptyNoteForTest() const noexcept { return eqEmptyNote_; }
    std::function<juce::String()> eqBypassShortcutText;

    /** The strip's key-focus ring (the shared FocusRing): MixerPanelComponent sets it while the panel holds the keys on
     *  this column, read from real focus (the panel, not the column, holds the focus). */
    void setKeyboardFocused(bool focused);
    /** Whether the ring is drawn: the keys act here and the last input was a key, not a press. */
    bool isKeyboardFocusRingShown() const;

    /** Whether this strip's track is in the timeline's track selection (one shared model): the faint accent wash,
     *  apart from the key-focus ring. */
    void setTrackSelected(bool selected);
    /** The plain strip surface and the same surface under the full selection wash. */
    std::vector<juce::Colour> backdropFills() const override;
    juce::Colour drawnBackdrop() const override;
    bool isTrackSelectedForTest() const noexcept { return trackSelected_; }
    float getTrackWashForTest() const noexcept { return trackWash_.value(); }
    /** Whether a press on `c` (this column or one of its parts) at `local` (c's coordinates) is a press on the strip
     *  itself, which selects its track: anywhere that is not a control (a fader, knob, button, list row, divider). */
    bool isSelectionSurface(const juce::Component* c, juce::Point<int> local) const;
    /** Whether `part` (one of this strip's lists, dividers, hidden-section strips or the EQ curve) acts on a press at
     *  `local` (its coordinates); false for any other component. */
    bool partHandlesPress(const juce::Component& part, juce::Point<int> local) const;

    /** MixerPanelComponent calls this from setFocusedColumnIndex() (real
     *  navigation only, never from a rebuild()-preserved refocus -- see MixerPanelKeyboard.cpp's
     *  own comment on why) so VoiceOver's accessibility cursor tracks the visual keyboard-focus
     *  outline instead of only painting it. Targets the fader -- the control the ticket's own
     *  click path names ("arrow through columns ... it should announce each fader's dB value") --
     *  not the column group, so arrowing to a strip reads its dB value directly. */
    void grabAccessibilityFocus() { fader_.grabAccessibilityFocus(); }

    /** The component grabAccessibilityFocus() targets -- exposed so a test can assert WHICH
     *  control the arrow-walk points accessibility focus at without needing the native peer real
     *  focus movement itself needs (getAccessibilityHandler() returns null headless either way). */
    juce::Component& getAccessibilityFocusTargetForTest() noexcept { return fader_.getSlider(); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent& event) override;

    /** Fires when the header (or empty column background) is clicked -- MixerPanelComponent wires
     *  this to select the strip's macro (or the strip itself, if unboxed) on the canvas. */
    std::function<void()> onColumnClicked;
    /** Fires with the target to select on the canvas: the header's "Edit on canvas" button (the channel, or the macro
     *  of a branching chain) and the EQ thumbnail's click (the EQ's own uuid). */
    std::function<void(const juce::String&)> onEditOnCanvas;
    /** An insert row's "Show on canvas" (or a double-click on it), or the send row menu's "Show <bus> on canvas": the
     * module's uuid to select and bring into view, unlike onEditOnCanvas, which prefers the channel's macro. */
    std::function<void(const juce::String&)> onFocusModule;
    /** Forwarded from the insert list and the send list after a topology-changing mutation. */
    std::function<void()> onMutated;
    /** A row was just added (insert: its node id; send: its slot), fired before onMutated rebuilds the mixer. */
    std::function<void(MixerRowKind, int key)> onRowAdded;
    /** Fired at the end of toggleMuted()/toggleSoloed() -- a real interactive toggle only,
     *  never a rebuild-driven setColumn() application. MixerPanelComponent::rebuild() wires this to
     *  its own onLiveMixerStateChanged, the cheap per-strip refresh signal a sibling live view
     *  (the "both places" mirror, docs/mixer/panel.md) uses to catch up without a full rebuild. */
    std::function<void()> onLiveStateChanged;

    /** Forwarded to the send list's "+ Send > New bus..." -- see MixerSendList::createBus. */
    void setCreateBusProvider(std::function<juce::AudioProcessorGraph::NodeID()> provider) {
        sendList_.createBus = std::move(provider);
    }

    /** Forwarded to the send list's drag-reorder -- see MixerSendList::moveSendRow. */
    void
    setMoveSendRowProvider(std::function<bool(juce::AudioProcessorGraph::NodeID, int fromRow, int toRow)> provider) {
        sendList_.moveSendRow = std::move(provider);
    }

    /** Forwarded to the send list's drop hand-off -- see MixerSendList::onSettlePending. */
    void setSendSettlePendingHandler(std::function<void(int finalRow, float fromY)> handler) {
        sendList_.onSettlePending = std::move(handler);
    }
    /** What the insert and send rows look like now, for the replacement column that `next` builds (pictures only when
     *  rows go and none come). Call before this column is destroyed; see MixerRowsMotion. */
    MixerRowsMotion::Snapshot captureRowSnapshot(const synth::MixerColumn& next);
    /** Plays the rows that came or went since `before`, on this freshly laid-out column. */
    void playRowMotion(const MixerRowsMotion::Snapshot& before, bool restored, const MixerRowArrivals& arrivals,
                       bool rowsMoved);
    /** The scroll of the lists of this column, for the column that replaces it (see restoreScroll). */
    MixerScrollCarry captureScroll() const;
    /** Scrolls this freshly laid-out column's lists to `carry`, clamped when a list got shorter. */
    void restoreScroll(const MixerScrollCarry& carry);
    MixerRowsMotion& getRowsMotion() noexcept { return rowsMotion_; }
    MixerRowsMotion& getRowsMotionForTest() noexcept { return rowsMotion_; }
    /** Starts the dropped send row's settle on this (rebuilt) column -- see MixerSendList::startSettleFrom. */
    void startSendSettle(int finalRow, float fromY) { sendList_.startSettleFrom(finalRow, fromY); }

    /** Test seam: the send rows this column is showing. */
    MixerSendList& getSendListForTest() noexcept { return sendList_; }
    MixerSectionViewport& getSectionViewportForTest(MixerSection section) noexcept;
    MixerSectionDivider& getSectionDividerForTest(MixerSection section) noexcept { return dividers_[(size_t)section]; }
    MixerCollapsedSection& getCollapsedSectionForTest(MixerSection section) noexcept {
        return collapsed_[(size_t)section];
    }

    /** One 10 Hz tick -- see MixerMeter's own header comment for the driving chain.
     *  `elapsedSeconds`: measured once by MixerPanelComponent::refreshMeters() and threaded down
     *  so every column's ballistics (and this one's clip readout) advance by the same real time,
     *  independent of the poll's actual (tab-visibility-gated) cadence. */
    void refreshMeter(float elapsedSeconds);

    /** The meter itself -- a test seam for reading displayed/peak-hold dB directly. */
    MixerMeter& getMeterForTest() noexcept { return meter_; }
    /** The clip readout -- Cubase's "Meter Peak Level" field. A test seam for reading its
     *  text/clip state and driving its real mouse-click reset path. */
    MixerMeterReadout& getMeterReadoutForTest() noexcept { return meterReadout_; }
    /** Resets this column's clip readout -- called by the header's "Reset Meters" action
     *  and by an Option/Alt-click on ANY column's readout (see onResetAllMetersRequested below). */
    void resetMeterReadout() { meterReadout_.reset(); }

    /** Fires when this column's readout is Option/Alt-clicked -- MixerPanelComponent wires
     *  every column's instance of this to its own resetAllMeterReadouts(). */
    std::function<void()> onResetAllMetersRequested;

    // ---- MIDI Learn (MixerColumnMidiLearn.cpp -- see its file comment for the design;
    // reuses the module-card pattern via Source/UI/MidiRemote/MidiLearnMenu.h) ----

    /** Test/inspection: the param a right-click on `component` would open MIDI Learn for, or null
     *  -- mirrors ModuleComponent::findMidiLearnableParamForTest. */
    juce::RangedAudioParameter* findMidiLearnableParamForTest(const juce::Component* component) const;

    /** Test/inspection: whether `component`'s parameter was automated as of the last tick. */
    bool isAutomatedMarkerShownForTest(const juce::Component* component) const {
        for (const auto& e : midiLearnableEntries_)
            if (e.component == component)
                return e.automated.fade.isAutomated();
        return false;
    }

    /** Test/inspection: `component`'s MIDI-mapped badge cache, as of the last refreshMidiLearnBadges(). */
    bool isMidiLearnBadgeMappedForTest(const juce::Component* component) const;

    // Test seam for the armed breathing outline's per-tick repaint -- see refreshMeter().
    int getMidiLearnArmedRepaintCountForTest() const noexcept { return midiLearnArmedRepaintCount_; }

    /** Appends every learnable control here (parameters, and Solo as a node command) for the
     *  pick-target overlay. */
    void collectPickCandidates(std::vector<PickCandidate>& out) const;

    /** Same seam as ModuleComponent::setShowContextMenuHookForTest -- juce::PopupMenu never runs
     *  in a test process (docs/development/test-patterns.md), so a test installs a capturing hook
     *  to inspect the menu a real right-click mouseDown() built, without ever opening a popup. A
     *  null hook restores the real showMenuAsync() behaviour. */
    void setShowContextMenuHookForTest(std::function<void(juce::PopupMenu&)> hook) {
        showContextMenuHook_ = hook ? std::move(hook) : [](juce::PopupMenu& m) {
            m.showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
        };
    }

    void mouseDown(const juce::MouseEvent& event) override;

    /** Arms/clears (empty id) the breathing outline for the control bound to `paramId`. Message
     *  thread only -- called by MidiLearnController via MixerPanelComponent::setMidiLearnArmed. */
    void setMidiLearnArmedParam(const juce::String& paramId);

    /** Same contract as setMidiLearnArmedParam() above, for the Solo node command's own
     *  breathing outline -- called by MixerPanelComponent::setMidiLearnArmedSolo/clearMidiLearnArmedSolo. */
    void setMidiLearnArmedSolo(bool armed);

    /** Forwarded to MixerPanelComponent's single set of Solo-learn callbacks (rebuild()) --
     *  fired from this column's own mouseDown() on a right-click on soloButton_, mirroring how a
     *  registered parameter control fires graphEditor_->onMidiLearnRequested/onMidiForgetRequested.
     *  Null (the default) is a wired-nothing no-op, same contract as GraphEditor's own callbacks. */
    std::function<void()> onSoloMidiLearnRequested;
    std::function<void()> onSoloMidiForgetRequested;
    std::function<juce::String()> onQuerySoloMidiMapping;

    /** Re-reads mute/solo from the bound module/strip and repaints -- called by
     *  MixerPanelComponent::refreshLiveMixerVisuals() after something OTHER than this column's own
     *  click changes solo (a MIDI Remote node-command press, or a sibling-live-view refresh).
     *  A no-op post-unbind (graph_ null), same guard toggleSoloed() above already uses. */
    void refreshMuteSoloVisual();
    /** The folder that mutes this channel (empty = none): its M shows lit but dimmer, naming the folder. */
    void setMutedByFolder(const juce::String& folderName) { mutedByFolder_ = folderName; }

    /** Re-tints the header swatch (and top stripe) in place -- the cheap path for a track colour edit, which must
     *  not rebuild the column (MixerPanelComponent::refreshTrackColours()). */
    void setHeaderColour(juce::Colour colour, bool restored = false) {
        header_.setColour(colour, restored); // an undo or redo eases it
        shownColumn_.colour = colour;
    }
    /** The colour the header's dot and stripe are drawn in now, and a rebuilt column's glide from its predecessor's. */
    juce::Colour getDrawnHeaderColour() const { return header_.getDrawnColour(); }
    void glideHeaderColourFrom(juce::Colour from) { header_.glideColourFrom(from); }
    RestoredColourGlide& headerColourGlide() noexcept { return header_.colourGlide(); }

    /** Whether the header's dot opens a colour picker; false leaves it a plain swatch. */
    void setColourEditable(bool editable, const juce::String& shortcut = {}) {
        header_.setColourEditable(editable, shortcut);
    }
    juce::Rectangle<int> getColourDotScreenBounds() const { return header_.getColourDotScreenBounds(); }
    /** Fires when the dot is clicked or activated from the keyboard, with its screen bounds. */
    std::function<void(juce::Rectangle<int>)> onColourPickRequested;

    /** Makes the header a drag handle for reordering this column (see MixerColumnHeader::ReorderHooks);
     *  a column that never calls it stays fixed. */
    void setReorderHooks(MixerColumnHeader::ReorderHooks hooks);
    /** Sets the callback for a right-click on the header (the pin menu). */
    void setHeaderContextMenu(std::function<void(const juce::MouseEvent&)> callback);
    /** 0..1: how strongly the column is drawn lifted (accent border and tint) while it is dragged. */
    void setLift(float lift);

private:
    void toggleOwnMuted();
    void toggleOwnSoloed();
    /** The strips linked with this one (not itself), found in the graph by uuid, so a hidden strip follows too. */
    std::vector<juce::AudioProcessorGraph::Node*> linkedPeerNodes();
    std::vector<juce::AudioParameterFloat*> linkedPeerGains();
    void setLinkedMuted(bool muted);
    void setLinkedSoloed(bool soloed);
    synth::NodeUuidCache uuidLookup_;
    ChannelStripModule* stereoStrip() const;
    ChannelStripModule* outputStrip() const;
    void setUpOutputButton();
    void refreshOutputButton();
    void refreshPanTooltip();
    void refreshPanTooltipIfModeChanged();
    void rebindControls();
    void refreshCollapsedSummaries(int insertCount, int sendCount, bool hasEq);
    void layoutSections(const MixerSectionLayout::Geometry& geometry, juce::Rectangle<int> inner);
    void setUpEqBypass();
    void refreshEqBypass();
    void layoutEqSection(juce::Rectangle<int> area, bool hidden, float open);
    void refreshEqEmptyNote();
    void playEqBypassMotion(const juce::String& previousUuid, float previousDim);
    void refreshMuteSoloAccessibility(ModuleBase* module, ChannelStripModule* strip);

    /** header_.onNameEdited's handler -- see MixerColumnHeader.h's own class comment for the rename
     *  design, and this method's definition (MixerColumnComponent.cpp) for why a boxed strip's
     *  rename goes to its macro instead of a second, competing name (see docs/mixer/panel.md). */
    void commitHeaderRename(const juce::String& newName);

    /** Registers `control` as a MIDI-learnable target for `param` (a no-op if `param` is null,
     *  mirroring synth::ui::MidiLearnableRegistry::add) and, the FIRST time `control` is
     *  seen, attaches this column as its MouseListener so a right-click on it reaches mouseDown()
     *  below -- see MixerColumnMidiLearn.cpp. */
    void registerMidiLearnable(juce::Component& control, juce::RangedAudioParameter* param);
    /** Same registration shape as registerMidiLearnable() above, for the Solo node command
     *  entry (no juce::RangedAudioParameter -- ChannelStripModule::soloed_ is engine state). Only
     *  called from rebindControls() when soloButton_ is visible (a ChannelStrip column). */
    void registerSoloMidiLearnable();
    /** Split out of mouseDown() (MixerColumnMidiLearn.cpp) -- one branch per registry entry kind. */
    void showParamMidiLearnMenu(juce::RangedAudioParameter& param);
    void appendAutomateMenuItem(juce::PopupMenu& menu, juce::RangedAudioParameter& param);
    void showSoloMidiLearnMenu();
    void refreshMidiLearnBadges();
    void repaintArmedMidiLearnOutline(); // Keeps the armed breathing outline animating; see .cpp
    void paintMidiLearnOverlays(juce::Graphics& g);
    /** The automation-lane marker beside every automated control (MixerColumnAutomationMarker.cpp): one query per
     *  column on the 10 Hz tick, repainting only while a marker fades or changes. */
    void refreshAutomatedMarkers();
    /** Asks the graph which plugins feeding this strip are switched off after a crash and shows the header's badge to
     *  match, only when HostedPluginModule::switchedOffRevision() moved since the last look (or `force`). */
    void refreshSwitchedOffPlugins(bool force, bool snap);
    juce::String pluginOffUuid_; // the first switched-off plugin's node, where the badge's press goes
    void paintAutomatedMarkers(juce::Graphics& g);
    std::unique_ptr<synth::ui::AutomatedMarkerTicker> automatedTicker_;

    /** One entry per learnable control currently bound -- cleared and rebuilt by rebindControls()
     *  (and, for send rows, by sendList_'s own onSendKnobBuilt callback fired from inside it),
     *  and cleared again by unbindFromGraph() since `param` is a raw pointer into the graph node
     *  this column is about to be detached from (Source/UI/CLAUDE.md's mixer-unbind invariant).
     *  `param` is null for the Solo entry -- `isSolo` (and `targetName`, used for its menu
     *  label/query in place of param->getName()) distinguish it from "not yet resolved". */
    struct MidiLearnableEntry {
        juce::Component* component = nullptr;
        juce::RangedAudioParameter* param = nullptr;
        bool isSolo = false;
        juce::String targetName;
        bool mapped = false;
        juce::String label;       // the assignment ("Knob 1 on ..."), empty when unmapped
        juce::String baseTooltip; // the control's own tooltip, without the MIDI line
        synth::ui::AutomatedControlState automated;
    };
    std::vector<MidiLearnableEntry> midiLearnableEntries_;
    /** The ONE place a mapped control's tooltip is built: `base` (the control's own text), then its "MIDI: <label>"
     *  line when it is mapped. Every owner of such a control's tooltip text (pan mode, mute by folder, solo, send
     *  rows) sets it through here so the line is never dropped; a control with no entry just gets `base`. The
     *  fader's text is MixerFader's own, which takes the label. */
    void setControlTooltip(juce::Component& control, const juce::String& base);
    void applyEntryTooltip(const MidiLearnableEntry& entry);
    /** Puts every control's own tooltip back and empties the registry (the graph under it is going away). */
    void clearMidiLearnableEntries();
    /** Controls this column has already addMouseListener'd itself onto -- registerMidiLearnable()
     *  consults this so a control shared across two rebindControls() calls (the fader, pan, mute)
     *  is never double-registered as a listener. Send-row knobs are recreated by
     *  MixerSendList::rebuildKnobs() on every setEntries(), so they're never in here twice either. */
    std::vector<juce::Component*> midiLearnListenerTargets_;
    juce::String midiLearnArmedParamId_;
    double midiLearnArmedSinceMs_ = 0.0;
    // Solo's own armed flag/timestamp -- separate from the paramId-keyed pair above since
    // Solo has no juce::RangedAudioParameter identity to key on.
    bool midiLearnArmedSolo_ = false;
    double midiLearnArmedSoloSinceMs_ = 0.0;
    // Backs getMidiLearnArmedRepaintCountForTest() -- test-only, never read in production.
    int midiLearnArmedRepaintCount_ = 0;
    /** Set in the constructor to `[](juce::PopupMenu& m) { m.showMenuAsync(...); }`; a test
     *  replaces it via setShowContextMenuHookForTest(). */
    std::function<void(juce::PopupMenu&)> showContextMenuHook_ = [](juce::PopupMenu& m) {
        m.showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
    };

    GraphEditor* graphEditor_ = nullptr;
    juce::AudioProcessorGraph* graph_ = nullptr;
    AppUndoManager* undoManager_ = nullptr;
    AudioEngine* audioEngine_ = nullptr;
    synth::MacroSet* macros_ = nullptr; // commitHeaderRename() only -- everything else already threads its own
    // Which consume-on-read latch slot refreshMeter() polls -- see configure()'s own comment.
    synth::MeterReader meterReader_ = synth::MeterReader::Mixer;

    juce::AudioProcessorGraph::NodeID nodeId_;
    juce::String uuid_;
    bool showsSources_ = false;
    synth::MixerColumn shownColumn_; // what the last setColumn() was given, for showsColumn()
    juce::String shownSources_;
    juce::String mutedByFolder_;
    /** The uuid of the first (signal-order) Parametric EQ among this column's inserts -- see
     *  rebindControls(). Empty when the column has no EQ insert. */
    juce::String eqNodeUuid_;
    juce::String editOnCanvasTarget_;
    /** The same EQ's NodeID -- compared against MixerInsertList::onBeforeNodeRemoved's argument to
     *  unbind eqThumbnail_ before a live row-menu removal frees the module it's bound to (use-after-free
     *  fix; unbindFromGraph() above handles the graph-replacing-restore case, not this one). Empty
     *  (default-constructed) when the column has no EQ insert. */
    juce::AudioProcessorGraph::NodeID eqNodeId_;

    MixerColumnHeader header_;
    MixerInsertList insertList_;
    MixerEqThumbnail eqThumbnail_;
    MixerIconButton eqBypassButton_{"mixerEqBypass"};
    MixerEmptySectionNote eqEmptyNote_{"No EQ"}; // shown in the EQ row when the column has no EQ insert
    MixerSendList sendList_;
    MixerRowsMotion rowsMotion_{*this};
    // Used only until setSectionLayout() hands over the panel's shared one (a standalone column).
    MixerSectionLayout ownSectionLayout_;
    MixerSectionLayout* sectionLayout_ = &ownSectionLayout_;
    MixerSectionViewport insertViewport_;
    MixerSectionViewport sendViewport_;
    std::array<MixerSectionDivider, MixerSectionLayout::kSectionCount> dividers_;
    std::array<MixerCollapsedSection, MixerSectionLayout::kSectionCount> collapsed_;
    // After the viewports and strips they fade (destroyed first).
    std::array<std::unique_ptr<MixerSectionSwap>, MixerSectionLayout::kSectionCount> sectionSwaps_;
    std::unique_ptr<juce::Slider> panSlider_; // a FineDragSlider, made in the constructor
    MixerPanValueText panValueText_;          // "L 100" / "Center" / "R 100" beside the knob
    std::unique_ptr<juce::SliderParameterAttachment> panAttachment_;
    juce::String panShortcutText_;
    int shownStereoPanMode_ = -1; // the mode the pan tooltip names; -1 = none (a Mono strip, or not built yet)
    MixerFader fader_;
    MixerMeter meter_;
    MixerMeterReadout meterReadout_;
    // Right-click-safe so a MIDI Learn menu can open on Mute/Solo without also
    // toggling them -- see Source/UI/MidiRemote/MidiLearnMenu.h's RightClickSafeButton comment.
    // Solo's target is a NODE COMMAND, not a juce::RangedAudioParameter (ChannelStripModule::soloed_
    // is engine state, Source/Modules/ChannelStripModule.h) -- see MixerColumnMidiLearn.cpp.
    synth::ui::midilearn::RightClickSafeButton<juce::TextButton> muteButton_{"M"};
    synth::ui::midilearn::RightClickSafeButton<juce::TextButton> soloButton_{"S"};
    juce::TextButton outputButton_;
    juce::String shownOutputKey_; // what the chip last showed, so the 10 Hz tick relabels it only on a change
    std::function<void(juce::PopupMenu&)> showOutputMenuHook_;
    bool keyboardFocused_ = false;
    bool trackSelected_ = false;
    FadeAmount trackWash_{*this}; // the wash fades in and out with the selection
    float lift_ = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerColumnComponent)
};

} // namespace synth::ui
