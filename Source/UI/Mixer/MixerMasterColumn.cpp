// Concern: MixerMasterColumn's param binding and layout. The right-click MIDI
// Learn on the fader lives here too (not a separate MixerMasterColumnMidiLearn.cpp unit): Master
// has exactly one learnable control, so the whole feature is a handful of lines -- see
// MixerColumnMidiLearn.cpp's own file comment for the design this mirrors.
#include "MixerMasterColumn.h"
#include "MixerColumnComponent.h"
#include "MixerLoudnessReadouts.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Theme/CardDepth.h"
#include "UI/Theme/ControlEdge.h"

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/MasterLoudness.h"
#include "Mixer/PeakMeterLatch.h"
#include "Modules/MasterModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {
juce::AudioParameterFloat* findFloatParam(juce::AudioProcessor& processor, const juce::String& paramId) {
    for (auto* param : processor.getParameters())
        if (auto* floatParam = dynamic_cast<juce::AudioParameterFloat*>(param);
            floatParam != nullptr && floatParam->paramID == paramId)
            return floatParam;
    return nullptr;
}
} // namespace

void MixerMasterColumn::setHeaderContextMenu(std::function<void(const juce::MouseEvent&)> callback) {
    header_.onContextMenu = std::move(callback);
}

MixerMasterColumn::~MixerMasterColumn() = default;

MixerMasterColumn::MixerMasterColumn()
    : loudness_(std::make_unique<MixerLoudnessReadouts>()) {
    // Without this, Master's own group AccessibilityHandler (the default, unspecified-role
    // one Component provides) reads an empty title -- MixerDirectColumn's ctor sets the same "own
    // component" title for the identical reason (that class's own comment on setTitle("Direct")).
    setTitle("Master");
    addAndMakeVisible(header_);
    header_.setDisplayName("Master");
    header_.setKindMark(MixerColumnHeader::KindMark::Master);
    header_.setRenameEnabled(false); // Master is a MasterModule, not a ChannelStripModule -- no strip name field
    insertViewport_.setList(insertList_);
    addAndMakeVisible(insertViewport_);
    for (size_t i = 0; i < dividers_.size(); ++i)
        addAndMakeVisible(dividers_[i]);
    addChildComponent(insertsCollapsed_);
    ownSectionLayout_.onGeometryChanged = [this] { resized(); };
    ownSectionLayout_.onAppearanceChanged = [this] { repaintSectionDividers(); };
    setSectionLayout(ownSectionLayout_);
    header_.onEditOnCanvasClicked = [this] {
        if (onEditOnCanvas)
            onEditOnCanvas(editOnCanvasTarget_);
    };
    insertList_.onFocusModule = [this](const juce::String& uuid) {
        if (onFocusModule)
            onFocusModule(uuid);
    };
    insertList_.onModuleAdded = [this](juce::AudioProcessorGraph::NodeID node) {
        if (onRowAdded)
            onRowAdded(MixerRowKind::Insert, (int)node.uid);
    };
    insertList_.onMutated = [this] {
        if (onMutated)
            onMutated();
    };
    insertList_.onPreferredHeightChanged = [this] {
        insertViewport_.setContentHeight(insertList_.getPreferredHeight());
    };
    addAndMakeVisible(fader_);
    fader_.setChannelName("Master");
    addAndMakeVisible(meter_);
    meter_.setTitle("Master meter");
    meter_.setTooltip("Master output level meter");
    meterReadout_.setTestModeId("masterMeterReadout");
    meterReadout_.setTitle("Master peak");
    meterReadout_.setFieldTestId("Master peak field");
    fader_.setLevelFieldId("Master level field");
    addAndMakeVisible(meterReadout_);
    meterReadout_.onResetAllRequested = [this] {
        if (onResetAllMetersRequested)
            onResetAllMetersRequested();
    };
    addAndMakeVisible(*loudness_);
    loudness_->onResetWholeSong = [this] { resetWholeSongLoudness(); };
    loudness_->onResetAllRequested = [this] {
        if (onResetAllMetersRequested)
            onResetAllMetersRequested();
    };
    addAndMakeVisible(muteButton_);
    muteButton_.setClickingTogglesState(false);
    // MixerPanelComponent is the single focusable leaf -- see
    // MixerColumnComponent.cpp's ctor comment for why every child control does this.
    muteButton_.setWantsKeyboardFocus(false);
    // The mixer has no other project-settings surface, so the project's pan law lives here
    // -- see the class comment and docs/mixer/mixer.md#pan-law.
    addAndMakeVisible(panLawButton_);
    panLawButton_.setClickingTogglesState(false);
    panLawButton_.setWantsKeyboardFocus(false);
    panLawButton_.setTriggeredByPopupMenuClicks(true);
    panLawButton_.onClick = [this] { showPanLawMenu(); };
    // Added once here (the fader is a persistent member, never recreated) rather than per
    // setNodeId() -- mirrors MixerColumnComponent's own "register the listener once, rebuild the
    // param binding on every rebind" split.
    fader_.getSlider().addMouseListener(this, false);
}

void MixerMasterColumn::configure(juce::AudioProcessorGraph& graph, AppUndoManager& undoManager,
                                  synth::MacroSet& macros, GraphEditor& graphEditor, AudioEngine& audioEngine,
                                  synth::MeterReader meterReader) {
    graph_ = &graph;
    undoManager_ = &undoManager;
    graphEditor_ = &graphEditor;
    audioEngine_ = &audioEngine;
    meterReader_ = meterReader;
    insertList_.configure(graph, undoManager, macros, graphEditor);
    refreshPanLawButton();
}

// This column outlives its edits, so the rows it showed are still here to be compared with the ones it shows next.
// A rebuild that leaves the inserts as they were neither restarts nor cuts short a motion already playing.
void MixerMasterColumn::setInsertEntries(const synth::MixerColumn& column) {
    const bool changed = column.inserts != shownInserts_;
    const bool canAnimate = changed && (isShowing() || rowMotionForced_);
    std::vector<juce::String> nextKeys;
    for (const auto& entry : column.inserts)
        nextKeys.push_back(MixerRowsMotion::insertKey(entry));
    MixerRowsMotion::Part rowsBefore;
    if (canAnimate)
        rowsBefore = MixerRowsMotion::capture(*this, insertViewport_, insertList_.motionRows(), nextKeys);
    // An undo or redo glides what the forward edit animated, and a forward edit glides a row that dimmed or brightened:
    // the drawn looks of the rows it keeps.
    std::vector<MixerRowLook> looksBefore;
    if (changed)
        looksBefore = insertList_.drawnRowLooks();
    if (changed)
        rowsMotion_.finishNow();
    shownInserts_ = column.inserts;
    insertList_.setEntries(column.inserts, column.insertChainIsLinear, column.sourceNodeId, column.chainEndNodeId);
    bool played = false;
    if (canAnimate) {
        insertViewport_.setContentHeight(insertList_.getPreferredHeight());
        played = rowsMotion_.play(MixerRowsMotion::List::Inserts, rowsBefore,
                                  MixerRowsMotion::rowsIn(insertViewport_, insertList_.motionRows()),
                                  synth::theme::themeOf(*this).colors.surfaceHi, addedInsertRows_);
    }
    if (changed && !played)
        insertList_.startLookGlide(looksBefore, !restoreRebuild_);
}

void MixerMasterColumn::setColumn(const synth::MixerColumn& column) {
    setNodeId(column.nodeId);
    // Master's chain hangs off Master's own output (column.sourceNodeId == column.nodeId) and feeds the Rec Tap /
    // Audio Output (column.chainEndNodeId) -- see MixerModelInserts.cpp's buildMasterInsertsForColumn.
    editOnCanvasTarget_ = column.editOnCanvasTargetUuid.isNotEmpty() ? column.editOnCanvasTargetUuid : column.uuid;
    setInsertEntries(column);
    const bool hasInserts = !column.inserts.empty();
    insertsCollapsed_.setSummary(
        mixerSectionCountSummary(synth::countInsertModules(column.inserts), "insert", "inserts"));
    if (hasInserts != hasInserts_) {
        hasInserts_ = hasInserts;
        // Both sources are consume-on-read latches that keep the loudest peak since their last read, and only the
        // active one is ever read -- so the one we just switched TO holds everything since the last time it was
        // active, which would flash as a bogus clip. Read it once and drop the value.
        for (int leg = 0; leg < 2; ++leg)
            takeMeterPeak(leg);
    }
    // A rebuild is the ONE thing every path that changes the engine's pan law directly --
    // New Patch's factory-default Compensated write (MainComponent::clearTimelineForNewPatch's
    // caller), Load, undo/redo -- reaches unconditionally, so re-reading it here is what keeps this
    // label from going stale indefinitely rather than only on the next menu pick. Without this, a fresh mirror open()
    // (which DOES call refreshPanLawButton() from configure()) could show the CORRECT current law while an already-open
    // dock, rebuilt since its own last configure()/menu-pick, still showed a stale one.
    refreshPanLawButton();
    resized();
}

float MixerMasterColumn::takeMeterPeak(int leg) {
    // With inserts the meter shows what LEAVES the chain, like every DAW's master meter; with none it is
    // MasterModule's own pre-insert latch (see docs/mixer/meters.md).
    if (hasInserts_ && outputPeakProvider)
        return outputPeakProvider(leg);
    if (graph_ == nullptr)
        return 0.0f;
    auto* node = graph_->getNodeForId(nodeId_);
    if (auto* master = dynamic_cast<MasterModule*>(node != nullptr ? node->getProcessor() : nullptr))
        return master->takeMeterPeak(meterReader_, leg);
    return 0.0f;
}

void MixerMasterColumn::setNodeId(juce::AudioProcessorGraph::NodeID nodeId) {
    nodeId_ = nodeId;
    fader_.unbind();
    midiLearnableFaderParam_ = nullptr;
    if (graph_ == nullptr || undoManager_ == nullptr)
        return;
    auto* node = graph_->getNodeForId(nodeId_);
    auto* processor = node != nullptr ? node->getProcessor() : nullptr;
    if (processor == nullptr)
        return;
    if (auto* gainParam = findFloatParam(*processor, "gain")) {
        fader_.setRestoreGlideKey(synth::ui::restoreGlideKey(*processor, *gainParam));
        fader_.bind(*graph_, *undoManager_, *gainParam);
        midiLearnableFaderParam_ = gainParam;
    }

    muteButton_.onClick = [this] { toggleMuted(); };
    refreshMuteAccessibility();
}

void MixerMasterColumn::refreshMuteAccessibility() {
    auto* n = graph_ != nullptr ? graph_->getNodeForId(nodeId_) : nullptr;
    auto* m = n != nullptr ? dynamic_cast<ModuleBase*>(n->getProcessor()) : nullptr;
    const bool muted = m != nullptr && m->isMuted();
    muteButton_.setToggleState(muted, juce::dontSendNotification);
    muteButton_.setTitle(juce::String("Master mute, ") + (muted ? "on" : "off"));
    muteButton_.setTooltip("Mute the master output");
}

void MixerMasterColumn::toggleMuted() {
    if (graph_ == nullptr || undoManager_ == nullptr)
        return;
    auto* n = graph_->getNodeForId(nodeId_);
    auto* m = n != nullptr ? dynamic_cast<ModuleBase*>(n->getProcessor()) : nullptr;
    if (m == nullptr)
        return;
    undoManager_->captureBeforeState(*graph_);
    m->setMuted(!m->isMuted());
    undoManager_->pushSnapshotFromCapture(*graph_);
    refreshMuteAccessibility();
    repaint();
    if (onLiveStateChanged)
        onLiveStateChanged();
}

// Labels the button by the engine's CURRENT law -- called once from configure(), again after every
// menu pick (setPanLaw(), below), and from refreshLiveVisuals() when a sibling live view (the mixer
// mirror, docs/mixer/panel.md) reports its own pan-law change via onLiveStateChanged. An undo/redo
// of the setting still only reaches this button the next time refreshMeter()'s tick or a rebuild
// calls it -- see MixerPanLawAction in AppUndoManagerDeltaSteps.cpp, which has no restore-notification hook
// at all (see docs/mixer/mixer.md#pan-law).
void MixerMasterColumn::refreshPanLawButton() {
    if (audioEngine_ == nullptr)
        return;
    const bool compensated = audioEngine_->getMixerPanLaw() == synth::MixerPanLaw::Compensated;
    panLawButton_.setButtonText(compensated ? "Pan: Comp." : "Pan: Bal.");
    panLawButton_.setTitle(juce::String("Mixer pan law (this project): ") + (compensated ? "Compensated" : "Balance"));
    panLawButton_.setTooltip("Pan law for this project: click to choose Balance or Compensated");
}

void MixerMasterColumn::showPanLawMenu() {
    if (audioEngine_ == nullptr || undoManager_ == nullptr)
        return;
    const auto current = audioEngine_->getMixerPanLaw();

    juce::PopupMenu menu;
    menu.addItem(-1, "Mixer pan law (this project)", false, false); // disabled title row
    juce::Component::SafePointer<MixerMasterColumn> safeThis(this);
    // Per-item callbacks, same idiom as appendMidiLearnMenuItems -- the menu drives the pick, not a
    // showMenuAsync completion id, so the test seam below can drive an item's own callback directly
    // with no real async popup loop.
    menu.addItem("Balance (legacy)", true, current == synth::MixerPanLaw::Balance, [safeThis] {
        if (safeThis != nullptr)
            safeThis->setPanLaw(synth::MixerPanLaw::Balance);
    });
    menu.addItem("Compensated (constant-power, +3 dB at the extremes)", true,
                 current == synth::MixerPanLaw::Compensated, [safeThis] {
                     if (safeThis != nullptr)
                         safeThis->setPanLaw(synth::MixerPanLaw::Compensated);
                 });

    showPanLawMenuHook_(menu);
}

void MixerMasterColumn::setPanLaw(synth::MixerPanLaw law) {
    if (audioEngine_ == nullptr || undoManager_ == nullptr)
        return;
    const auto before = audioEngine_->getMixerPanLaw();
    if (before == law)
        return;
    audioEngine_->setMixerPanLaw(law);
    // recordMixerPanLawChange is what actually dirties the document (the edit serial is the
    // project's one dirty-state funnel, docs/architecture/project-bundle.md#dirty-state-and-the-unsaved-changes-guard)
    // and makes the change undoable, same as every other mixer control.
    undoManager_->recordMixerPanLawChange([this](synth::MixerPanLaw l) { audioEngine_->setMixerPanLaw(l); }, before,
                                          law);
    refreshPanLawButton();
    if (onLiveStateChanged)
        onLiveStateChanged();
}

// The cheap per-strip refresh a sibling live view's onLiveStateChanged drives this instance
// with -- mute + pan-law only, no rebuild; see MixerPanelComponent::refreshLiveMixerVisuals().
void MixerMasterColumn::refreshLiveVisuals() {
    refreshMuteAccessibility();
    refreshPanLawButton();
}

bool MixerMasterColumn::isKeyboardFocusRingShown() const { return keyboardFocused_ && focusMarksShown(); }

void MixerMasterColumn::setKeyboardFocused(bool focused) {
    if (keyboardFocused_ == focused)
        return;
    keyboardFocused_ = focused;
    repaint();
}

void MixerMasterColumn::unbindFromGraph() {
    fader_.unbind();
    fader_.setMidiMappingLabel({});
    // Same use-after-free-on-undo hazard as fader_.unbind() above -- see MidiLearnMenu.h.
    midiLearnableFaderParam_ = nullptr;
    muteButton_.onClick = nullptr;
    meter_.peakProvider = nullptr;
}

void MixerMasterColumn::refreshMeter(float elapsedSeconds) {
    meter_.peakProvider = [this](int leg) { return takeMeterPeak(leg); };
    meter_.refresh(elapsedSeconds);
    meterReadout_.updatePeak(std::max(meter_.getDisplayedDbForTest(0), meter_.getDisplayedDbForTest(1)));
    if (audioEngine_ != nullptr)
        loudness_->update(audioEngine_->getMasterLoudness().read(), elapsedSeconds);
    refreshMidiLearnBadges();
    refreshAutomatedMarkers();
    // Same tick also keeps the armed breathing outline animating -- see
    // repaintArmedMidiLearnOutline()'s own comment.
    repaintArmedMidiLearnOutline();
}

// The engine's number, not this column's: every open mixer view shows the reset.
bool MixerMasterColumn::resetWholeSongLoudness() {
    if (audioEngine_ == nullptr)
        return false;
    audioEngine_->getMasterLoudness().requestIntegratedReset();
    loudness_->update(audioEngine_->getMasterLoudness().read(), 0.0f);
    return true;
}

// ============================================================================
// MIDI Learn
// ============================================================================

void MixerMasterColumn::mouseDown(const juce::MouseEvent& e) {
    if (e.eventComponent != &fader_.getSlider() || !e.mods.isPopupMenu())
        return;
    if (midiLearnableFaderParam_ == nullptr || graphEditor_ == nullptr || !graphEditor_->onMidiLearnRequested)
        return;

    juce::String label;
    if (graphEditor_->onQueryMidiMappingsForNode) {
        const auto mappings = graphEditor_->onQueryMidiMappingsForNode(nodeId_);
        const auto found = mappings.find(midiLearnableFaderParam_->paramID);
        if (found != mappings.end())
            label = found->second;
    }

    juce::Component::SafePointer<MixerMasterColumn> safeThis(this);
    const juce::String paramId = midiLearnableFaderParam_->paramID;
    GraphEditor* graphEditor = graphEditor_;

    synth::ui::midilearn::MenuContent content;
    content.targetName = midiLearnableFaderParam_->getName(100);
    content.mappingLabel = label;
    content.learn = [safeThis, graphEditor, paramId] {
        if (safeThis != nullptr && graphEditor->onMidiLearnRequested)
            graphEditor->onMidiLearnRequested(safeThis->nodeId_, paramId);
    };
    content.forget = [safeThis, graphEditor, paramId] {
        if (safeThis != nullptr && graphEditor->onMidiForgetRequested)
            graphEditor->onMidiForgetRequested(safeThis->nodeId_, paramId);
    };
    if (graphEditor_->onEditMidiAssignmentRequested) {
        content.editAssignment = [safeThis, graphEditor, paramId] {
            if (safeThis != nullptr && graphEditor->onEditMidiAssignmentRequested)
                graphEditor->onEditMidiAssignmentRequested(safeThis->nodeId_, paramId);
        };
    }

    juce::PopupMenu menu;
    synth::ui::midilearn::appendMidiLearnMenuItems(menu, content);
    synth::ui::asksynthy::appendControlItem(menu, content.targetName, "Master",
                                            "strip:" + juce::String(nodeId_.uid) + ":" + paramId);
    if (menu.getNumItems() == 0)
        return;
    showContextMenuHook_(menu);
}

synth::ui::asksynthy::ControlRef MixerMasterColumn::controlOwner() const {
    synth::ui::asksynthy::ControlRef ref;
    ref.owner = synth::ui::asksynthy::ControlRef::Owner::strip;
    ref.canvas = graphEditor_;
    ref.node = nodeId_.uid;
    ref.ownerName = "Master";
    return ref;
}

std::optional<synth::ui::asksynthy::ControlRef> MixerMasterColumn::controlAt(const juce::Component& within) const {
    if (midiLearnableFaderParam_ == nullptr || (&within != &fader_.getSlider() && !fader_.isParentOf(&within)))
        return std::nullopt;
    auto ref = controlOwner();
    ref.control = midiLearnableFaderParam_->paramID;
    ref.name = midiLearnableFaderParam_->getName(100);
    return ref;
}

std::optional<asksynthy::Holder> asksynthy::stripHolder(const juce::Component& component,
                                                        const juce::Component& within) {
    if (const auto* column = dynamic_cast<const MixerColumnComponent*>(&component))
        return Holder{column->controlOwner(), column->controlAt(within)};
    if (const auto* master = dynamic_cast<const MixerMasterColumn*>(&component))
        return Holder{master->controlOwner(), master->controlAt(within)};
    return std::nullopt;
}

juce::RangedAudioParameter* MixerMasterColumn::findMidiLearnableParamForTest(const juce::Component* component) const {
    return component == &fader_.getSlider() ? midiLearnableFaderParam_ : nullptr;
}

void MixerMasterColumn::collectPickCandidates(std::vector<PickCandidate>& out) const {
    if (midiLearnableFaderParam_ != nullptr)
        out.push_back({static_cast<juce::Component*>(const_cast<juce::Slider*>(&fader_.getSlider())),
                       synth::midi::PickTarget::parameter(nodeId_, midiLearnableFaderParam_->paramID)});
}

bool MixerMasterColumn::isMidiLearnBadgeMappedForTest(const juce::Component* component) const {
    return component == &fader_.getSlider() && midiLearnBadgeMapped_;
}

void MixerMasterColumn::setMidiLearnArmedParam(const juce::String& paramId) {
    if (midiLearnArmedParamId_ == paramId)
        return;
    midiLearnArmedParamId_ = paramId;
    midiLearnArmedSinceMs_ = juce::Time::getMillisecondCounterHiRes();
    repaint(fader_.getSlider().getBounds().expanded(2));
}

void MixerMasterColumn::refreshMidiLearnBadges() {
    if (graphEditor_ == nullptr || !graphEditor_->onQueryMidiMappingsForNode || midiLearnableFaderParam_ == nullptr)
        return;
    const auto mappings = graphEditor_->onQueryMidiMappingsForNode(nodeId_);
    const auto found = mappings.find(midiLearnableFaderParam_->paramID);
    const bool mapped = found != mappings.end();
    fader_.setMidiMappingLabel(mapped ? found->second : juce::String()); // the fader's tooltip names the assignment
    if (mapped == midiLearnBadgeMapped_)
        return;
    midiLearnBadgeMapped_ = mapped;
    repaint();
}

// Called from refreshMeter()'s existing 10 Hz tick -- see
// MixerColumnComponent::repaintArmedMidiLearnOutline's own comment for why this needs to exist at
// all (paintMidiLearnArmedOutline() recomputes alpha from wall time on every paint(), so nothing
// visibly breathes unless something keeps asking for a repaint while armed).
void MixerMasterColumn::repaintArmedMidiLearnOutline() {
    if (midiLearnArmedParamId_.isEmpty() || midiLearnableFaderParam_ == nullptr ||
        midiLearnableFaderParam_->paramID != midiLearnArmedParamId_)
        return;
    repaint(getLocalArea(&fader_.getSlider(), fader_.getSlider().getLocalBounds()).expanded(2));
    ++midiLearnArmedRepaintCount_;
}

void MixerMasterColumn::paintMidiLearnOverlays(juce::Graphics& g) {
    // The slider is nested inside fader_ (a MixerFader, itself a direct child of this
    // column), so its bounds must be walked up TWO levels into this column's own coordinate frame
    // -- getLocalArea(&slider, slider's own local bounds) does that regardless of depth; the
    // pre-fix code passed the slider's PARENT as the source but the slider's own local bounds
    // (0,0,w,h) as the area, mixing two different coordinate frames and landing the badge/outline
    // at this column's own top-left corner instead of on the fader (see MixerColumnMidiLearn.cpp's
    // matching fix for the same mistake).
    const auto bounds = getLocalArea(&fader_.getSlider(), fader_.getSlider().getLocalBounds());

    if (midiLearnBadgeMapped_) {
        const juce::Colour badgeColour = synth::theme::themeOf(*this).colors.midiMapped;
        synth::ui::midilearn::paintMidiMappedBadge(g, bounds, badgeColour);
    }

    if (midiLearnArmedParamId_.isEmpty() || midiLearnableFaderParam_ == nullptr ||
        midiLearnableFaderParam_->paramID != midiLearnArmedParamId_)
        return;
    const juce::Colour armedColour = synth::theme::themeOf(*this).colors.accent;
    synth::ui::midilearn::paintMidiLearnArmedOutline(g, bounds, armedColour, midiLearnArmedSinceMs_);
}

void MixerMasterColumn::paint(juce::Graphics& g) {
    // `surface` like a strip, bus and Direct: the header's lighter `surfaceHi` band then reads as a header.
    const auto bg = synth::theme::themeOf(*this).colors.surface;
    const auto border = synth::theme::controlEdge(synth::theme::themeOf(*this).colors, bg);
    g.setColour(bg);
    g.fillRect(getLocalBounds());
    g.setColour(border);
    g.drawRect(getLocalBounds(), 1);
    synth::theme::paintCardInnerShade(g, getLocalBounds().toFloat(), 0.0f, synth::theme::themeOf(*this)); // Rich only
}

void MixerMasterColumn::paintOverChildren(juce::Graphics& g) {
    paintMidiLearnOverlays(g);
    paintAutomatedMarkers(g);

    if (isKeyboardFocusRingShown()) // the shared ring, as every strip draws it
        synth::ui::paintFocusRingAlways(g, getLocalBounds().toFloat(), *this);
}

// Master lays out against the SAME shared MixerSectionLayout geometry as every strip column, so its
// Inserts row and its fader line up with theirs: the Sends and EQ rows Master has no content for stay
// empty, and the pan row holds its loudness.
void MixerMasterColumn::resized() {
    const auto geometry = sectionLayout_->resolve(getHeight());
    const auto inner = getLocalBounds().reduced(MixerSectionLayout::kColumnInset);
    header_.setBounds(inner.withHeight(MixerSectionLayout::kHeaderHeight));
    auto row = [&inner](int y, int height) { return juce::Rectangle<int>(inner.getX(), y, inner.getWidth(), height); };

    const size_t inserts = (size_t)MixerSection::Inserts;
    const bool insertsHidden = sectionLayout_->isHidden(MixerSection::Inserts);
    const auto insertsArea = row(geometry.sectionTop[inserts], geometry.sectionHeight[inserts]);
    insertsSwap_.setHidden(insertsHidden);
    insertViewport_.setBounds(insertsArea);
    insertViewport_.setContentHeight(insertList_.getPreferredHeight());
    insertsCollapsed_.setBounds(
        insertsArea.withHeight(juce::jmin(insertsArea.getHeight(), MixerSectionLayout::kCollapsedHeight)));
    for (size_t i = 0; i < dividers_.size(); ++i)
        dividers_[i].setBounds(row(geometry.dividerTop[i], MixerSectionLayout::kDividerHeight));

    loudness_->setBounds(row(geometry.panTop, geometry.panHeight));

    // Shares the mute row -- mute on the left, the pan-law control on the right.
    // The two buttons keep the same inset and gap as a strip's mute and solo pair.
    auto bottomRow = row(geometry.msTop, MixerSectionLayout::kMsRowHeight).reduced(MixerSectionLayout::kMsButtonInset);
    const int muteSlot = bottomRow.getWidth() / 3;
    muteButton_.setBounds(bottomRow.removeFromLeft(muteSlot).withTrimmedRight(2 * MixerSectionLayout::kMsButtonInset));
    panLawButton_.setBounds(bottomRow);
    // The same readout line as a strip's: level field over the fader (inside fader_), peak field over the meter.
    auto faderRow = row(geometry.readoutTop, MixerSectionLayout::kMeterReadoutHeight + geometry.faderHeight);
    faderRow.removeFromRight(MixerSectionLayout::kMeterRingClearance);
    auto meterColumn = faderRow.removeFromRight(MixerSectionLayout::kMeterWidth);
    meterReadout_.setBounds(mixerReadoutFieldBounds(meterColumn.removeFromTop(MixerSectionLayout::kMeterReadoutHeight),
                                                    MixerSectionLayout::kMeterWidth));
    meter_.setBounds(meterColumn);
    faderRow.removeFromRight(MixerSectionLayout::kMeterToFaderGap);
    fader_.setBounds(faderRow);
}

void MixerMasterColumn::setSectionLayout(MixerSectionLayout& layout) {
    sectionLayout_ = &layout;
    for (size_t i = 0; i < dividers_.size(); ++i)
        dividers_[i].setLayout(sectionLayout_, (MixerSection)(int)i);
    insertsCollapsed_.setLayout(sectionLayout_, MixerSection::Inserts);
    resized();
}

void MixerMasterColumn::repaintSectionDividers() {
    for (auto& divider : dividers_)
        divider.repaint();
}

} // namespace synth::ui
