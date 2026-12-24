#include "TimelineTrackHeaderComponent.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TrackFolders.h"
#include "TimelineTrackHeaderInternal.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReadingFocusOrder.h"
#include "UI/Layout/RenameKey.h"
#include "UI/Mixer/MixerHeader/PluginOffBadge.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/DeleteTrackKey.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/FolderMuteLook.h"
#include "UI/Timeline/FrozenTrackLook.h"
#include "UI/Timeline/MidiDestinationPicker.h"
#include "UI/Timeline/TrackColour.h"
#include "UI/Timeline/TrackColourPicker.h"
#include "UI/Timeline/TrackFolderAction.h"
#include "UI/Timeline/TrackFreezeButton.h"
#include "UI/Timeline/TrackRoutingMenus.h"
#include "UI/Timeline/TrackTakesButton.h"

namespace synth::ui {

namespace {

// The hardcoded fallback for a bare m/s/r action when no ShortcutManager is installed — same
// idiom as TimelinePanelComponent's own plainKey() (duplicated rather than shared; see
// TimelinePanelComponent::matchesAction's own comment on why this three-line check is copied per
// surface rather than factored out).
juce::KeyPress plainKey(int character) { return juce::KeyPress(character, juce::ModifierKeys::noModifiers, 0); }

const juce::KeyPress kDuplicateKey('d', juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kShowModuleKey('e', juce::ModifierKeys::ctrlModifier, 0);
// Fallback when no ShortcutManager is installed; mirrors ShortcutManagerDefaults (a real Cmd+Ctrl+E on the Mac, where
// Cmd is distinct from Ctrl; Ctrl+Alt+E elsewhere, where Cmd IS Ctrl).
#if JUCE_MAC
const juce::KeyPress kTogglePluginWindowKey('e', juce::ModifierKeys::commandModifier | juce::ModifierKeys::ctrlModifier,
                                            0);
#else
const juce::KeyPress kTogglePluginWindowKey('e', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0);
#endif
const juce::KeyPress kGroupKey('g', juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kUngroupKey('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
const juce::KeyPress kFreezeKey(
    'f', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kIncreaseHeightKey('=', juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kDecreaseHeightKey('-', juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kResetHeightKey('0', juce::ModifierKeys::altModifier, 0);
// Pixel distance a background mouseDrag must cross before it commits to a track-reorder
// drag rather than staying a plain click-to-select — small enough to feel immediate, large enough
// that an ordinary click's jitter never starts one.
constexpr float kRowDragThreshold = 4.0f;
} // namespace

//==============================================================================
// Shows or hides one of the row's controls: a fade on a row that is on screen, a plain change while the row is
// still arriving (a fade then would start a moment after the row, and look like the control came late).
static void setControlShown(synth::ui::FadeVisibility& fade, bool shown, bool arriving) {
    if (!arriving)
        fade.setShown(shown);
    else if (fade.isShown() != shown || fade.isFading())
        fade.snapTo(shown);
}

void detail::layoutPluginOffBadge(PluginOffBadge& badge, juce::Rectangle<int>& row, int gap) {
    const float p = badge.progress();
    const int width = juce::roundToInt(static_cast<float>(PluginOffBadge::kSize) * p);
    badge.setBounds(
        row.removeFromRight(width).withSizeKeepingCentre(width, juce::jmin(PluginOffBadge::kSize, row.getHeight())));
    if (p > 0.0f)
        row.removeFromRight(juce::roundToInt(static_cast<float>(gap) * p));
}

// Re-reads which of the track's plugins are switched off after a crash and fades the badge to match; true when the
// badge appeared or went (its slot in the row opens or closes). `snap`: land at once (the row is still arriving).
static bool syncPluginOffBadge(synth::ui::PluginOffBadge& badge, const synth::ui::TrackChannelLinkSurface* link,
                               synth::TrackId track, bool snap) {
    badge.seenRevision = synth::HostedPluginModule::switchedOffRevision();
    const bool was = badge.isShownLogically();
    if (link != nullptr)
        link->getChannelInfo(track); // re-resolves the strip, so a plugin wired in after the last layout is seen
    badge.setPlugins(link != nullptr ? link->switchedOffPlugins(track) : juce::StringArray(), snap);
    return badge.isShownLogically() != was;
}

TimelineTrackHeaderComponent::~TimelineTrackHeaderComponent() = default;

TimelineTrackHeaderComponent::TimelineTrackHeaderComponent(synth::TimelineDoc& doc, synth::TrackId trackId,
                                                           TrackHeaderHost* host)
    : doc_(doc)
    , trackId_(trackId)
    , host_(host) {
    colourGlide_ = std::make_unique<synth::ui::RestoredColourGlide>(*this);
    setComponentID("timelineTrackHeader");
    // Makes this row a real focus target (Up/Down between rows, M/S/R for the row that holds
    // focus) — same setWantsKeyboardFocus(true) pattern TimelineClipLaneArea/PianoRollComponent
    // already use for the surfaces they own.
    setWantsKeyboardFocus(true);

    addAndMakeVisible(colourSwatch_);
    colourSwatch_.setComponentID("trackColourSwatch");
    colourGlide_->setOnDirty([this](juce::Rectangle<int>) {
        colourSwatch_.colour = getDrawnColour();
        colourSwatch_.repaint();
        repaint();
    });
    colourSwatch_.setTooltip("Click to change this track's colour");
    colourSwatch_.onClick = [this] {
        if (draggingRow_)
            return; // the release of a row drag, not a click
        auto popup = buildColourPicker();
        if (popup == nullptr)
            return; // the track is gone — nothing to pick a colour for
        synth::ui::launchPopover(std::move(popup), colourSwatch_.getScreenBounds(), &colourSwatch_,
                                 {.trigger = &colourSwatch_});
    };

    addAndMakeVisible(nameLabel_);
    nameLabel_.setComponentID("trackNameLabel");
    nameLabel_.setTooltip("Double-click to rename this track");
    // Double-click to rename — a single click must stay free for selecting the track row (the
    // mouseDown()/onSelectRequested; the label forwards its presses to this row).
    nameLabel_.setEditable(false, true, false);
    nameLabel_.onTextChange = [this] {
        const juce::String newName = nameLabel_.getText();
        // docs/mixer/mixer.md#channels-follow-audio-not-tracks (a): a LINKED track renames its channel too, as
        // one undo step. Unlinked (or no host) falls through to the plain track-only edit, unchanged.
        if (auto* link = linkSurface(); link != nullptr && link->renameLinkedTrackAndChannel(trackId_, newName))
            return;
        performEdit([this, newName] { doc_.setTrackName(trackId_, newName); });
    };

    auto setUpToggle = [this](juce::TextButton& button, const char* componentId, const std::function<void()>& onClick) {
        addAndMakeVisible(button);
        button.setComponentID(componentId);
        button.setClickingTogglesState(false); // the doc is the truth; refreshFromDoc sets the state
        button.onClick = onClick;
        // juce::Button opts INTO keyboard focus by default, and a click grabs it — without
        // this, clicking M/S/R would silently move real focus off the row and onto the button,
        // leaving the row's own focusGained/focusLost (and TimelinePanelComponent::focusedTrackIndex_,
        // which they keep in sync) stale. Same fix TimelinePanelComponent's own tool-strip buttons
        // already apply for the identical reason.
        button.setWantsKeyboardFocus(false);
        button.setMouseClickGrabsKeyboardFocus(false);
    };

    setUpToggle(muteButton_, "trackMuteButton", [this] { toggleMuted(); });
    muteButton_.setTooltip("Mute this track");
    setUpToggle(soloButton_, "trackSoloButton", [this] { toggleSoloed(); });
    soloButton_.setTooltip("Solo this track");
    // Arm flips document state only. Arming is not recording: the record button (and the
    // MidiRecorder::startRecording call behind it) lives on the transport bar.
    setUpToggle(armButton_, "trackArmButton", [this] { toggleArmed(); });
    armButton_.setTooltip("Arm this track for recording");
    // Audio tracks only (refreshFromDoc shows it); a track's kind never changes, so it never has to fade.
    addChildComponent(monitorButton_);
    monitorButton_.onClick = [this] { toggleMonitor(); };
    monitorButton_.onPopupMenuRequested = [this] { showContextMenu(); };

    // The automation fold arrow only reports the press: the panel owns the fold state and answers
    // with setAutomationExpanded(). Visibility is set in refreshFromDoc().
    addChildComponent(foldArrow_);
    foldArrow_.onClick = [this] {
        if (onAutomationToggleRequested)
            onAutomationToggleRequested(trackId_);
    };
    foldArrow_.onPopupMenuRequested = [this] { showContextMenu(); };
    initHeightHandle();
    // The chips and the arrow fade as the track gains or loses them; their widths follow the fade so the row slides.
    for (auto* fade : {&foldArrowFade_, &channelChipFade_, &voiceToggleFade_, &drumButtonFade_})
        fade->onFrame = [this] { resized(); };

    // Drum Kit tracks only (refreshFromDoc shows it); it opens the drum machine on the clip under the playhead.
    addChildComponent(drumButton_);
    drumButton_.onClick = [this] {
        if (onDrumMachineRequested)
            onDrumMachineRequested(trackId_);
    };

    // Midi and Audio tracks only (refreshFromDoc shows it): the chip does what Cmd+Opt+F and the menu item do.
    addChildComponent(*(freezeButton_ = std::make_unique<TrackFreezeButton>()));
    freezeButton_->onClick = [this] {
        if (onFreezeRequested)
            onFreezeRequested(trackId_);
    };

    // Ctrl+E's pointer and Tab twin. Its tooltip names the binding, so refreshFromDoc rebuilds it.
    addAndMakeVisible(showModuleButton_);
    showModuleButton_.onClick = [this] {
        if (host_ != nullptr)
            host_->showTrackModule(trackId_);
    };

    // Only visible while a plugin on this track is switched off after a crash; pressing it shows that plugin's card,
    // where its Turn on button is (the same hop as the Show Module button).
    pluginOffBadge_ = std::make_unique<synth::ui::PluginOffBadge>();
    addChildComponent(*pluginOffBadge_);
    pluginOffBadge_->setComponentID("trackPluginOffBadge");
    pluginOffBadge_->onClick = [this] {
        if (host_ != nullptr)
            host_->showTrackModule(trackId_);
    };
    pluginOffBadge_->setOnFade([this] { resized(); });

    addAndMakeVisible(bindingChip_);
    bindingChip_.setComponentID("trackBindingChip");
    bindingChip_.onClick = [this] { handleChipClick(true); };

    // The channel chip. Visibility and text are doc/graph-driven (refreshFromDoc); the click
    // goes straight back to the app, which owns "where is that channel" (it reveals the
    // channel's mixer column).
    addAndMakeVisible(channelChip_);
    channelChip_.onClick = [this] {
        if (auto* link = linkSurface())
            link->revealChannelForTrack(trackId_);
    };

    // The name row reads swatch, fold arrow, name; the arrow is shorter than the label and would sort after it.
    synth::ui::setReadingFocusOrder({&colourSwatch_, &foldArrow_, &nameLabel_});

    // The voice toggle: shown only for a track whose voice graph has something poly-capable (refreshFromDoc).
    addChildComponent(voiceToggle_);
    voiceToggle_.onSwitch = [this](bool poly) {
        if (host_ != nullptr)
            host_->setTrackPoly(trackId_, poly);
    };

    openMidiDestinationsPickerHook_ = [this] { openMidiDestinationsPicker(); };

    refreshFromDoc();
    // The row arrives in one gesture: it is built on the doc change that adds the track, before the track's graph
    // exists, and the refresh that follows once the graph does is part of the same arrival. Until the message loop
    // turns, a control that appears lands at once with its row; after that it fades like on any row on screen.
    juce::MessageManager::callAsync([row = juce::Component::SafePointer<TimelineTrackHeaderComponent>(this)] {
        if (row != nullptr)
            row->arriving_ = false;
    });
}

//==============================================================================
int TimelineTrackHeaderComponent::trackIndex() const {
    const auto& tracks = doc_.getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i)
        if (tracks[(size_t)i].id == trackId_)
            return i;
    return -1;
}

juce::String TimelineTrackHeaderComponent::getKindBadgeTextForTest() const {
    const auto* t = track();
    return t != nullptr ? detail::kindBadgeText(t->kind) : juce::String();
}

int TimelineTrackHeaderComponent::getKindBadgeIconForTest() const {
    const auto* t = track();
    if (t == nullptr)
        return -1;
    auto* lf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf == nullptr || lf->peekIcon(detail::kindBadgeIcon(t->kind)) == nullptr)
        return -1; // no themed LnF, or the asset library isn't linked in — paint() falls back to text
    return (int)detail::kindBadgeIcon(t->kind);
}

void TimelineTrackHeaderComponent::hidePluginOffBadge() {
    if (pluginOffBadge_ != nullptr)
        pluginOffBadge_->setVisible(false);
}

void TimelineTrackHeaderComponent::performEdit(const std::function<void()>& mutation) {
    if (host_ != nullptr)
        host_->performTrackEdit(mutation);
    else
        mutation();
}

void TimelineTrackHeaderComponent::toggleArmed() {
    const auto* t = track();
    if (t == nullptr || t->kind == synth::TrackKind::Folder)
        return; // a folder plays nothing, so there is nothing to arm
    const bool next = !t->armed;
    performEdit([this, next] { doc_.setTrackArmed(trackId_, next); });
}

void TimelineTrackHeaderComponent::toggleMonitor() {
    const auto* t = track();
    if (t == nullptr || t->kind != synth::TrackKind::Audio)
        return;
    const auto next = nextMonitorMode(t->monitorMode);
    performEdit([this, next] { doc_.setTrackMonitorMode(trackId_, next); });
}

std::unique_ptr<synth::ui::ColourPickerPopup> TimelineTrackHeaderComponent::buildColourPicker() {
    juce::ApplicationProperties* props = host_ != nullptr ? host_->getAppProperties() : nullptr;
    juce::Component::SafePointer<TimelineTrackHeaderComponent> safeThis(this);
    synth::ui::TrackColourPickerContext context;
    context.doc = &doc_;
    context.favourites = props != nullptr ? props->getUserSettings() : nullptr;
    context.link = linkSurface();
    context.targets = bulkTargets();
    context.performEdit = [safeThis](const std::function<void()>& mutation) {
        if (auto* self = safeThis.getComponent())
            self->performEdit(mutation);
    };
    context.isAlive = [safeThis] { return safeThis != nullptr; };
    return synth::ui::buildTrackColourPicker(context, trackId_);
}

bool TimelineTrackHeaderComponent::tickChannelMeter() {
    // A plugin turned back on (or switched off by a load) changes the badge with no doc edit, so the tick looks at the
    // module counter and asks the graph only when it moved.
    if (pluginOffBadge_ != nullptr && !isSectionHeader() &&
        pluginOffBadge_->seenRevision != synth::HostedPluginModule::switchedOffRevision() &&
        syncPluginOffBadge(*pluginOffBadge_, linkSurface(), trackId_, false))
        resized();
    if (!channelChip_.isVisible())
        return false;
    auto* link = linkSurface();
    if (link == nullptr)
        return false;
    // The level is read fresh (the strip's meter atomics move every block) through the seam's CHEAP
    // read -- never getChannelInfo(), which re-walks the graph and is a per-click cost, not a
    // per-frame one. The CHIP then decides whether the new level is worth a repaint at all.
    return channelChip_.setMeterLevel(link->getChannelMeterPeak(trackId_));
}

std::unique_ptr<synth::ui::ColourPickerPopup> TimelineTrackHeaderComponent::createColourPickerForTest() {
    return buildColourPicker();
}

std::unique_ptr<synth::ui::MidiDestinationPicker> TimelineTrackHeaderComponent::buildMidiDestinationPicker() {
    juce::Component::SafePointer<TimelineTrackHeaderComponent> safeThis(this);
    return buildTrackMidiDestinationPicker(
        [safeThis]() -> TrackHeaderHost* { return safeThis != nullptr ? safeThis->host_ : nullptr; }, trackId_);
}

std::unique_ptr<synth::ui::MidiDestinationPicker> TimelineTrackHeaderComponent::createMidiDestinationPickerForTest() {
    return buildMidiDestinationPicker();
}

void TimelineTrackHeaderComponent::openMidiDestinationsPicker() {
    auto popup = buildMidiDestinationPicker();
    if (popup == nullptr)
        return; // no host — nothing to build a picker against
    synth::ui::launchPopover(std::move(popup), bindingChip_.getScreenBounds(), &bindingChip_,
                             {.closeOnUndo = true, .trigger = &bindingChip_});
}

//==============================================================================
void TimelineTrackHeaderComponent::refreshFromDoc() {
    ++refreshCount_;
    const auto* t = track();
    if (t == nullptr)
        return;

    nameLabel_.setText(t->name, juce::dontSendNotification);
    refreshHeightHandleText();
    // The row is the keyboard stop (Up/Down walk the rows), so a screen reader names it by its track.
    setTitle(t->name);
    setTooltip("Right-click, Shift+F10 or Return for the track menu; " +
               bindingText("timelineDuplicateFocusedTrack", kDuplicateKey) + " duplicates the track, " +
               bindingText("timelineDeleteFocusedTrack", synth::ui::defaultDeleteTrackKey()) + " deletes it, " +
               bindingText("timelineShowFocusedTrackModule", kShowModuleKey) + " shows its module, " +
               bindingText("timelineToggleFocusedTrackPluginWindow", kTogglePluginWindowKey) +
               " opens or closes a plugin's window");
    showModuleButton_.setTrack(t->name, bindingText("timelineShowFocusedTrackModule", kShowModuleKey));

    // Re-derived from the live graph on every refresh rather than cached across edits --
    // a cable drag elsewhere can form or break this track's link with no doc change at all.
    channelInfo_ = {};
    if (auto* link = linkSurface())
        channelInfo_ = link->getChannelInfo(trackId_);

    if (pluginOffBadge_ != nullptr && !isSectionHeader() &&
        syncPluginOffBadge(*pluginOffBadge_, linkSurface(), trackId_, arriving_))
        resized(); // the badge shares the top row with the name

    // A LINKED track's mute/solo live on its CHANNEL (5.2 (c)), so that is what the buttons show --
    // and what dims the row's colour. An unlinked track reads its own doc flags, exactly as before.
    const bool showMuted = channelInfo_.linked ? channelInfo_.channelMuted : t->muted;
    const bool showSoloed = channelInfo_.linked ? channelInfo_.channelSoloed : t->soloed;
    // Muted by a folder around it: the M is ringed and says so (the mixer strip's M reads the same, FolderMuteLook.h).
    const auto* folder = synth::mutingFolderOf(doc_, *t);
    const bool byFolder = showMuteState(muteButton_, showMuted, folder != nullptr ? folder->name : "");
    muteButton_.setTooltip(byFolder ? mutedByFolderTooltip(folder->name) : juce::String("Mute this track"));
    // The stripe and swatch dim by the one drawn-muted rule. An undo or redo, or a change of that state, eases them
    // from the colour drawn now; a picker preview or another edit lands at once (RestoredColourGlide, DrawnMuted.h).
    const bool drawnMuted = DrawnMuteStates::read(doc_, linkSurface()).trackMuted(trackId_);
    const auto wasColour = resolvedColour_;
    resolvedColour_ = drawnTrackColour(*t, trackIndex(), drawnMuted);
    noteTrackColour(*colourGlide_, 0, wasColour, resolvedColour_, colourGlide_->takeRestore());
    colourSwatch_.colour = getDrawnColour();
    soloButton_.setToggleState(showSoloed, juce::dontSendNotification);
    armButton_.setToggleState(t->armed, juce::dontSendNotification);
    monitorButton_.setVisible(t->kind == synth::TrackKind::Audio);
    monitorButton_.setState(t->monitorMode, t->armed, t->name);
    freezeButton_->setState(t->freeze.active(), t->name, bindingText("timelineFreezeTrack", kFreezeKey));
    freezeButton_->setVisible(t->kind == synth::TrackKind::Midi || t->kind == synth::TrackKind::Audio); // never changes

    if (isFolderHeader()) {
        refreshFolderRow(*t);
        applyThemeDerivedColours();
        resized();
        repaint();
        return;
    }
    // 5.2: every track whose notes/audio play into a channel shows the chip -- linked or not.
    const bool showChannelChip = channelInfo_.hasChannel && t->kind != synth::TrackKind::Automation;
    if (channelChipFade_.isShown() != showChannelChip) {
        setControlShown(channelChipFade_, showChannelChip, arriving_);
        resized(); // the chip shares the bottom row with the binding chip
    }
    if (showChannelChip) {
        channelChip_.setChannelName(channelInfo_.channelName);
        channelChip_.setTooltip(channelInfo_.linked
                                    ? "This track is the only source of the '" + channelInfo_.channelName +
                                          "' channel. Click to find it in the graph."
                                    : "This track plays into the '" + channelInfo_.channelName +
                                          "' channel, shared with other tracks. Click to find it.");
    }

    const auto polyState =
        host_ != nullptr && !isSectionHeader() ? host_->getTrackPolyState(trackId_) : TrackPolyState::none;
    if (polyState != TrackPolyState::none)
        voiceToggle_.setState(polyState, t->name, bindingText("trackHeaderTogglePoly", plainKey('p')));
    if (voiceToggleFade_.isShown() != (polyState != TrackPolyState::none)) {
        setControlShown(voiceToggleFade_, polyState != TrackPolyState::none, arriving_);
        resized(); // the toggle shares the bottom row with the binding chip
    }

    const bool showDrumButton = host_ != nullptr && !isSectionHeader() && host_->isDrumKitTrack(trackId_);
    if (drumButtonFade_.isShown() != showDrumButton) {
        setControlShown(drumButtonFade_, showDrumButton, arriving_);
        resized(); // the button shares the bottom row with the binding chip
    }

    // Every track has the arrow (open, an empty track shows just "+ Add automation..."); the Unassigned
    // section only while it holds lanes.
    setControlShown(foldArrowFade_, !isSectionHeader() || !t->lanes.empty(), arriving_);
    foldArrow_.setState(automationExpanded_, isSectionHeader() ? juce::String("Patch") : t->name, shownLaneCount());

    // The Automation track is the "Patch" section header: it hosts lanes no
    // track plays, so a node binding, a colour, M/S/R and a rename all mean nothing for it.
    if (isSectionHeader()) {
        bindingChipFade_.setShown(false);
        for (juce::Component* hidden :
             {static_cast<juce::Component*>(&colourSwatch_), static_cast<juce::Component*>(&voiceToggle_),
              static_cast<juce::Component*>(&muteButton_), static_cast<juce::Component*>(&soloButton_),
              static_cast<juce::Component*>(&armButton_), static_cast<juce::Component*>(&monitorButton_),
              static_cast<juce::Component*>(&showModuleButton_), static_cast<juce::Component*>(&drumButton_),
              static_cast<juce::Component*>(freezeButton_.get()), static_cast<juce::Component*>(pluginOffBadge_.get())})
            hidden->setVisible(false);
        nameLabel_.setText("Patch", juce::dontSendNotification);
        setTitle("Patch");
        setTooltip("Right-click, Shift+F10 or Return for the menu");
        nameLabel_.setEditable(false, false, false);
        nameLabel_.setTooltip("Automation of modules no track plays");
    } else {
        bindingChipFade_.setShown(true);

        // Chip text/state/tooltip. Three cases, two of them amber. The tooltip is what carries the
        // "this shows a binding, it does not add a module" explanation the button text has no room for.
        if (t->bindingUuid.isEmpty()) {
            bindingChip_.setButtonText("Unbound");
            chipWarning_ = true;
            bindingChip_.setTooltip("This track has no bound node. Click to choose one.");
        } else if (t->orphaned) {
            bindingChip_.setButtonText("Missing");
            chipWarning_ = true;
            bindingChip_.setTooltip("The node this track was bound to is gone. Click to re-bind.");
        } else {
            const juce::String name = host_ != nullptr ? host_->getNodeDisplayName(t->bindingUuid) : juce::String();
            const juce::String displayName = name.isNotEmpty() ? name : juce::String("Track In");
            bindingChip_.setButtonText(displayName);
            chipWarning_ = false;
            bindingChip_.setTooltip("This track plays through the '" + displayName +
                                    "' node in the graph. Click to choose a different node.");
        }
    }

    applyThemeDerivedColours();
    resized(); // the fold arrow and the lane badge come and go with the lanes
    repaint();
}

bool TimelineTrackHeaderComponent::isSectionHeader() const {
    const auto* t = track();
    return t != nullptr && t->kind == synth::TrackKind::Automation;
}

int TimelineTrackHeaderComponent::shownLaneCount() const {
    const auto* t = track();
    return t != nullptr ? std::max(0, (int)t->lanes.size() - hiddenLaneCount_) : 0;
}

void TimelineTrackHeaderComponent::setHiddenLaneCount(int count, int patchVoices) {
    if (hiddenLaneCount_ == count && patchVoiceCount_ == patchVoices)
        return;
    hiddenLaneCount_ = count;
    patchVoiceCount_ = patchVoices;
    refreshFromDoc();
}

void TimelineTrackHeaderComponent::setAutomationExpanded(bool expanded) {
    if (automationExpanded_ == expanded)
        return;
    automationExpanded_ = expanded;
    refreshFromDoc();
}

//==============================================================================
void TimelineTrackHeaderComponent::mouseDown(const juce::MouseEvent& e) {
    // This only ever fires for a right-click that lands on the row's OWN background — a right-click
    // on nameLabel_, the M/S/R toggles or the fold arrow reaches showContextMenu() straight from THEIR OWN
    // mouseDown() instead (ContextMenuForwardingLabel/ContextMenuForwardingButton in the header),
    // since JUCE dispatches a click to whichever component is directly under the cursor and
    // never routes it through here first.
    if (e.mods.isPopupMenu()) {
        showContextMenu();
        return;
    }
    draggingRow_ = false; // a fresh gesture; see mouseDrag's threshold check
    // Reports the press (screen Y) so the panel captures the grab point once; the animator's own
    // 4 px threshold decides whether it ever becomes a drag.
    if (onRowPressed)
        onRowPressed(e.getScreenPosition().y);
    // Click-to-select.
    // grabKeyboardFocus() is what makes a subsequent Up/Down or M/S/R keystroke route here in the
    // real app; onSelectRequested tells the panel directly (see its own comment for why that can't
    // wait on a real focusGained() round trip).
    grabKeyboardFocus();
    if (onSelectRequested)
        onSelectRequested(e.mods);
}

void TimelineTrackHeaderComponent::mouseDrag(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu())
        return;

    if (!draggingRow_) {
        // Small threshold so an ordinary click's few pixels of jitter never starts a drag —
        // see onRowDragStarted's own comment for why this row (rather than the panel) owns the
        // threshold check: it's the one component that actually sees the raw gesture.
        if (e.getDistanceFromDragStart() < kRowDragThreshold)
            return;
        draggingRow_ = true;
        if (onRowDragStarted)
            onRowDragStarted(e.getScreenPosition().y);
    } else if (onRowDragged) {
        onRowDragged(e.getScreenPosition().y);
    }
    // The normal arrow on hover and press; the grab hand only once the press is a real drag.
    followDragCursor(*this, isRowDragging ? isRowDragging() : draggingRow_);
}

void TimelineTrackHeaderComponent::mouseUp(const juce::MouseEvent& e) {
    endDragCursor(*this);
    if (!draggingRow_) { // a plain click that never crossed the threshold — nothing to finish
        if (onRowClickReleased)
            onRowClickReleased();
        return;
    }

    // Every member write happens BEFORE onRowDragEnded — see that callback's own ordering-hazard
    // comment: it can (and normally does) destroy this component before this function returns.
    draggingRow_ = false;
    const int screenY = e.getScreenPosition().y;
    if (onRowDragEnded)
        onRowDragEnded(screenY); // may destroy `this` — nothing may follow this call
}

//==============================================================================
bool TimelineTrackHeaderComponent::matchesAction(const juce::KeyPress& key, const juce::String& actionId,
                                                 const juce::KeyPress& fallback) const {
    if (shortcuts_ == nullptr)
        return key == fallback;
    return ShortcutManager::keyPressMatches(shortcuts_->getBinding(actionId), key);
}

bool TimelineTrackHeaderComponent::keyPressed(const juce::KeyPress& key) {
    // Up/Down move focus to the previous/next row — this component owns neither the sibling list
    // nor the shared scroll state, so it just reports the direction (see onFocusMoveRequested's own
    // comment). Deliberately NOT a ShortcutManager action (arrow-key row navigation isn't rebindable
    // anywhere else in this app either — see ModuleLibraryComponent's row navigation).
    // Shift+Up/Down grows the selection a row at a time; Cmd/Ctrl+Space toggles this row in or out of it.
    const auto mods = key.getModifiers();
    const bool shiftOnly = mods.isShiftDown() && !mods.isCommandDown() && !mods.isAltDown() && !mods.isCtrlDown();
    if (shiftOnly && (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey))) {
        if (onExtendSelectionRequested)
            onExtendSelectionRequested(key.isKeyCode(juce::KeyPress::upKey) ? -1 : 1);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::spaceKey) && mods.isCommandDown() && !mods.isShiftDown()) {
        if (onToggleSelectionRequested)
            onToggleSelectionRequested();
        return true;
    }
    // A Cmd, Ctrl or Alt arrow is another action's chord (Focus Transport Bar is Cmd+Shift+Up), so it bubbles on.
    const bool plainArrow = !mods.isCommandDown() && !mods.isAltDown() && !mods.isCtrlDown();
    if (plainArrow && key.isKeyCode(juce::KeyPress::upKey)) {
        if (onFocusMoveRequested)
            onFocusMoveRequested(-1);
        return true;
    }
    if (plainArrow && key.isKeyCode(juce::KeyPress::downKey)) {
        if (onFocusMoveRequested)
            onFocusMoveRequested(1);
        return true;
    }

    // Return opens the row's menu, the same one a right-click and Shift+F10 open (rename is a double-click on the
    // name).
    if (key.isKeyCode(juce::KeyPress::returnKey) &&
        !key.getModifiers().testFlags(juce::ModifierKeys::allKeyboardModifiers))
        return showContextMenuForKeyboardFocus();

    // With a clip editor open, Tab from any row goes to that editor's grid (the panel decides), so the keyboard can
    // always get back into it.
    if (onTabRequested && matchesAction(key, "focusNextRegion", plainKey(juce::KeyPress::tabKey)) && onTabRequested())
        return true;
    // The "Next Clip" key carries focus from the row into its track's clips, and so does Tab (the region cycle's key):
    // a track with clips is the next Tab stop after its row. A row with no clips lets Tab go on to the next region.
    if (onEnterClipsRequested && (matchesAction(key, "timelineClipNext", plainKey(juce::KeyPress::rightKey)) ||
                                  matchesAction(key, "focusNextRegion", plainKey(juce::KeyPress::tabKey))))
        return onEnterClipsRequested();

    // The Rename key (F2 / Option+R) opens THIS row's inline name editor, the double-click's own gesture; a text editor
    // keeps its own keys, and a row whose name cannot be edited lets the key bubble.
    if (isRenameKeyPress(shortcuts_, key) && !isTextEditorFocused() && nameLabel_.isEditableOnDoubleClick()) {
        nameLabel_.showEditor();
        return true;
    }

    // M/S/R toggle THIS row's track — rebindable, bare-letter defaults matching the J/L/P/F
    // convention. With no ShortcutManager installed (headless embeddings, or a test that never
    // calls setShortcutManager) these fall back to the hardcoded bare letters.
    if (matchesAction(key, "timelineMuteFocusedTrack", plainKey('m'))) {
        toggleMuted();
        return true;
    }
    if (matchesAction(key, "timelineSoloFocusedTrack", plainKey('s'))) {
        toggleSoloed();
        return true;
    }
    if (matchesAction(key, "timelineArmFocusedTrack", plainKey('r'))) {
        toggleArmed();
        return true;
    }
    // I flips an audio track's monitoring like its speaker button; elsewhere the key is left to bubble.
    if (monitorButton_.isVisible() && matchesAction(key, "timelineMonitorFocusedTrack", plainKey('i'))) {
        toggleMonitor();
        return true;
    }
    // P flips this row's Poly voice toggle, the same request as a click on it; a row with no toggle lets P bubble
    // to the panel's loop-selection key.
    if (voiceToggle_.isVisible() && matchesAction(key, "trackHeaderTogglePoly", plainKey('p'))) {
        voiceToggle_.press();
        return true;
    }
    // Cmd+D copies THIS row below itself. Claimed here, ahead of the app-wide Cmd+D (duplicate the
    // selection), because the focused row is what the user is pointing at; the Automation section
    // header has nothing to copy and lets the key bubble.
    if (!isSectionHeader() && !isFolderHeader() && matchesAction(key, "timelineDuplicateFocusedTrack", kDuplicateKey)) {
        if (host_ != nullptr)
            host_->duplicateTrack(trackId_);
        return true;
    }
    if (handleTrackClipboardKey(key))
        return true;
    // Cmd+Opt+F freezes or unfreezes THIS row's track, like its chip; a folder and the section header have none.
    if (freezeButton_->isVisible() && matchesAction(key, "timelineFreezeTrack", kFreezeKey)) {
        if (onFreezeRequested)
            onFreezeRequested(trackId_);
        return true;
    }
    // Ctrl+E shows THIS row's module (the same request as its button); a section header has no module of its own.
    if (!isSectionHeader() && matchesAction(key, "timelineShowFocusedTrackModule", kShowModuleKey)) {
        if (host_ != nullptr)
            host_->showTrackModule(trackId_);
        return true;
    }
    // Ctrl+Cmd+E opens or closes THIS row's plugin window; the host does nothing for a track without a hosted plugin.
    if (!isSectionHeader() && matchesAction(key, "timelineToggleFocusedTrackPluginWindow", kTogglePluginWindowKey)) {
        if (host_ != nullptr)
            host_->toggleTrackPluginWindow(trackId_);
        return true;
    }
    // A folds THIS row's lanes, like the arrow (a row without an arrow still claims the key, so it never
    // falls through to something else).
    if (onHeightStepRequested && !isSectionHeader()) {
        int step = 2; // none
        if (matchesAction(key, "timelineIncreaseTrackHeight", kIncreaseHeightKey))
            step = 1;
        else if (matchesAction(key, "timelineDecreaseTrackHeight", kDecreaseHeightKey))
            step = -1;
        else if (matchesAction(key, "timelineResetTrackHeight", kResetHeightKey))
            step = 0;
        if (step != 2) {
            onHeightStepRequested(trackId_, step);
            return true;
        }
    }
    if (matchesAction(key, "timelineToggleTrackAutomation", plainKey('a'))) {
        if (foldArrowFade_.isShown()) {
            if (onAutomationToggleSelectionRequested)
                onAutomationToggleSelectionRequested(trackId_);
            else if (onAutomationToggleRequested)
                onAutomationToggleRequested(trackId_);
        }
        return true;
    }
    // Backspace or Delete deletes THIS row's track (after the host's question). Only a focused row sees the key, so
    // Backspace and Delete on clips and the canvas are untouched; the name editor keeps its own editing keys, and the
    // Automation section header has no track to delete.
    if (!isSectionHeader() && !isTextEditorFocused() && synth::ui::isDeleteTrackKey(shortcuts_, key)) {
        if (isFolderHeader() && onFolderActionRequested) // deleting a folder row ungroups it: its tracks stay
            onFolderActionRequested(FolderAction::Ungroup, trackId_);
        else if (host_ != nullptr)
            host_->deleteTrackAfterConfirm(trackId_);
        return true;
    }

    // Everything else (J/L/P/F, the tool digits, Escape...) is not this row's to claim — it bubbles
    // to TimelinePanelComponent::keyPressed exactly like it already does from the clip lane area and
    // the piano roll.
    return false;
}

void TimelineTrackHeaderComponent::setSelected(bool selected) {
    if (selected == selected_)
        return;
    selected_ = selected;
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

namespace {
// The row is one selectable item of the track list; the stock handler has no selected state to report.
class TrackRowAccessibilityHandler : public juce::AccessibilityHandler {
public:
    TrackRowAccessibilityHandler(TimelineTrackHeaderComponent& row)
        : juce::AccessibilityHandler(row, juce::AccessibilityRole::listItem)
        , row_(row) {}

    juce::AccessibleState getCurrentState() const override {
        auto state = juce::AccessibilityHandler::getCurrentState().withSelectable().withMultiSelectable();
        if (row_.isFolderHeader()) // a folder row is a tree item a screen reader can open and close
            state = state.withExpandable();
        if (row_.isFolderHeader())
            state = row_.getFoldArrow().isExpanded() ? state.withExpanded() : state.withCollapsed();
        return row_.isSelected() ? state.withSelected() : state;
    }

private:
    TimelineTrackHeaderComponent& row_;
};
} // namespace

std::unique_ptr<juce::AccessibilityHandler> TimelineTrackHeaderComponent::createAccessibilityHandler() {
    return std::make_unique<TrackRowAccessibilityHandler>(*this);
}

void TimelineTrackHeaderComponent::focusGained(juce::Component::FocusChangeType) { repaint(); }
void TimelineTrackHeaderComponent::focusLost(juce::Component::FocusChangeType) { repaint(); }
void TimelineTrackHeaderComponent::focusOfChildComponentChanged(juce::Component::FocusChangeType) { repaint(); }

//==============================================================================
std::vector<TrackHeaderHost::BindingOption> TimelineTrackHeaderComponent::collectBindingOptions() const {
    if (host_ == nullptr)
        return {};
    return host_->getAvailableTrackInNodes(trackId_);
}

void TimelineTrackHeaderComponent::applyBindingMenuChoice(int menuId) {
    if (host_ == nullptr)
        return;

    if (menuId == kMidiDestinationsMenuId) {
        if (openMidiDestinationsPickerHook_)
            openMidiDestinationsPickerHook_();
        return;
    }

    applyTrackBindingChoice(*host_, trackId_, collectBindingOptions(), menuId);
}

bool TimelineTrackHeaderComponent::offersMidiDestinationsMenuEntryForTest() const {
    const auto* t = track();
    return t != nullptr && t->kind == synth::TrackKind::Midi;
}

void TimelineTrackHeaderComponent::handleChipClick(bool showMenu) {
    const auto* t = track();
    if (t != nullptr && t->bindingUuid.isNotEmpty() && !t->orphaned && host_ != nullptr)
        host_->selectNodeInGraph(t->bindingUuid); // highlight only — no scroll, no focus change

    if (showMenu)
        showBindingMenu();
}

void TimelineTrackHeaderComponent::showBindingMenu() {
    const auto options = collectBindingOptions();

    const auto* t = track();
    const juce::String currentUuid = t != nullptr ? t->bindingUuid : juce::String();
    auto menu = buildTrackBindingMenu(options, currentUuid, t != nullptr && t->kind == synth::TrackKind::Midi);

    juce::Component::SafePointer<TimelineTrackHeaderComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bindingChip_), [safeThis](int result) {
        if (auto* self = safeThis.getComponent())
            self->applyBindingMenuChoice(result);
    });
}

void TimelineTrackHeaderComponent::applyContextMenuChoice(int menuId) {
    if (onFolderActionRequested &&
        (menuId == kGroupTracksMenuId || menuId == kUngroupFolderMenuId || menuId == kToggleFolderMenuId ||
         (menuId == kDeleteTrackMenuId && isFolderHeader()))) {
        onFolderActionRequested(menuId == kGroupTracksMenuId    ? FolderAction::Group
                                : menuId == kToggleFolderMenuId ? FolderAction::ToggleCollapsed
                                                                : FolderAction::Ungroup,
                                trackId_);
        return;
    }
    if (menuId == kFreezeTrackMenuId && onFreezeRequested) {
        onFreezeRequested(trackId_);
        return;
    }
    if (host_ == nullptr)
        return;
    if (menuId == kDeleteTrackMenuId && bulkTargets().size() > 1)
        host_->deleteTrackAfterConfirm(trackId_); // every selected track, after one question
    else if (menuId == kDeleteTrackMenuId)
        host_->deleteTrackFromMenu(trackId_);
    else if (menuId == kDuplicateTrackMenuId)
        host_->duplicateTrack(trackId_);
    else if (menuId == kMakeChannelMenuId && host_->canMakeChannelForTrack(trackId_))
        host_->makeChannelForTrack(trackId_);
    else if (menuId == kSaveTrackPresetMenuId && host_->canSaveTrackPresetForTrack(trackId_))
        host_->saveTrackAsPreset(trackId_);
    else if (menuId == kSetTrackPresetDefaultMenuId && host_->canSaveTrackPresetForTrack(trackId_))
        host_->setTrackPresetAsDefault(trackId_);
    else if (menuId == kAddAutomationMenuId && onAddAutomationRequested)
        onAddAutomationRequested(trackId_);
    else if (menuId == kIncreaseHeightMenuId && onHeightStepRequested)
        onHeightStepRequested(trackId_, 1);
    else if (menuId == kDecreaseHeightMenuId && onHeightStepRequested)
        onHeightStepRequested(trackId_, -1);
    else if (menuId == kResetHeightMenuId && onHeightStepRequested)
        onHeightStepRequested(trackId_, 0);
}

juce::PopupMenu TimelineTrackHeaderComponent::buildContextMenu() const {
    juce::PopupMenu menu;
    const auto* self = track();
    const auto addGroupItem = [this](juce::PopupMenu& to) {
        juce::PopupMenu::Item group("Group Tracks into Folder");
        group.itemID = kGroupTracksMenuId;
        group.shortcutKeyDescription = bindingText("timelineGroupTracks", kGroupKey);
        to.addItem(std::move(group));
    };
    if (isFolderHeader()) { // a folder has no source: its menu is its own few verbs
        menu.addItem(kToggleFolderMenuId, self->collapsed ? "Expand Folder" : "Collapse Folder");
        addGroupItem(menu);
        juce::PopupMenu::Item ungroup("Ungroup Folder");
        ungroup.itemID = kUngroupFolderMenuId;
        ungroup.shortcutKeyDescription = bindingText("timelineUngroupFolder", kUngroupKey);
        menu.addItem(std::move(ungroup));
        return detail::withAskSynthyItem(const_cast<TimelineTrackHeaderComponent&>(*this), std::move(menu));
    }
    // Disabled rather than hidden once the track has a channel, so the row sits in a stable place.
    menu.addItem(kMakeChannelMenuId, "Make Channel", host_ != nullptr && host_->canMakeChannelForTrack(trackId_));
    // Same disabled-not-hidden precedent, gated on the track already having a
    // channel of its own (canSaveTrackPresetForTrack).
    const bool canSavePreset = host_ != nullptr && host_->canSaveTrackPresetForTrack(trackId_);
    menu.addItem(kSaveTrackPresetMenuId, "Save Track as Preset...", canSavePreset);
    menu.addItem(kSetTrackPresetDefaultMenuId, "Set as Default Track Preset", canSavePreset);
    menu.addSeparator();
    // Disabled when the track plays nothing automatable (or there is no host to ask).
    menu.addItem(kAddAutomationMenuId, "Add automation...",
                 host_ != nullptr && !host_->getAutomatableParameters(trackId_).empty());
    menu.addSeparator();
    if (!isSectionHeader()) {
        juce::PopupMenu::Item duplicate("Duplicate Track");
        duplicate.itemID = kDuplicateTrackMenuId;
        duplicate.shortcutKeyDescription = bindingText("timelineDuplicateFocusedTrack", kDuplicateKey);
        menu.addItem(std::move(duplicate));
        addGroupItem(menu);
        if (self != nullptr && self->folder.isValid())
            menu.addItem(kUngroupFolderMenuId, "Ungroup Folder");
        if (self != nullptr && freezeButton_->isVisible()) {
            juce::PopupMenu::Item freeze(freezeMenuText(self->freeze.active()));
            freeze.itemID = kFreezeTrackMenuId;
            freeze.shortcutKeyDescription = bindingText("timelineFreezeTrack", kFreezeKey);
            menu.addItem(std::move(freeze));
        }
        menu.addSeparator();
    }
    // The keyboard path to the row height, each item naming its rebindable shortcut.
    if (!isSectionHeader()) {
        const auto addHeightItem = [&](int id, const juce::String& text, const juce::String& action,
                                       const juce::KeyPress& fallback) {
            juce::PopupMenu::Item item(text);
            item.itemID = id;
            item.shortcutKeyDescription = bindingText(action, fallback);
            menu.addItem(std::move(item));
        };
        addHeightItem(kIncreaseHeightMenuId, "Increase Track Height", "timelineIncreaseTrackHeight",
                      kIncreaseHeightKey);
        addHeightItem(kDecreaseHeightMenuId, "Decrease Track Height", "timelineDecreaseTrackHeight",
                      kDecreaseHeightKey);
        addHeightItem(kResetHeightMenuId, "Reset Track Height", "timelineResetTrackHeight", kResetHeightKey);
        menu.addSeparator();
    }
    juce::PopupMenu::Item deleteItem("Delete Track");
    deleteItem.itemID = kDeleteTrackMenuId;
    if (!isSectionHeader())
        deleteItem.shortcutKeyDescription =
            bindingText("timelineDeleteFocusedTrack", synth::ui::defaultDeleteTrackKey());
    menu.addItem(std::move(deleteItem));
    return detail::withAskSynthyItem(const_cast<TimelineTrackHeaderComponent&>(*this), std::move(menu));
}

bool TimelineTrackHeaderComponent::openColourForKeyboardFocus() {
    auto popup = buildColourPicker();
    if (popup == nullptr)
        return false;
    synth::ui::launchPopover(std::move(popup), colourSwatch_.getScreenBounds(), &colourSwatch_,
                             {.trigger = &colourSwatch_});
    return true;
}

bool TimelineTrackHeaderComponent::showContextMenuForKeyboardFocus() {
    showContextMenu(getScreenBounds());
    return true;
}

void TimelineTrackHeaderComponent::showContextMenu(std::optional<juce::Rectangle<int>> keyboardAnchor) {
    auto menu = buildContextMenu();
    if (showContextMenuHook_) {
        showContextMenuHook_(menu);
        return;
    }

    juce::Component::SafePointer<TimelineTrackHeaderComponent> safeThis(this);
    menu.showMenuAsync(synth::ui::contextMenuOptions(keyboardAnchor), [safeThis](int result) {
        if (auto* self = safeThis.getComponent())
            self->applyContextMenuChoice(result);
    });
}

// The strip along the row's bottom edge resizes this track only. Mouse-only (the row itself is the
// Tab stop); the keyboard path is the three height actions on the focused row and the menu items.
void TimelineTrackHeaderComponent::initHeightHandle() {
    heightHandle_.setComponentID("trackHeightHandle");
    heightHandle_.onDragStarted = [this] {
        if (onHeightDragStarted)
            onHeightDragStarted(trackId_);
    };
    heightHandle_.onDragged = [this](int delta) {
        if (onHeightDragged)
            onHeightDragged(trackId_, delta);
    };
    heightHandle_.onDragEnded = [this] {
        if (onHeightDragEnded)
            onHeightDragEnded(trackId_);
    };
    heightHandle_.onResetRequested = [this] {
        if (onHeightStepRequested)
            onHeightStepRequested(trackId_, 0);
    };
    addAndMakeVisible(heightHandle_);
    refreshHeightHandleText();
}

void TimelineTrackHeaderComponent::refreshHeightHandleText() {
    const auto* t = track();
    const juce::String name = t != nullptr ? t->name : juce::String("track");
    heightHandle_.setTitle("Resize " + name);
    heightHandle_.setTooltip("Drag to resize " + name + "; double-click for the default height. Keys on the track: " +
                             bindingText("timelineIncreaseTrackHeight", kIncreaseHeightKey) + " taller, " +
                             bindingText("timelineDecreaseTrackHeight", kDecreaseHeightKey) + " shorter, " +
                             bindingText("timelineResetTrackHeight", kResetHeightKey) + " default.");
}

juce::String TimelineTrackHeaderComponent::bindingText(const juce::String& actionId,
                                                       const juce::KeyPress& fallback) const {
    const auto key = shortcuts_ != nullptr ? shortcuts_->getBinding(actionId) : fallback;
    return key.isValid() ? key.getTextDescriptionWithIcons() : juce::String("unbound");
}

juce::Colour TimelineTrackHeaderComponent::getDrawnColour() const { return colourGlide_->drawn(0, resolvedColour_); }

} // namespace synth::ui
