// Concern: MixerColumnComponent's layout, param binding (pan/mute/solo -- fader
// binding lives in MixerFader itself) and the column-click-selects-macro gesture.
#include "MixerColumnComponent.h"
#include "MixerIconColumns.h"
#include "MixerTrackSelectionHost.h"
#include "UI/Controls/FineDrag/FineDragSlider.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/SurfacePress.h"
#include "UI/Theme/CardDepth.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Timeline/FolderMuteLook.h"

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/ChannelMacroLookup.h"
#include "Mixer/PeakMeterLatch.h"
#include "MixerPanAccessibilityText.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/ModuleBase.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "Plugin/Hosting/SwitchedOffPlugins.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Widened from the pre-meters-rework 10 px so two dB-scale bars + tick labels are legible
// (docs/mixer/mixer.md meters section) -- see MixerMeterScale.h's kBarsAreaWidth/kLabelMinWidth for the
// exact pixel budget this must cover. Kept as narrow as that budget allows so the column itself
// doesn't grow wider than necessary.

// applyPanAccessibilityText moved to MixerPanAccessibilityText.h so MixerSendList's
// own per-send pan knobs can share the exact same "Center"/"50% left"/"50% right" phrasing instead
// of a second copy -- see that header's own comment for why every caller must reapply it AFTER
// constructing its SliderParameterAttachment.

juce::AudioParameterFloat* findFloatParam(juce::AudioProcessor& processor, const juce::String& paramId) {
    for (auto* param : processor.getParameters())
        if (auto* floatParam = dynamic_cast<juce::AudioParameterFloat*>(param);
            floatParam != nullptr && floatParam->paramID == paramId)
            return floatParam;
    return nullptr;
}

// ModuleBase's own mutedParam (paramID "muted", Source/Modules/ModuleBase.h) is private
// with no accessor of its own -- mirrors findFloatParam's identity-scan idiom rather than adding
// one, since every other param lookup in this file already goes through getParameters() this way.
juce::AudioParameterBool* findBoolParam(juce::AudioProcessor& processor, const juce::String& paramId) {
    for (auto* param : processor.getParameters())
        if (auto* boolParam = dynamic_cast<juce::AudioParameterBool*>(param);
            boolParam != nullptr && boolParam->paramID == paramId)
            return boolParam;
    return nullptr;
}

} // namespace

MixerColumnComponent::MixerColumnComponent() {
    panSlider_ = std::make_unique<synth::ui::FineDragSlider>();
    addAndMakeVisible(header_);
    header_.onHeaderClicked = [this] {
        if (onColumnClicked)
            onColumnClicked();
    };
    header_.onNameEdited = [this](const juce::String& newName) { commitHeaderRename(newName); };
    header_.onLinkChipClicked = [this] {
        if (onLinkChipClicked)
            onLinkChipClicked();
    };
    fader_.linkedPeers = [this] { return linkedPeerGains(); };
    header_.onColourClicked = [this](juce::Rectangle<int> dotScreenBounds) {
        if (onColourPickRequested)
            onColourPickRequested(dotScreenBounds);
    };

    insertViewport_.setList(insertList_);
    addAndMakeVisible(insertViewport_);
    header_.onPluginOffClicked = [this] {
        if (onEditOnCanvas && pluginOffUuid_.isNotEmpty())
            onEditOnCanvas(pluginOffUuid_);
    };
    header_.onEditOnCanvasClicked = [this] {
        if (onEditOnCanvas)
            onEditOnCanvas(editOnCanvasTarget_);
    };
    insertList_.onModuleAdded = [this](juce::AudioProcessorGraph::NodeID node) {
        if (onRowAdded)
            onRowAdded(MixerRowKind::Insert, (int)node.uid);
    };
    sendList_.onSendAdded = [this](int slot) {
        if (onRowAdded)
            onRowAdded(MixerRowKind::Send, slot);
    };
    insertList_.onMutated = [this] {
        if (onMutated)
            onMutated();
    };
    auto focusModule = [this](const juce::String& uuid) {
        if (onFocusModule)
            onFocusModule(uuid);
    };
    insertList_.onFocusModule = focusModule;
    sendList_.onFocusModule = focusModule;
    insertList_.onPreferredHeightChanged = [this] {
        insertViewport_.setContentHeight(insertList_.getPreferredHeight());
    };
    // A live "Remove" from the row menu frees the removed node's processor
    // synchronously (see MixerInsertList::onBeforeNodeRemoved's own comment), before the eventual
    // MixerPanelComponent::rebuild() this column's own onMutated triggers gets a chance to destroy
    // eqThumbnail_ -- so unbind it here, synchronously, whenever the node being removed is the one
    // it's currently bound to. A no-op for every other row.
    insertList_.onBeforeNodeRemoved = [this](juce::AudioProcessorGraph::NodeID nodeId) {
        if (nodeId == eqNodeId_)
            eqThumbnail_.setEqModule(nullptr);
    };

    addChildComponent(eqThumbnail_); // hidden by default -- MixerEqThumbnail::setVisible(false)
    eqThumbnail_.onClicked = [this] {
        if (onEditOnCanvas)
            onEditOnCanvas(eqNodeUuid_);
    };
    setUpEqBypass();
    addChildComponent(eqEmptyNote_);
    eqThumbnail_.onFlatChanged = [this] { refreshEqEmptyNote(); };

    sendViewport_.setList(sendList_);
    addAndMakeVisible(sendViewport_);
    sendList_.onMutated = [this] {
        if (onMutated)
            onMutated();
    };

    for (size_t i = 0; i < dividers_.size(); ++i) {
        addAndMakeVisible(dividers_[i]);
        addChildComponent(collapsed_[i]);
        sectionSwaps_[i] = std::make_unique<MixerSectionSwap>(i == 0   ? &insertViewport_
                                                              : i == 1 ? &sendViewport_
                                                                       : nullptr,
                                                              collapsed_[i]);
    }
    // A standalone column (no panel) still reacts to its own dividers and strips.
    ownSectionLayout_.onGeometryChanged = [this] { resized(); };
    ownSectionLayout_.onAppearanceChanged = [this] { repaintSectionDividers(); };
    setSectionLayout(ownSectionLayout_);

    panSlider_->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    panSlider_->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    // MixerPanelComponent is the single focusable leaf -- every child control gives up
    // keyboard focus so Up/Down/Enter/M/S/R always reach the panel's own keyPressed() (the keyboard-focus
    // trap docs/control/shortcuts.md documents: a focused Slider eats Up/Down, a focused TextButton eats
    // Return/Space).
    panSlider_->setWantsKeyboardFocus(false);
    applyPanAccessibilityText(*panSlider_);
    addAndMakeVisible(*panSlider_);
    addAndMakeVisible(panValueText_);
    panSlider_->onValueChange = [this] { panValueText_.setPan(panSlider_->getValue()); };

    addAndMakeVisible(fader_);
    addAndMakeVisible(meter_);
    addAndMakeVisible(meterReadout_);
    meterReadout_.onResetAllRequested = [this] {
        if (onResetAllMetersRequested)
            onResetAllMetersRequested();
    };

    addAndMakeVisible(muteButton_);
    muteButton_.setClickingTogglesState(false);
    muteButton_.setWantsKeyboardFocus(false);
    addAndMakeVisible(soloButton_);
    soloButton_.setClickingTogglesState(false);
    soloButton_.setWantsKeyboardFocus(false);
    setUpOutputButton();
}

void MixerColumnComponent::configure(juce::AudioProcessorGraph& graph, AppUndoManager& undoManager,
                                     synth::MacroSet& macros, GraphEditor& graphEditor, AudioEngine& audioEngine,
                                     synth::MeterReader meterReader) {
    graphEditor_ = &graphEditor;
    graph_ = &graph;
    undoManager_ = &undoManager;
    eqThumbnail_.setUndoManager(&undoManager);
    audioEngine_ = &audioEngine;
    macros_ = &macros;
    meterReader_ = meterReader;
    insertList_.configure(graph, undoManager, macros, graphEditor);
    sendList_.configure(graph, undoManager, macros, graphEditor);
    // Fires once per send row rebuilt inside sendList_ (MixerSendList::rebuildKnobs(),
    // itself triggered by setEntries() from setColumn() below) so this column's ONE MIDI-learn
    // registry covers send levels too, without MixerSendList needing a menu/registry of its own --
    // see MixerColumnMidiLearn.cpp.
    sendList_.onSendKnobBuilt = [this](juce::Slider& knob, juce::RangedAudioParameter* param) {
        registerMidiLearnable(knob, param);
    };
}

void MixerColumnComponent::setColumn(const synth::MixerColumn& column, const juce::String& sources) {
    nodeId_ = column.nodeId;
    uuid_ = column.uuid;
    shownColumn_ = column;
    shownSources_ = sources;

    header_.setColour(column.colour);
    header_.setDisplayName(column.name);
    // A linked column has exactly one feeding track, so `sources` is that track's name.
    header_.setLinkedTrack(column.linkedToTrack, column.linkedToTrack ? sources : juce::String());
    header_.setBusBadgeVisible(column.kind == synth::MixerColumn::Kind::Bus);
    juce::StringArray receivesFrom;
    for (const auto& name : column.receivesFrom)
        receivesFrom.add(name);
    header_.setReceivesFrom(receivesFrom);

    // `sources` is the caller-resolved (comma-joined) names of column.feedingTracks, or a bus's feeding strips.
    // A linked channel's single track usually carries the channel's own name, and the link glyph already says so,
    // so the badge shows only when the sources differ from it. It lives in the header, so a channel without one
    // costs no row and the columns' faders stay level without any reserved space.
    showsSources_ = sources.isNotEmpty() && sources != column.name;
    header_.setSources(showsSources_ ? sources : juce::String());
    // A branching chain names its own target (the first boxed module's macro); any other column edits its channel.
    editOnCanvasTarget_ = column.editOnCanvasTargetUuid.isNotEmpty() ? column.editOnCanvasTargetUuid : column.uuid;
    insertList_.setEntries(column.inserts, column.insertChainIsLinear, column.sourceNodeId, column.nodeId,
                           column.dangling);

    // The first Parametric EQ in signal order gets the column's curve thumbnail --
    // Cubase's own single-slot idiom. A second EQ further down the chain stays reachable through
    // the insert list itself; this is a deliberate scope trim, not an oversight.
    ParametricEQModule* firstEq = nullptr;
    eqNodeUuid_.clear();
    eqNodeId_ = {};
    if (graph_ != nullptr) {
        for (const auto& entry : column.inserts) {
            auto* node = graph_->getNodeForId(entry.nodeId);
            auto* processor = node != nullptr ? node->getProcessor() : nullptr;
            if (auto* eq = dynamic_cast<ParametricEQModule*>(processor)) {
                firstEq = eq;
                eqNodeUuid_ = entry.uuid;
                eqNodeId_ = entry.nodeId;
                break;
            }
        }
    }
    eqThumbnail_.setEqModule(firstEq, graph_, eqNodeId_);
    refreshCollapsedSummaries(synth::countInsertModules(column.inserts), (int)column.sends.size(), firstEq != nullptr);
    refreshEqBypass();

    // Accessible names -- "<name> fader"/"pan", e.g. "Lead 1 fader, -3.0 dB" (JUCE speaks
    // the minus sign as "minus"). setTitle() on `this` is what createAccessibilityHandler()'s
    // group role announces for the column itself.
    setTitle(column.name);
    fader_.setChannelName(column.name);
    panSlider_->setTitle(column.name + " pan");
    setPanShortcutText(panShortcutText_);
    meter_.setTitle(column.name + " meter");
    meter_.setTooltip("Output level meter");
    meterReadout_.setTitle(column.name + " peak");
    meterReadout_.setFieldTestId(column.name + " peak field");
    meterReadout_.setTestModeId(column.name + " meterReadout"); // the running peak, for a scenario to read
    panValueText_.setFieldTestId(column.name + " pan field");
    fader_.setLevelFieldId(column.name + " level field");
    // The EQ curve's title is refreshEqBypass()'s. Its tooltip and description carry the live band count
    // (MixerEqThumbnail::refreshBandCount).

    rebindControls();
    // Must run AFTER rebindControls() -- it clears midiLearnableEntries_ and would wipe out
    // send-row entries registered by sendList_.onSendKnobBuilt (fired from rebuildKnobs() inside
    // setEntries()) if this ran first.
    sendList_.setEntries(column.sends, column.nodeId);
    refreshSwitchedOffPlugins(true, true);
    resized();
}

// Everything setColumn() shows is read from `column` and `sources`, and the controls it binds stay live through their
// own parameter listeners, so an equal pair means the column already shows what a fresh one would (the panel's
// incremental rebuild keeps it; MixerPanelComponent::rebuild).
bool MixerColumnComponent::showsColumn(const synth::MixerColumn& column, const juce::String& sources) const {
    return column == shownColumn_ && sources == shownSources_;
}

// The nodes whose processors this column holds pointers into: the strip (fader, pan, mute, solo, meter, send rows,
// MIDI Learn entries) and its inserts (the EQ thumbnail binds the first Parametric EQ among them).
bool MixerColumnComponent::bindsAnyOf(const std::set<juce::uint32>& uids) const {
    if (uids.count(nodeId_.uid) != 0)
        return true;
    for (const auto& insert : shownColumn_.inserts)
        if (uids.count(insert.nodeId.uid) != 0)
            return true;
    return false;
}

// header_'s inline rename commits here. A boxed strip's column name already comes from its MACRO
// (stripColumnName's own priority, Source/Mixer/MixerModel/MixerModelSends.cpp) -- reusing the
// macro's own rename (MacroGroupController::renameMacro, the same path a macro card's own rename
// uses, and which itself keeps a linked track's name in the SAME undo step) is what keeps this to
// ONE name per column instead of a second, silently-losing one on ChannelStripModule that
// stripColumnName would just shadow. Only once the strip has no macro of its own does the strip's
// own persisted name (ChannelStripModule::setStripName) become the thing being edited at all
// (see docs/mixer/panel.md).
void MixerColumnComponent::commitHeaderRename(const juce::String& rawNewName) {
    const juce::String newName = rawNewName.trim();
    if (graph_ == nullptr || undoManager_ == nullptr) {
        header_.restoreDisplayName();
        return;
    }

    if (const auto* macro = macros_ != nullptr ? synth::nearestChannelMacro(*graph_, *macros_, uuid_) : nullptr) {
        if (graphEditor_ != nullptr && newName.isNotEmpty())
            graphEditor_->getMacroController().renameMacro(macro->id, newName);
        else
            header_.restoreDisplayName(); // empty commit or no editor -- never blank a macro
        if (onMutated)
            onMutated();
        return;
    }

    auto* node = graph_->getNodeForId(nodeId_);
    auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
    if (strip == nullptr) {
        header_.restoreDisplayName(); // Direct/Master never reach here (rename disabled), so this is only a
        return;                       // stale/detached column mid-unbind
    }

    const auto before = strip->getExtraState();
    strip->setStripName(newName); // empty clears it back to today's macro/track-walk/"Channel N" rule
    const auto after = strip->getExtraState();
    undoManager_->recordNodeExtraStateChange(*graph_, nodeId_, before, after);
    if (onMutated)
        onMutated(); // refreshes the column from a fresh buildMixerSnapshot, same as any other edit here
}

// Through the slider, so the attachment writes the parameter and the knob and its screen-reader value follow; the
// capture/push pair around it makes each press one undo step, the same bracket toggleMuted uses.
bool MixerColumnComponent::nudgePan(float delta) {
    if (panAttachment_ == nullptr || graph_ == nullptr || undoManager_ == nullptr)
        return false;
    undoManager_->captureBeforeState(*graph_);
    panSlider_->setValue(
        juce::jlimit(panSlider_->getMinimum(), panSlider_->getMaximum(), panSlider_->getValue() + delta),
        juce::sendNotificationSync);
    undoManager_->pushSnapshotFromCapture(*graph_);
    return true;
}

void MixerColumnComponent::setPanShortcutText(const juce::String& keys) {
    panShortcutText_ = keys;
    refreshPanTooltip();
}

void MixerColumnComponent::rebindControls() {
    panAttachment_.reset();
    fader_.unbind();
    clearMidiLearnableEntries();

    if (graph_ == nullptr)
        return;
    auto* node = graph_->getNodeForId(nodeId_);
    auto* processor = node != nullptr ? node->getProcessor() : nullptr;
    if (processor == nullptr)
        return;

    if (auto* gainParam = findFloatParam(*processor, "gain"); gainParam != nullptr && undoManager_ != nullptr) {
        fader_.setRestoreGlideKey(synth::ui::restoreGlideKey(*processor, *gainParam));
        fader_.bind(*graph_, *undoManager_, *gainParam);
        registerMidiLearnable(fader_.getSlider(), gainParam);
    }
    if (auto* panParam = findFloatParam(*processor, "pan")) {
        const auto floatRange = panParam->getNormalisableRange();
        panSlider_->setNormalisableRange(juce::NormalisableRange<double>(
            (double)floatRange.start, (double)floatRange.end, (double)floatRange.interval, (double)floatRange.skew,
            floatRange.symmetricSkew));
        panAttachment_ = std::make_unique<juce::SliderParameterAttachment>(*panParam, *panSlider_);
        applyPanAccessibilityText(*panSlider_); // see this file's own comment on applyPanAccessibilityText
        panValueText_.setPan(panSlider_->getValue());
        synth::ui::glideOnRestore(*panSlider_, synth::ui::restoreGlideKey(*processor, *panParam),
                                  [this](double pan) { panValueText_.setPan(pan); });
        registerMidiLearnable(*panSlider_, panParam);
    }
    if (auto* muteParam = findBoolParam(*processor, "muted"))
        registerMidiLearnable(muteButton_, muteParam);

    auto* module = dynamic_cast<ModuleBase*>(processor);
    muteButton_.onClick = [this] { toggleMuted(); };
    const bool isChannelStrip = dynamic_cast<ChannelStripModule*>(processor) != nullptr;
    soloButton_.setVisible(isChannelStrip);
    soloButton_.onClick = [this] { toggleSoloed(); };
    // Only a ChannelStrip column's Solo is MIDI-learnable (soloButton_ is hidden, and has
    // no node command to point at, on every other column kind).
    if (isChannelStrip)
        registerSoloMidiLearnable();
    refreshMuteSoloAccessibility(module, dynamic_cast<ChannelStripModule*>(processor));
    juce::ignoreUnused(module);
    refreshOutputButton();
}

void MixerColumnComponent::refreshMuteSoloAccessibility(ModuleBase* module, ChannelStripModule* strip) {
    // The M/S buttons are constructed with setClickingTogglesState(false) (this file's own
    // ctor) so a click's onClick lambda stays the single writer of mute/solo state -- otherwise
    // the button would self-toggle its visual state independently of whether the mutation actually
    // applied. Mirroring the module's real state into setToggleState() here (called after every
    // toggle, and once from rebindControls()) is what makes the button's PAINTED pressed state
    // track reality at all -- it never showed pressed before this (a latent bug). The accessible
    // title carries the on/off state explicitly in words rather than leaning on JUCE's stock
    // Button accessibility role, which keys off getClickingTogglesState() (false here) and so
    // would report a plain button regardless of setToggleState().
    const juce::String name = header_.getDisplayName();
    const bool muted = module != nullptr && module->isMuted();
    const bool byFolder = showMuteState(muteButton_, muted, mutedByFolder_);
    header_.setMuteDimmed(muted || mutedByFolder_.isNotEmpty());
    muteButton_.setTitle(name + " mute, " +
                         (muted      ? juce::String("on")
                          : byFolder ? "on, muted by folder " + mutedByFolder_
                                     : juce::String("off")));
    setControlTooltip(muteButton_, byFolder ? mutedByFolderTooltip(mutedByFolder_) : juce::String("Mute this channel"));
    if (strip != nullptr) {
        const bool soloed = strip->isSoloed();
        soloButton_.setToggleState(soloed, juce::dontSendNotification);
        soloButton_.setTitle(name + " solo, " + (soloed ? "on" : "off"));
        setControlTooltip(soloButton_, "Solo this channel");
    }
}

void MixerColumnComponent::toggleMuted() {
    if (aroundSwitch)
        aroundSwitch(TrackSwitch::Mute, [this] { toggleOwnMuted(); });
    else
        toggleOwnMuted();
}

void MixerColumnComponent::toggleSoloed() {
    if (aroundSwitch)
        aroundSwitch(TrackSwitch::Solo, [this] { toggleOwnSoloed(); });
    else
        toggleOwnSoloed();
}

void MixerColumnComponent::toggleOwnMuted() {
    if (graph_ == nullptr || undoManager_ == nullptr)
        return;
    auto* n = graph_->getNodeForId(nodeId_);
    auto* m = n != nullptr ? dynamic_cast<ModuleBase*>(n->getProcessor()) : nullptr;
    if (m == nullptr)
        return;
    undoManager_->captureBeforeState(*graph_);
    const bool muted = !m->isMuted();
    m->setMuted(muted);
    setLinkedMuted(muted); // the strips linked with this one follow, inside the same undo step
    undoManager_->pushSnapshotFromCapture(*graph_);
    refreshMuteSoloAccessibility(m, dynamic_cast<ChannelStripModule*>(n->getProcessor()));
    repaint();
    if (onLiveStateChanged)
        onLiveStateChanged();
}

void MixerColumnComponent::toggleOwnSoloed() {
    if (graph_ == nullptr || undoManager_ == nullptr || audioEngine_ == nullptr)
        return;
    auto* n = graph_->getNodeForId(nodeId_);
    auto* strip = n != nullptr ? dynamic_cast<ChannelStripModule*>(n->getProcessor()) : nullptr;
    if (strip == nullptr)
        return;
    undoManager_->captureBeforeState(*graph_);
    // Never strip->setSoloed() directly -- the engine's soloed-strip count would go stale (root
    // CLAUDE.md / Source/CLAUDE.md).
    const bool soloed = !strip->isSoloed();
    audioEngine_->setChannelStripSoloed(nodeId_, soloed);
    setLinkedSoloed(soloed); // the strips linked with this one follow, inside the same undo step
    undoManager_->pushSnapshotFromCapture(*graph_);
    refreshMuteSoloAccessibility(dynamic_cast<ModuleBase*>(n->getProcessor()), strip);
    repaint();
    if (onLiveStateChanged)
        onLiveStateChanged();
}

// See this method's own header comment -- re-syncs the M/S visuals after something other
// than THIS column's own click flips solo (a MIDI Remote node-command press).
void MixerColumnComponent::refreshMuteSoloVisual() {
    if (graph_ == nullptr)
        return;
    auto* n = graph_->getNodeForId(nodeId_);
    auto* processor = n != nullptr ? n->getProcessor() : nullptr;
    if (processor == nullptr)
        return;
    refreshMuteSoloAccessibility(dynamic_cast<ModuleBase*>(processor), dynamic_cast<ChannelStripModule*>(processor));
    repaint();
}

void MixerColumnComponent::unbindFromGraph() {
    panAttachment_.reset();
    fader_.unbind();
    // The send rows hold SliderParameterAttachments onto the strip's own sendNLevel
    // parameters -- the same use-after-free-on-undo the fader/pan pair above exist to avoid.
    sendList_.unbindFromGraph();
    // Every entry's `param` is a raw pointer into a graph node's parameter -- same
    // use-after-free-on-undo hazard as panAttachment_/fader_/sendList_ above
    // (Source/UI/CLAUDE.md's mixer-unbind invariant). Rebuilt by the next rebindControls().
    clearMidiLearnableEntries();
    muteButton_.onClick = nullptr;
    soloButton_.onClick = nullptr;
    meter_.peakProvider = nullptr;
    // Same pre-restore discipline as the fader: detach the thumbnail's parameter listeners before
    // the graph-replacing mutation frees the module they point at (rebuild()'s eventual
    // setColumn()/setEqModule() re-binds against the NEW graph afterwards).
    eqThumbnail_.setEqModule(nullptr);
    graph_ = nullptr;
    undoManager_ = nullptr;
    audioEngine_ = nullptr;
}

void MixerColumnComponent::refreshMeter(float elapsedSeconds) {
    meter_.peakProvider = [this](int leg) -> float {
        if (graph_ == nullptr)
            return 0.0f;
        auto* node = graph_->getNodeForId(nodeId_);
        auto* processor = node != nullptr ? node->getProcessor() : nullptr;
        if (auto* strip = dynamic_cast<ChannelStripModule*>(processor))
            return strip->takeMeterPeak(meterReader_, leg);
        return 0.0f;
    };
    meter_.refresh(elapsedSeconds);
    meterReadout_.updatePeak(std::max(meter_.getDisplayedDbForTest(0), meter_.getDisplayedDbForTest(1)));
    // No timer of its own -- rides the SAME 10 Hz tick every other per-column visual
    // already uses (Source/UI/CLAUDE.md's no-unconditional-repaint rule), mirroring
    // ModuleComponent's own gated-timer precedent for its badge refresh.
    refreshMidiLearnBadges();
    refreshAutomatedMarkers();
    refreshSwitchedOffPlugins(false, false);
    refreshPanTooltipIfModeChanged();
    refreshOutputButton(); // a device change or an undo moves the output without this column
    // Same tick also keeps the armed breathing outline animating -- see that method's own
    // comment for why nothing did before this.
    repaintArmedMidiLearnOutline();
}

void MixerColumnComponent::setTrackSelected(bool selected) {
    if (trackSelected_ == selected)
        return;
    trackSelected_ = selected;
    trackWash_.setShown(selected);
}

// No list of surfaces: any part that is not a control and does not act on the press itself (SurfacePress.h) is the
// strip's, so space between sections, a list's empty area, the meter and the header all select. A new part that acts on
// a press only in places answers in partHandlesPress (EveryPointOfAStripEitherSelectsItOrBelongsToAControl checks).
bool MixerColumnComponent::isSelectionSurface(const juce::Component* c, juce::Point<int> local) const {
    return pressSelectsSurface(*this, c, local, [this](const juce::Component& part, juce::Point<int> at) {
        return partHandlesPress(part, at);
    });
}

bool MixerColumnComponent::partHandlesPress(const juce::Component& part, juce::Point<int> local) const {
    if (&part == &insertList_)
        return insertList_.handlesPressAt(local);
    if (&part == &sendList_)
        return sendList_.handlesPressAt(local);
    if (&part == &eqThumbnail_)
        return eqThumbnail_.handlesPressAt(local);
    for (const auto& divider : dividers_)
        if (&part == &divider)
            return divider.handlesPressAt(local);
    for (const auto& hidden : collapsed_)
        if (&part == &hidden)
            return hidden.handlesPressAt(local);
    return false;
}

bool MixerColumnComponent::isKeyboardFocusRingShown() const { return keyboardFocused_ && focusMarksShown(); }

void MixerColumnComponent::setKeyboardFocused(bool focused) {
    if (keyboardFocused_ == focused)
        return;
    keyboardFocused_ = focused;
    repaint();
}

std::unique_ptr<juce::AccessibilityHandler> MixerColumnComponent::createAccessibilityHandler() {
    // Role group -- the column's own name is what VoiceOver announces when Left/Right walks
    // onto it; the fader/pan/M/S beneath it read as their own child handlers (plan (c)).
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

// Parts read these to keep their grey text readable on the wash (MixerStripText.h).
std::vector<juce::Colour> MixerColumnComponent::backdropFills() const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    return {colors.surface, colors.surface.overlaidWith(colors.accent.withAlpha(kSelectionWashAlpha))};
}

juce::Colour MixerColumnComponent::drawnBackdrop() const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    return colors.surface.overlaidWith(colors.accent.withAlpha(kSelectionWashAlpha * trackWash_.value()));
}

void MixerColumnComponent::paint(juce::Graphics& g) {
    const auto bg = synth::theme::themeOf(*this).colors.surface;
    const auto border = synth::theme::controlEdge(synth::theme::themeOf(*this).colors, bg);
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    g.setColour(bg);
    g.fillRect(getLocalBounds());
    if (trackWash_.value() > 0.0f) {
        g.setColour(accent.withAlpha(kSelectionWashAlpha * trackWash_.value()));
        g.fillRect(getLocalBounds());
    }
    g.setColour(border);
    g.drawRect(getLocalBounds(), 1);
    synth::theme::paintCardInnerShade(g, getLocalBounds().toFloat(), 0.0f, synth::theme::themeOf(*this)); // Rich only
}

void MixerColumnComponent::setReorderHooks(MixerColumnHeader::ReorderHooks hooks) {
    header_.reorderHooks = std::move(hooks);
}

void MixerColumnComponent::setHeaderContextMenu(std::function<void(const juce::MouseEvent&)> callback) {
    header_.onContextMenu = std::move(callback);
}

// A no-op when the strength is unchanged, so the panel can call it every layout without repainting
// the column's controls.
void MixerColumnComponent::setLift(float lift) {
    if (lift == lift_)
        return;
    lift_ = lift;
    repaint();
}

void MixerColumnComponent::paintOverChildren(juce::Graphics& g) {
    // Badges/armed outline paint OVER every child control they annotate, same as
    // ModuleComponent's paintMidiLearnOverlays() -- must run before the keyboard-focus outline
    // below returns early so a mapped/armed control still shows its overlay on an unfocused column.
    paintMidiLearnOverlays(g);
    paintAutomatedMarkers(g);

    // A dragged column reads as raised: a faint light wash and an accent border, both fading with lift_.
    if (lift_ > 0.0f) {
        const auto liftAccent = synth::theme::themeOf(*this).colors.accent;
        g.setColour(juce::Colours::white.withAlpha(0.05f * lift_));
        g.fillRect(getLocalBounds());
        g.setColour(liftAccent.withMultipliedAlpha(lift_));
        g.drawRect(getLocalBounds(), 1);
    }

    // The one key-focus mark: the shared ring, shown while the panel holds the keys on this column (the panel holds
    // the focus, not the column, so the flag comes from MixerPanelComponent::syncFocusVisuals, which reads real focus).
    // The selection is the wash in paint(); a strip shows each at most once.
    if (isKeyboardFocusRingShown())
        synth::ui::paintFocusRingAlways(g, getLocalBounds().toFloat(), *this);
}

// Every part's y comes from the panel's shared MixerSectionLayout, resolved against this column's
// height -- never from this column's own content -- so every column's sections, and so every fader,
// sit on the same lines (see MixerSectionLayout::resolve for the order parts give way in a short
// column; the fader keeps kMinFaderHeight).
void MixerColumnComponent::resized() {
    const auto geometry = sectionLayout_->resolve(getHeight());
    const auto inner = getLocalBounds().reduced(MixerSectionLayout::kColumnInset);
    auto top = inner;
    header_.setBounds(top.removeFromTop(MixerSectionLayout::kHeaderHeight));
    layoutSections(geometry, inner);

    auto row = [&inner](int y, int height) { return juce::Rectangle<int>(inner.getX(), y, inner.getWidth(), height); };
    // The knob and its value field are one group centred in the pan row (mixerPanGroupBounds); a row too short for it
    // hides both.
    const auto pan = mixerPanGroupBounds(row(geometry.panTop, geometry.panHeight));
    panSlider_->setBounds(pan.knob);
    panSlider_->setVisible(!pan.isEmpty());
    panValueText_.setBounds(pan.field);
    panValueText_.setVisible(!pan.isEmpty());

    // M, S and the Output chip share the bottom row in thirds, so M sits where Master's M does.
    auto msRow = row(geometry.msTop, MixerSectionLayout::kMsRowHeight);
    const int slot = outputButton_.isVisible() ? msRow.getWidth() / 3 : msRow.getWidth() / 2;
    muteButton_.setBounds(msRow.removeFromLeft(slot).reduced(MixerSectionLayout::kMsButtonInset));
    soloButton_.setBounds(
        (outputButton_.isVisible() ? msRow.removeFromLeft(slot) : msRow).reduced(MixerSectionLayout::kMsButtonInset));
    outputButton_.setBounds(msRow.reduced(MixerSectionLayout::kMsButtonInset));

    // One readout line sits directly above the fader and meter: the fader's level field over the slider (inside
    // fader_, whose bounds start at the line) and the peak field over the meter, exactly its width (Cubase's own
    // "Meter Peak Level" placement).
    auto faderRow = row(geometry.readoutTop, MixerSectionLayout::kMeterReadoutHeight + geometry.faderHeight);
    faderRow.removeFromRight(MixerSectionLayout::kMeterRingClearance);
    auto meterColumn = faderRow.removeFromRight(MixerSectionLayout::kMeterWidth);
    meterReadout_.setBounds(mixerReadoutFieldBounds(meterColumn.removeFromTop(MixerSectionLayout::kMeterReadoutHeight),
                                                    MixerSectionLayout::kMeterWidth));
    meter_.setBounds(meterColumn);
    faderRow.removeFromRight(MixerSectionLayout::kMeterToFaderGap);
    fader_.setBounds(faderRow);
}

// A hidden section swaps its content for the 14 px summary strip, the two cross-fading while the shared layout
// slides the section's height (MixerSectionSwap). The insert and send viewports are hidden once they have faded
// (so their rows are neither clickable nor in the accessibility tree); the EQ thumbnail only gets empty bounds
// and an opacity that follows the height, because its isVisible() means "this column has an EQ".
void MixerColumnComponent::layoutSections(const MixerSectionLayout::Geometry& geometry, juce::Rectangle<int> inner) {
    for (size_t i = 0; i < dividers_.size(); ++i) {
        const auto section = (MixerSection)(int)i;
        const bool hidden = sectionLayout_->isHidden(section);
        const juce::Rectangle<int> area(inner.getX(), geometry.sectionTop[i], inner.getWidth(),
                                        geometry.sectionHeight[i]);
        sectionSwaps_[i]->setHidden(hidden);
        // The strip stays its own 14 px at the section's top while the section is still sliding shut or open.
        collapsed_[i].setBounds(area.withHeight(juce::jmin(area.getHeight(), MixerSectionLayout::kCollapsedHeight)));
        dividers_[i].setBounds(inner.getX(), geometry.dividerTop[i], inner.getWidth(),
                               MixerSectionLayout::kDividerHeight);
        if (section == MixerSection::Eq) {
            layoutEqSection(area, hidden, sectionLayout_->getShownAmount(section));
            continue;
        }
        auto& viewport = section == MixerSection::Inserts ? insertViewport_ : sendViewport_;
        viewport.setBounds(area);
    }
    insertViewport_.setContentHeight(insertList_.getPreferredHeight());
    sendViewport_.setContentHeight(sendList_.getPreferredHeight());
}

// The EQ bypass button beside the response curve: setup, state, layout, the toggle and the motion carried over a
// column rebuild.
void MixerColumnComponent::setUpEqBypass() {
    eqBypassButton_.setComponentID("mixerEqBypass");
    eqBypassButton_.setIcon(synth::theme::Icon::ModuleBypass);
    eqBypassButton_.setClickingTogglesState(false);
    eqBypassButton_.tooltipProvider = [this] {
        return formatShortcutHint(eqBypassButton_.getToggleState() ? "Turn this EQ back on" : "Bypass this EQ",
                                  eqBypassShortcutText ? eqBypassShortcutText() : juce::String("Shift+B"));
    };
    eqBypassButton_.onClick = [this] { toggleEqBypass(); };
    addChildComponent(eqBypassButton_);
    // The curve listens to the module's bypass parameter, so the button follows every route that changes it.
    eqThumbnail_.onBypassedChanged = [this] { refreshEqBypass(); };
}

void MixerColumnComponent::refreshEqBypass() {
    const bool bypassed = eqThumbnail_.isBypassed();
    const auto name = header_.getDisplayName();
    eqBypassButton_.setToggleState(bypassed, juce::dontSendNotification);
    eqBypassButton_.setTitle(name + " EQ bypass, " + (bypassed ? "on" : "off"));
    eqThumbnail_.setTitle(name + " EQ curve" + (bypassed ? ", bypassed" : ""));
}

void MixerColumnComponent::layoutEqSection(juce::Rectangle<int> area, bool hidden, float open) {
    const bool collapsed = hidden && open <= 0.0f;
    // A part gap above and below keeps the curve off the two dividers around its section.
    auto row = collapsed
                   ? area.withHeight(0)
                   : area.withTrimmedTop(MixerSectionLayout::kPartGap).withTrimmedBottom(MixerSectionLayout::kPartGap);
    const auto toggleColumn = row.removeFromRight(mixer_columns::kToggleColumnWidth);
    eqThumbnail_.setAlpha(open);
    eqThumbnail_.setBounds(row);
    eqBypassButton_.setAlpha(open);
    eqBypassButton_.setBounds(toggleColumn
                                  .withSizeKeepingCentre(mixer_columns::kToggleColumnWidth,
                                                         juce::jmin(mixer_columns::kToggleColumnWidth, row.getHeight()))
                                  .reduced(1));
    eqBypassButton_.setVisible(eqNodeUuid_.isNotEmpty() && !collapsed);
    // No EQ on this track: the row says so, in the collapsed strip's muted style, rather than staying blank.
    eqEmptyNote_.setAlpha(open);
    eqEmptyNote_.setBounds(row);
    refreshEqEmptyNote();
}

// The note stands in for the curve while there is no EQ on this track or its curve is flat (a flat curve
// draws nothing); layoutEqSection() gives it the row's bounds, empty while the section is shut.
void MixerColumnComponent::refreshEqEmptyNote() {
    const bool noActiveEq = eqNodeUuid_.isEmpty() || eqThumbnail_.isCurveFlat();
    eqEmptyNote_.setVisible(noActiveEq && !eqEmptyNote_.getBounds().isEmpty());
}

// The same toggle the EQ's insert row makes, one undo step. The rebuild it triggers may destroy this column, so
// nothing may touch it afterwards.
void MixerColumnComponent::toggleEqBypass() {
    if (graph_ == nullptr || undoManager_ == nullptr || eqNodeUuid_.isEmpty())
        return;
    if (const int row = insertList_.rowOfNode(eqNodeId_); row >= 0) {
        insertList_.toggleBypassForRow(row);
        return;
    }
    // The EQ sits in a folded split, so it has no insert row to ask: the same bracket around the same call.
    auto* node = graph_->getNodeForId(eqNodeId_);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    if (module == nullptr)
        return;
    undoManager_->captureBeforeState(*graph_);
    module->setBypassed(!module->isBypassed());
    undoManager_->pushSnapshotFromCapture(*graph_);
    if (onMutated)
        onMutated();
}

// A rebuild replaces the button and the curve, which would draw the new state at once: both start from what the old
// column showed and ease from there.
void MixerColumnComponent::playEqBypassMotion(const juce::String& previousUuid, float previousDim) {
    if (previousUuid.isEmpty() || previousUuid != eqNodeUuid_)
        return;
    const bool was = previousDim > 0.5f;
    const bool now = eqThumbnail_.isBypassed();
    if (was == now)
        return;
    eqThumbnail_.glideDimFrom(previousDim);
    eqBypassButton_.setToggleState(was, juce::dontSendNotification);
    ButtonStateEase::update(eqBypassButton_, false, false); // seeds the ease on the old state
    eqBypassButton_.setToggleState(now, juce::dontSendNotification);
    eqBypassButton_.repaint();
}

// The old column's rows (and, for a removal, the picture of the section they were drawn in) for the column that
// replaces it; the replacement's lists are new objects, so the rows themselves cannot carry the motion over.
MixerRowsMotion::Snapshot MixerColumnComponent::captureRowSnapshot(const synth::MixerColumn& next) {
    std::vector<juce::String> insertKeys, sendKeys;
    for (const auto& entry : next.inserts)
        insertKeys.push_back(MixerRowsMotion::insertKey(entry));
    for (const auto& entry : next.dangling)
        insertKeys.push_back(MixerRowsMotion::danglingKey(entry));
    for (const auto& entry : next.sends)
        sendKeys.push_back(MixerRowsMotion::sendKey(entry));
    MixerRowsMotion::Snapshot snapshot;
    snapshot.inserts = MixerRowsMotion::capture(*this, insertViewport_, insertList_.motionRows(), insertKeys);
    snapshot.sends = MixerRowsMotion::capture(*this, sendViewport_, sendList_.motionRows(), sendKeys);
    snapshot.insertLooks = insertList_.drawnRowLooks();
    snapshot.sendLooks = sendList_.drawnRowLooks();
    snapshot.name = header_.getDisplayName();
    snapshot.sourcesBadge = header_.getSources().isNotEmpty();
    snapshot.receivesCount = header_.getReceivesCount();
    snapshot.linked = header_.isLinkChipShown();
    snapshot.eqUuid = eqNodeUuid_;
    snapshot.eqDim = eqThumbnail_.getDimAmount();
    return snapshot;
}

void MixerColumnComponent::playRowMotion(const MixerRowsMotion::Snapshot& before, bool restored,
                                         const MixerRowArrivals& arrivals, bool rowsMoved) {
    playEqBypassMotion(before.eqUuid, before.eqDim);
    const auto background = synth::theme::themeOf(*this).colors.surface;
    const auto insertsAfter = MixerRowsMotion::rowsIn(insertViewport_, insertList_.motionRows());
    const bool played = rowsMotion_.play(MixerRowsMotion::List::Inserts, before.inserts, insertsAfter, background,
                                         arrivals.inserts.newKeys());
    // A module that only joined or left the chain keeps its row: it slides and dims (or brightens) in place.
    const auto flips = played || insertsAfter.rows.empty() ? std::vector<ExitEnterListRow>{}
                                                           : MixerRowsMotion::kindFlips(before.inserts, insertsAfter);
    if (!played && !insertsAfter.rows.empty())
        insertList_.startKindFlip(flips);
    const bool sendsPlayed = rowsMotion_.play(MixerRowsMotion::List::Sends, before.sends,
                                              MixerRowsMotion::rowsIn(sendViewport_, sendList_.motionRows()),
                                              background, arrivals.sends.newKeys());
    // A row a forward edit dimmed or brightened (a bypass) eases its dim too, unless the flip above already does.
    // An undo or redo glides everything the forward edit animated: rows that moved, dimmed or brightened, or got
    // another name ease from how they were drawn, and a renamed strip cross-fades its name.
    // So does a one-step move: the rows that moved and the row they passed glide from where they were.
    const bool dimOnly = !restored && !rowsMoved;
    if (!played && (!dimOnly || flips.empty()))
        insertList_.startLookGlide(before.insertLooks, dimOnly);
    if (!sendsPlayed)
        sendList_.startLookGlide(before.sendLooks, dimOnly);
    header_.fadeBadgesFrom(before.sourcesBadge, before.receivesCount, before.linked);
    if (!restored)
        return;
    header_.forceNameGlideForTest(MixerRowsMotion::lookGlideForced());
    header_.glideNameFrom(before.name);
}

MixerScrollCarry MixerColumnComponent::captureScroll() const {
    // The keyboard follows a bypass pressed with it; after a mouse click the button lets go, as the rows' own do.
    return {insertViewport_.getViewPositionY(), sendViewport_.getViewPositionY(),
            eqBypassButton_.hasKeyboardFocus(false) && !eqBypassButton_.isOver(), trackSelected_};
}

// A rebuilt column starts both lists at the top; an edit must not move what the user scrolled to. A list that got
// shorter clamps to its new end.
void MixerColumnComponent::restoreScroll(const MixerScrollCarry& carry) {
    insertViewport_.scrollToY(carry.inserts);
    sendViewport_.scrollToY(carry.sends);
    if (carry.selected && trackSelected_)
        trackWash_.snapTo(true);
    if (carry.eqBypassFocused && eqBypassButton_.isShowing())
        eqBypassButton_.grabKeyboardFocus();
}

void MixerColumnComponent::setSectionLayout(MixerSectionLayout& layout) {
    sectionLayout_ = &layout;
    for (size_t i = 0; i < dividers_.size(); ++i) {
        dividers_[i].setLayout(sectionLayout_, (MixerSection)(int)i);
        collapsed_[i].setLayout(sectionLayout_, (MixerSection)(int)i);
    }
    resized();
}

void MixerColumnComponent::repaintSectionDividers() {
    for (auto& divider : dividers_)
        divider.repaint();
}

MixerSectionViewport& MixerColumnComponent::getSectionViewportForTest(MixerSection section) noexcept {
    return section == MixerSection::Sends ? sendViewport_ : insertViewport_;
}

void MixerColumnComponent::refreshCollapsedSummaries(int insertCount, int sendCount, bool hasEq) {
    collapsed_[(size_t)MixerSection::Inserts].setSummary(mixerSectionCountSummary(insertCount, "insert", "inserts"));
    collapsed_[(size_t)MixerSection::Sends].setSummary(mixerSectionCountSummary(sendCount, "send", "sends"));
    collapsed_[(size_t)MixerSection::Eq].setSummary(hasEq ? "EQ" : "No EQ");
}

void MixerColumnComponent::mouseUp(const juce::MouseEvent&) {
    // See MixerColumnHeader::mouseUp's comment on why this isn't gated on mouseWasClicked().
    if (onColumnClicked)
        onColumnClicked();
}

// The "a plugin on this channel was switched off after a crash" badge in the header, the twin of the track
// header's: the column asks the graph only when HostedPluginModule::switchedOffRevision() moved (one atomic read per
// column on the existing 10 Hz tick). Runtime only, never saved.
void MixerColumnComponent::refreshSwitchedOffPlugins(bool force, bool snap) {
    auto& badge = header_.getPluginOffBadge();
    if (graph_ == nullptr) // unbound ahead of a graph-replacing change: the rebuild asks again
        return;
    const auto revision = synth::HostedPluginModule::switchedOffRevision();
    if (!force && badge.seenRevision == revision)
        return;
    badge.seenRevision = revision;
    const auto plugins = synth::switchedOffPluginsFeeding(*graph_, nodeId_);
    pluginOffUuid_ = plugins.empty() ? juce::String() : plugins.front().nodeUuid;
    header_.setPluginsOff(synth::titlesOf(plugins), snap);
}

// ---- Channel link (docs/mixer/channel-link.md): finding the strips linked with this one, and making Mute and Solo
// follow. The faders follow inside MixerFader (a gesture's peers). ----

std::vector<juce::AudioProcessorGraph::Node*> MixerColumnComponent::linkedPeerNodes() {
    std::vector<juce::AudioProcessorGraph::Node*> out;
    if (!linkGroupProvider || graph_ == nullptr)
        return out;
    for (const auto& uuid : linkGroupProvider()) {
        if (uuid == uuid_)
            continue;
        auto* node = uuidLookup_.find(*graph_, uuid);
        if (node != nullptr && dynamic_cast<ChannelStripModule*>(node->getProcessor()) != nullptr)
            out.push_back(node);
    }
    return out;
}

std::vector<juce::AudioParameterFloat*> MixerColumnComponent::linkedPeerGains() {
    std::vector<juce::AudioParameterFloat*> out;
    for (auto* node : linkedPeerNodes())
        for (auto* param : node->getProcessor()->getParameters())
            if (auto* gain = dynamic_cast<juce::AudioParameterFloat*>(param);
                gain != nullptr && gain->paramID == "gain")
                out.push_back(gain);
    return out;
}

// Mute and Solo set the linked strips to the state this one just took (never flip each: strips that were already
// apart end up together). The caller holds the undo bracket, so the whole press is one step.
void MixerColumnComponent::setLinkedMuted(bool muted) {
    for (auto* node : linkedPeerNodes())
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            module->setMuted(muted);
}

void MixerColumnComponent::setLinkedSoloed(bool soloed) {
    if (audioEngine_ == nullptr)
        return;
    for (auto* node : linkedPeerNodes())
        audioEngine_->setChannelStripSoloed(node->nodeID, soloed);
}

} // namespace synth::ui
