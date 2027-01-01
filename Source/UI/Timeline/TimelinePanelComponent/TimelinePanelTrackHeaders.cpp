// TimelinePanelTrackHeaders.cpp
//
// Track header column: the add-track menu (instrument/plugin submenu, marker creation),
// TimelineDoc::Listener::timelineChanged, header sync/layout and focus movement (the
// drag-to-reorder gesture lives in TimelinePanelTrackDrag.cpp). TimelinePanelComponent is declared in
// TimelinePanelComponent.h; sibling TimelinePanel*.cpp files in this directory hold the
// rest of the class.

#include "AddTrackPicker.h"
#include "ClipEditorReach.h"
#include "TimelinePanelComponent.h"
#include "UI/DrumMachine/DrumMachineHost.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorHost.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TrackFolderAction.h"
#include "UI/Timeline/TrackFreezeButton.h"
#include "UI/Timeline/TrackFreezeUi.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"
#include "UI/Timeline/TrackSelectionModel.h"
#include <cstdint>
#include <map>
#include <memory>
#include <utility>

namespace synth::ui {

namespace {
// The Instrument -> Plugin submenu ALWAYS appends the format so a VST3 and an AU
// build of the same product (e.g. "Massive") don't show as two identical, unlabelled rows — same
// "disambiguate by format" job ModuleLibraryComponent's plugin sub-headers do for the library
// sidebar, just inline on the row instead of a separate group label (this submenu is flat, with no
// room for sub-headers). `format` is `juce::PluginDescription::pluginFormatName` ("VST3" /
// "AudioUnit"); "AudioUnit" is shortened to "AU" to match the sidebar's own short form, anything
// else (a format this app doesn't know about yet) is shown as-is rather than guessing an
// abbreviation.
juce::String shortPluginFormatLabel(const juce::String& format) {
    return format == "AudioUnit" ? juce::String("AU") : format;
}
} // namespace

// Handed to every track header (and driven by the "+ MIDI Track" button), so the header column's
// whole conversation with the app goes through one seam.
void TimelinePanelComponent::setTrackHeaderHost(TrackHeaderHost* host) {
    trackHeaderHost_ = host;
    clipLaneArea_.kitRowsProvider = [this](synth::TrackId track, KitRows& rows) {
        return trackHeaderHost_ != nullptr && trackHeaderHost_->drumKitRows(track, &rows);
    };
    clipLaneArea_.kitsExistProvider = [this] { return trackHeaderHost_ == nullptr || trackHeaderHost_->anyDrumKit(); };
    clipLaneArea_.refreshKitRows();
    clipLaneArea_.setChannelLinkSurface(host != nullptr ? host->getChannelLinkSurface() : nullptr);
    routingPane_.setHost(host);
    automationLanes_.setHost(host); // lane headers name their parameter and module through it
    // Headers are constructed with the host, so any that already exist have to be rebuilt against
    // the new one rather than refreshed.
    trackHeaderList_.headers.clear();
    syncTrackHeaders();
    refreshRoutingPane();
    // The channel-chip meter tick. Started here rather than in the constructor -- there is
    // nothing to meter until an app host exists, and the constructor is already at its size cap.
    if (host != nullptr)
        startTimerHz(15);
    else
        stopTimer();
}

// ONE shared 15 Hz timer for every header row's channel chip -- never one per row (up to
// TimelineDoc::kMaxTracks of them). Unconditional iteration, deliberately GATED repaints:
// TimelineTrackHeaderComponent::tickChannelMeter() only repaints when the drawn level actually
// moved (ChannelChipComponent::kMeterRepaintThreshold), which is the same shape ModuleComponent's
// own 15 Hz meter poll uses -- so this is not an unconditional per-tick repaint (Source/UI/
// CLAUDE.md). A header whose track reaches no channel has no chip visible and costs a bool read.
void TimelinePanelComponent::timerCallback() {
    // The panel is hidden by setVisible(false) when the user closes it (MainComponentPanels), and
    // the timer runs from setTrackHeaderHost onwards regardless -- so the cheapest gate of all is
    // first: a hidden meter is a repaint nobody can see.
    if (!isVisible())
        return;
    for (auto* header : trackHeaderList_.headers)
        if (header != nullptr) {
            header->tickChannelMeter();
            header->tickInputActivity();
        }
    tickRoutingPane();
    clipLaneArea_.refreshKitRows();
    if (drum_ != nullptr && drum_->grid.isOpen())
        drum_->grid.refreshKitRows(); // a pad switched on or off on the Drum Kit card
}

// The headless test seam for a menu that never runs in a test process -- the same split
// TimelineTrackHeaderComponent's binding and context menus use (applyBindingMenuChoice /
// applyContextMenuChoice).
void TimelinePanelComponent::applyAddTrackMenuChoice(int menuId) {
    // Marker first: it is the one entry that needs no TrackHeaderHost (a marker is document data
    // with no graph node behind it), so it must not be gated on the host check below.
    if (menuId == kAddMarkerMenuId) {
        addMarkerAtPlayhead();
        return;
    }
    if (menuId == kAddFolderMenuId) {
        groupSelectedTracks(); // the row menu's Group: one undo step, the row grows in, focus lands on it
        return;
    }

    if (trackHeaderHost_ == nullptr)
        return;

    if (menuId == kAddMidiTrackMenuId)
        trackHeaderHost_->addMidiTrack();
    else if (menuId == kAddAudioTrackMenuId)
        trackHeaderHost_->addAudioTrack();
    else if (menuId == kAddInstrumentOscillatorMenuId)
        trackHeaderHost_->addInstrumentTrack("Oscillator", false);
    else if (menuId == kAddInstrumentWavetableMenuId)
        trackHeaderHost_->addInstrumentTrack("Wavetable", false);
    else if (menuId == kAddInstrumentSamplerMenuId)
        trackHeaderHost_->addInstrumentTrack("Sampler", false);
    else if (menuId == kAddInstrumentDrumKitMenuId)
        trackHeaderHost_->addInstrumentTrack("Drum Kit", false);
    else if (menuId == kAddInstrumentPluckMenuId)
        trackHeaderHost_->addInstrumentTrack("Pluck", false);
    else if (menuId == kAddInstrumentMalletMenuId)
        trackHeaderHost_->addInstrumentTrack("Mallet", false);
    else if (menuId == kAddInstrumentNoiseMenuId)
        trackHeaderHost_->addInstrumentTrack("Noise", false);
    else if (menuId == kAddInstrumentOscillatorPolyMenuId)
        trackHeaderHost_->addInstrumentTrack("Oscillator", true);
    else if (menuId == kAddInstrumentWavetablePolyMenuId)
        trackHeaderHost_->addInstrumentTrack("Wavetable", true);
    else if (menuId == kCreateChannelsMenuId)
        trackHeaderHost_->createChannelsForExistingTracks();
    else if (menuId == kInsertTrackPresetFromFileMenuId)
        trackHeaderHost_->addTrackFromPresetFile();
    else if (menuId >= kAddTrackPresetBusMenuIdBase) {
        // Resolved against the snapshot buildAddTrackMenu() captured, same reason the
        // Audio/Instrument submenus are — see busTrackPresetMenuSnapshot_'s own comment. Checked
        // BEFORE kAddTrackPresetInstrumentMenuIdBase since its base (7000) sits above it (6000).
        const int index = menuId - kAddTrackPresetBusMenuIdBase;
        if (index >= 0 && index < (int)busTrackPresetMenuSnapshot_.size())
            trackHeaderHost_->addBusFromPreset(busTrackPresetMenuSnapshot_[(size_t)index].name);
    } else if (menuId >= kAddTrackPresetInstrumentMenuIdBase) {
        // Resolved against the snapshot buildAddTrackMenu() captured, same reason the
        // plugin list is (a preset can be saved/deleted between menu-open and click) — see
        // instrumentTrackPresetMenuSnapshot_'s own comment.
        const int index = menuId - kAddTrackPresetInstrumentMenuIdBase;
        if (index >= 0 && index < (int)instrumentTrackPresetMenuSnapshot_.size())
            trackHeaderHost_->addTrackFromPreset(instrumentTrackPresetMenuSnapshot_[(size_t)index].name,
                                                 synth::TrackPresetKind::Instrument);
    } else if (menuId >= kAddTrackPresetAudioMenuIdBase) {
        const int index = menuId - kAddTrackPresetAudioMenuIdBase;
        if (index >= 0 && index < (int)audioTrackPresetMenuSnapshot_.size())
            trackHeaderHost_->addTrackFromPreset(audioTrackPresetMenuSnapshot_[(size_t)index].name,
                                                 synth::TrackPresetKind::Audio);
    } else if (menuId >= kAddInstrumentPluginMenuIdBase) {
        // Resolved against the SNAPSHOT buildAddTrackMenu() captured when this menu was
        // built, never by re-running collectInstrumentPluginMenuOptions() here — the known-plugin
        // list can be mutated by a background scan between the menu opening and this click landing
        // (see instrumentPluginMenuSnapshot_'s own comment). kAddInstrumentPluginNoneMenuId itself
        // is a disabled row and JUCE never delivers a disabled item's id, so nothing here needs to
        // special-case it.
        const int index = menuId - kAddInstrumentPluginMenuIdBase;
        if (index >= 0 && index < (int)instrumentPluginMenuSnapshot_.size())
            trackHeaderHost_->addInstrumentPluginTrack(instrumentPluginMenuSnapshot_[(size_t)index]);
    }
}

synth::MarkerId TimelinePanelComponent::addMarkerAtPlayhead() {
    if (doc_ == nullptr)
        return {};

    // The transport's CURRENT position, unsnapped: a marker is a cue for something the user just
    // heard, so it belongs exactly where the playhead is rather than on the nearest grid line
    // (a drag afterwards DOES snap — see TimelineRulerComponent::mouseDrag).
    const double beat = transport_ != nullptr ? std::max(0.0, transport_->getDisplaySnapshot().ppq) : 0.0;
    // "Marker N" counted off the existing markers, the same shape createMidiClipAt's "Clip N" uses.
    // Not unique by construction (deleting #2 of three makes the next one a second "Marker 3") —
    // a marker is identified by its id and its position, and a name collision is the user's to
    // resolve by renaming, not something to paper over with a hunt for a free number.
    const juce::String name = "Marker " + juce::String((int)doc_->getMarkers().size() + 1);

    synth::MarkerId newId;
    auto mutate = [this, beat, name, &newId] { newId = doc_->addMarker(beat, name, defaultMarkerColourArgb()); };
    if (undoManager_ != nullptr)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();

    // The doc notification already repainted the ruler (timelineChanged) — nothing else to do.
    return newId;
}

juce::uint32 TimelinePanelComponent::defaultMarkerColourArgb() const {
    // A theme token, not a literal, so a marker lands in the palette the rest of the panel draws
    // in. `warning` is the amber family — deliberately NOT `accent`, which is what the loop brace
    // and the playhead already use in this same 24 px strip.
    if (auto* lf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        return lf->getTheme().colors.warning.getARGB();
    return synth::Marker{}.colourArgb; // headless: the model's own amber default
}

// Used to POPULATE the menu (buildAddTrackMenu(), which also snapshots the result into
// instrumentPluginMenuSnapshot_) and by tests inspecting what the menu would currently show. NOT
// used to resolve a click -- applyAddTrackMenuChoice reads the snapshot instead.
std::vector<synth::PluginIdentity> TimelinePanelComponent::collectInstrumentPluginMenuOptions() const {
    if (trackHeaderHost_ == nullptr)
        return {};
    return trackHeaderHost_->getInstrumentPluginOptions();
}

// Same `juce::PopupMenu::MenuItemIterator` pattern MacroPortWidgetTests.cpp/
// MacroContainerTests.cpp use elsewhere -- unlike those, no context-menu hook is needed here
// because this menu was already a pure builder call away from showMenuAsync(), nothing to
// intercept.
juce::PopupMenu TimelinePanelComponent::buildAddTrackMenu() {
    if (trackHeaderHost_ != nullptr)
        trackHeaderHost_->ensureInstrumentPluginsScanned();

    juce::PopupMenu menu;
    menu.addItem(kAddMidiTrackMenuId, "MIDI Track");
    menu.addItem(kAddAudioTrackMenuId, "Audio Track");
    // A submenu rather than three flat entries — these are all "Instrument Track",
    // differing only by which audio-producing MIDI instrument drives it.
    juce::PopupMenu instrumentMenu;
    instrumentMenu.addItem(kAddInstrumentOscillatorMenuId, "Oscillator");
    instrumentMenu.addItem(kAddInstrumentWavetableMenuId, "Wavetable");
    instrumentMenu.addItem(kAddInstrumentSamplerMenuId, "Sampler");
    instrumentMenu.addItem(kAddInstrumentDrumKitMenuId, "Drum Kit");
    instrumentMenu.addItem(kAddInstrumentPluckMenuId, "Pluck");
    instrumentMenu.addItem(kAddInstrumentMalletMenuId, "Mallet");
    instrumentMenu.addItem(kAddInstrumentNoiseMenuId, "Noise");
    // Poly variants below a separator — Sampler has no "poly" parameter, so it has
    // no poly entry.
    instrumentMenu.addSeparator();
    instrumentMenu.addItem(kAddInstrumentOscillatorPolyMenuId, "Oscillator (Poly)");
    instrumentMenu.addItem(kAddInstrumentWavetablePolyMenuId, "Wavetable (Poly)");

    // A hosted plugin as the instrument, in its own sub-submenu rather than a flat
    // "Plugin..." entry — effects are filtered out host-side (getInstrumentPluginOptions), so
    // everything listed here really is choosable.
    instrumentMenu.addSeparator();
    juce::PopupMenu pluginMenu;
    const auto pluginOptions = collectInstrumentPluginMenuOptions();
    // Snapshot for applyAddTrackMenuChoice — see instrumentPluginMenuSnapshot_'s own comment. Taken
    // here, at the exact moment the menu below is built from this same list, so a click can never
    // resolve against anything other than what was actually shown.
    instrumentPluginMenuSnapshot_ = pluginOptions;
    if (pluginOptions.empty()) {
        const bool scanning = trackHeaderHost_ != nullptr && trackHeaderHost_->isPluginScanInProgress();
        pluginMenu.addItem(kAddInstrumentPluginNoneMenuId,
                           scanning ? "Scanning for plugins..." : "No instrument plugins found",
                           /*isEnabled=*/false);
    } else {
        for (int i = 0; i < (int)pluginOptions.size(); ++i)
            pluginMenu.addItem(kAddInstrumentPluginMenuIdBase + i,
                               pluginOptions[(size_t)i].name + " (" +
                                   shortPluginFormatLabel(pluginOptions[(size_t)i].format) + ")");
    }
    instrumentMenu.addSubMenu("Plugin", pluginMenu);

    menu.addSubMenu("Instrument Track", instrumentMenu);

    // docs/mixer/track-presets.md: every saved track preset, grouped by type — independent of
    // the per-type default (Preferences -> Mixer), which only steers the two plain entries above.
    // Snapshotted at build time, same reason instrumentPluginMenuSnapshot_ is: a preset can be
    // saved/deleted between the menu opening and the click landing.
    menu.addSeparator();
    auto dir = synth::TrackPresetManager::getDefaultTrackPresetsDirectory();
    // listTrackPresets returns a juce::Array; converted to std::vector here (rather than changing
    // the member type) so the rest of this file can keep using std::vector's std::size_t indexing,
    // same as instrumentPluginMenuSnapshot_ below it.
    const auto audioPresets = synth::TrackPresetManager::listTrackPresets(dir, synth::TrackPresetKind::Audio);
    audioTrackPresetMenuSnapshot_.assign(audioPresets.begin(), audioPresets.end());
    const auto instrumentPresets = synth::TrackPresetManager::listTrackPresets(dir, synth::TrackPresetKind::Instrument);
    instrumentTrackPresetMenuSnapshot_.assign(instrumentPresets.begin(), instrumentPresets.end());
    if (!audioTrackPresetMenuSnapshot_.empty()) {
        juce::PopupMenu audioPresetMenu;
        for (int i = 0; i < (int)audioTrackPresetMenuSnapshot_.size(); ++i)
            audioPresetMenu.addItem(kAddTrackPresetAudioMenuIdBase + i, audioTrackPresetMenuSnapshot_[(size_t)i].name);
        menu.addSubMenu("Audio Track from Preset", audioPresetMenu);
    }
    if (!instrumentTrackPresetMenuSnapshot_.empty()) {
        juce::PopupMenu instrumentPresetMenu;
        for (int i = 0; i < (int)instrumentTrackPresetMenuSnapshot_.size(); ++i)
            instrumentPresetMenu.addItem(kAddTrackPresetInstrumentMenuIdBase + i,
                                         instrumentTrackPresetMenuSnapshot_[(size_t)i].name);
        menu.addSubMenu("Instrument Track from Preset", instrumentPresetMenu);
    }
    // docs/mixer/track-presets.md#a-third-kind-bus: a Bus preset creates no timeline track
    // at all, just the bus chain — still listed here, grouped like the other two kinds, since
    // "Add Track" is where every saved chain (track-bearing or not) is inserted from.
    const auto busPresets = synth::TrackPresetManager::listTrackPresets(dir, synth::TrackPresetKind::Bus);
    busTrackPresetMenuSnapshot_.assign(busPresets.begin(), busPresets.end());
    if (!busTrackPresetMenuSnapshot_.empty()) {
        juce::PopupMenu busPresetMenu;
        for (int i = 0; i < (int)busTrackPresetMenuSnapshot_.size(); ++i)
            busPresetMenu.addItem(kAddTrackPresetBusMenuIdBase + i, busTrackPresetMenuSnapshot_[(size_t)i].name);
        menu.addSubMenu("Bus from Preset", busPresetMenu);
    }
    menu.addItem(kInsertTrackPresetFromFileMenuId, "Insert Track Preset from File...");

    // A folder gathers tracks that exist, so the Add list offers the row menu's Group under its name and key, and while
    // no track is picked it stays listed, greyed, with what to do first (AddTrackPicker's disabled detail).
    menu.addSeparator();
    juce::PopupMenu::Item folder("Group Tracks into Folder");
    folder.itemID = kAddFolderMenuId;
    folder.isEnabled = !selectedTracks().empty();
    const auto groupKey = shortcuts_ != nullptr ? shortcuts_->getBinding("timelineGroupTracks")
                                                : juce::KeyPress('g', juce::ModifierKeys::commandModifier, 0);
    if (groupKey.isValid())
        folder.shortcutKeyDescription = groupKey.getTextDescriptionWithIcons();
    menu.addItem(std::move(folder));

    // Separated because it is not a track at all: a marker adds no row to the header column and
    // nothing to the graph, it drops a flag on the ruler.
    menu.addSeparator();
    menu.addItem(kAddMarkerMenuId, "Add Marker");
    return menu;
}

// Protected virtual for the same display-less-runner reason as
// `TimelineRulerComponent::openMarkerContextMenu`: opening a call-out needs a display to be positioned
// on. Tests reach the picker through addTrackPickerHookForTest() instead.
void TimelinePanelComponent::openAddTrackMenu() {
    const bool fromKeyboard = isAddTrackButtonFocused();
    if (trackHeaderHost_ != nullptr && trackHeaderHost_->openAddList(addTrackButton_, fromKeyboard))
        return;
    showAddTrackPickerFor(fromKeyboard);
}

// The shortcut lands focus on "Add" first, then opens the list as a keyboard open. Focus is passed on
// explicitly because a real grab may not have taken effect by the time the list is built.
void TimelinePanelComponent::openAddTrackMenuFromShortcut() {
    focusAddTrackButton();
    if (trackHeaderHost_ != nullptr && trackHeaderHost_->openAddList(addTrackButton_, true))
        return;
    showAddTrackPickerFor(true);
}

// The add menu with "Create Channels", the one source of the track rows and of the build-time snapshots.
juce::PopupMenu TimelinePanelComponent::buildAddMenuWithChannels() {
    juce::PopupMenu menu = buildAddTrackMenu();

    // docs/mixer/mixer.md#creating-channels-in-an-existing-project: disabled rather than hidden when
    // every track already has a channel (or there are no tracks at all) -- a hidden entry would look like the feature
    // disappeared; a disabled one still tells the user it exists and why it's greyed out.
    menu.addSeparator();
    const bool canCreateChannels = trackHeaderHost_ != nullptr && trackHeaderHost_->hasTracksNeedingChannels();
    menu.addItem(kCreateChannelsMenuId, "Create Channels", canCreateChannels);
    return menu;
}

// Shows the add menu flattened as a searchable track-only picker. A pick resolves by the menu item's id, exactly as a
// menu click did.
void TimelinePanelComponent::showAddTrackPickerFor(bool fromKeyboard) {
    juce::PopupMenu menu = buildAddMenuWithChannels();

    juce::Component::SafePointer<TimelinePanelComponent> safeThis(this);
    // finishAddTrackMenu hands focus back after a pick; a close without one (Escape, a click away) does it here.
    // The flag keeps it to exactly one hand-back.
    auto picked = std::make_shared<bool>(false);
    auto picker = synth::ui::buildAddTrackPicker(
        synth::ui::flattenAddTrackMenu(menu),
        [safeThis, picked, fromKeyboard](int id) {
            *picked = true;
            if (auto* self = safeThis.getComponent())
                self->finishAddTrackMenu(id, fromKeyboard);
        },
        [safeThis, picked, fromKeyboard] {
            if (*picked || !fromKeyboard)
                return;
            if (auto* self = safeThis.getComponent())
                self->finishAddTrackMenu(0, true);
        });
    synth::ui::showAddTrackPicker(addTrackButton_, std::move(picker));
}

// Picked or dismissed, a menu opened from the keyboard hands focus back to "Add Track"; otherwise focus
// would be left nowhere and the next Tab would restart at the toolbar.
void TimelinePanelComponent::finishAddTrackMenu(int result, bool openedFromKeyboard) {
    applyAddTrackMenuChoice(result);
    if (!openedFromKeyboard)
        return;
    // The callback runs while the menu's own window still holds key focus, so a grab here is lost when
    // it closes; take focus back once the menu is gone. Test mode records the move at once.
    if (recordFocusForTest_) {
        focusAddTrackButton();
        return;
    }
    juce::Component::SafePointer<TimelinePanelComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis] {
        if (auto* self = safeThis.getComponent())
            self->focusAddTrackButton();
    });
}

void TimelinePanelComponent::timelineChanged(const synth::TimelineDoc&) {
    if (doc_ != nullptr) {
        freezeUi().sync(*doc_, undoManager_); // a freeze or unfreeze eases before the rows below are rebuilt
        closeEditorOnFrozenTrack(*this, *doc_);
    }
    retargetFolders(true); // a folder collapsing or opening starts its fold before the rows are laid out
    // The lane pools first: the header rebuild below lays rows out with their geometry.
    automationLanes_.sync();
    takeLanes().sync(true); // after the doc pointer is set (takeLanes() hands it the panel's)
    pushAutomationGeometry();
    syncTrackHeaders();
    for (auto* header : trackHeaderList_.headers)
        header->describeRow(); // a folder moved, renamed or gone changes what its rows say
    refreshRoutingPane();      // a binding, name or colour change shows in the routing pane too
    clipLaneArea_.refreshFromDoc();
    // The ruler's marker flags come straight off the doc, so a mutation is the ONLY thing that can
    // move them — this is the repaint that replaces polling them (see TimelineRulerComponent). The
    // lanes rect goes with it, because this component paints each marker's stem down through the
    // clips (see paint()); bounded to that rect rather than the whole panel.
    ruler_.syncMarkerColours(); // before the repaint: an undone colour starts its glide from what was drawn
    ruler_.syncMarkerFades();
    ruler_.viewChanged();
    sectionStrip_->refresh(); // its blocks come off the doc too
    if (!gridLanesBounds_.isEmpty())
        repaint(gridLanesBounds_);
    // If the roll is open on a clip this mutation just removed, refreshFromDoc() closes it
    // itself and fires onCloseRequested -> closePianoRoll() (wired in the constructor), which is
    // what swaps clipLaneArea_ back into view.
    pianoRoll_.refreshFromDoc();
    drum_->grid.refreshFromDoc();
    audioEditor_->editor.refreshFromDoc(); // its clip changed (a handle, an undo), or is gone and it closes

    // Fold arrows, row positions and editor positions all follow the lanes' new state.
    if (doc_ == nullptr || doc_->getLane(selectedAutomationLane_) == nullptr)
        selectedAutomationLane_ = {};
    layoutAutomationRows();
}

void TimelinePanelComponent::syncTrackHeaders() {
    if (doc_ == nullptr) {
        if (!trackHeaderList_.headers.isEmpty()) {
            trackHeaderList_.headers.clear();
            layoutTrackHeaders();
        }
        return;
    }

    const auto& tracks = doc_->getTracks();
    // Every header below reads its channel link from ONE node-to-channel map instead of a graph walk per header.
    const synth::ui::ChannelLinkBatch linkBatch(trackHeaderHost_ != nullptr ? trackHeaderHost_->getChannelLinkSurface()
                                                                            : nullptr);
    // Likewise each header's Mono/Poly switch reads one voice-graph pass, not one per header (tracks x graph).
    const auto polyStates = trackHeaderHost_ != nullptr ? trackHeaderHost_->holdTrackPolyStates() : nullptr;

    // Rebuild only when the SET of tracks changed. A mute toggle, a rename or a re-bind must not
    // destroy and re-create every row (it would drop an in-progress name edit and churn the UI).
    bool sameTracks = (int)tracks.size() == trackHeaderList_.headers.size();
    if (sameTracks) {
        for (int i = 0; i < (int)tracks.size(); ++i) {
            if (!(trackHeaderList_.headers.getUnchecked(i)->getTrackId() == tracks[(size_t)i].id)) {
                sameTracks = false;
                break;
            }
        }
    }

    // Inside an edit whose reconcile re-reads every header (TrackHeaderHost::everyHeaderRefreshFollows), the rows are
    // not re-read here as well: the edit would pay for every row twice.
    const bool refreshFollows = trackHeaderHost_ != nullptr && trackHeaderHost_->everyHeaderRefreshFollows();
    if (sameTracks) {
        if (!refreshFollows)
            for (auto* header : trackHeaderList_.headers)
                header->refreshFromDoc();
        return;
    }

    noteTrackSetChange(tracks); // which rows went and which came back (delete and undo motion)

    // Preserve WHICH TRACK is focused across the rebuild (by id, never by index — the whole
    // point of resolving by id is that a track deleted ABOVE the focused one must not silently hand
    // focus to whatever track now sits at the old numeric index). Invalid (default-constructed) when
    // nothing was focused, and the loop below never matches an invalid id against a real track.
    const synth::TrackId previouslyFocusedTrackId =
        juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size())
            ? trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->getTrackId()
            : synth::TrackId();

    auto reorderedRows = rowsToGlideAfterUndo();
    // A row whose track is still there is kept (its state, keyboard focus included, goes with it) and only re-read:
    // re-creating every row made a duplicate, a delete or an undo of either cost a new row per track.
    std::map<std::int64_t, std::unique_ptr<TimelineTrackHeaderComponent>> previous;
    while (!trackHeaderList_.headers.isEmpty()) {
        std::unique_ptr<TimelineTrackHeaderComponent> header(
            trackHeaderList_.headers.removeAndReturn(trackHeaderList_.headers.size() - 1));
        previous.emplace(header->getTrackId().value, std::move(header));
    }
    focusedTrackIndex_ = -1;
    std::vector<synth::TrackId> returnedTracks; // rows an undo or redo brought back
    // A drag's OWN commit (commitTrackDrag) sets committingTrackDrag_ and finishes the gesture
    // itself after this rebuild. Any OTHER rebuild (an AI patch apply, an undo) landing mid-drag
    // would orphan the lifted row and the animator against rows that no longer exist, and nothing
    // would fire onRowDragEnded for them, so the gesture is discarded.
    if (!committingTrackDrag_)
        discardTrackDrag();
    for (const auto& track : tracks) {
        TimelineTrackHeaderComponent* header = nullptr;
        if (const auto kept = previous.find(track.id.value); kept != previous.end()) {
            header = trackHeaderList_.headers.add(kept->second.release());
            previous.erase(kept);
            if (!refreshFollows)
                header->refreshFromDoc();
        } else {
            header = trackHeaderList_.headers.add(new TimelineTrackHeaderComponent(*doc_, track.id, trackHeaderHost_));
            wireTrackHeader(*header);
            ++trackHeadersBuilt_;
            if (trackSetRestored_)
                returnedTracks.push_back(track.id);
        }
        if (track.id == previouslyFocusedTrackId)
            focusedTrackIndex_ = trackHeaderList_.headers.size() - 1;
        trackHeaderList_.addAndMakeVisible(header);
    }
    previous.clear(); // the rows of tracks that are gone
    trackSelection_->retainOnly(trackOrder());
    {
        // Rebuilt rows change nobody's pick: whose selection it is stays as it was.
        const juce::ScopedValueSetter<bool> keepOwner(inMixerSelect_, selectionFromMixer_);
        applyTrackSelectionToHeaders();
    }
    layoutTrackHeaders();
    glideTrackRowsFrom(reorderedRows);
    // An undo that returns tracks selects them and puts the row focus (the keys' cursor) on the first, without taking
    // the keyboard away from wherever it is; a redo that deletes returns none, and the selection pruning above stands.
    // A returned row wholly out of view is glided to from what was on screen, never jumped to.
    const auto showReturned = [this] {
        const auto span = rowLayout().trackSpan(focusedTrackIndex_);
        const int viewTop = (int)std::llround(viewState_.trackScrollY);
        const int viewHeight = trackHeaderViewport_.getMaximumVisibleHeight();
        const bool below = span.getStart() >= viewTop + viewHeight;
        const bool above = span.getStart() < viewTop && span.getEnd() <= viewTop + span.getLength();
        if ((below || above) && canAnimateTrackGlide() && !prefersReducedMotion()) {
            if (above)
                scrollTrackRows(span.getLength()); // the rows on screen stay where they were
            const double target = below ? span.getEnd() - viewHeight : span.getStart();
            const auto read = [this](int axis) { return axis == 1 ? viewState_.trackScrollY : 0.0; };
            const auto scroll = [this](int, double d) { scrollTrackRows(d); };
            if (wheel_.tween().flyBy(*this, 0.0, target - viewState_.trackScrollY, ScrollTweenRunner::kDurationMs, read,
                                     scroll))
                return;
        }
        ensureTrackVisible(focusedTrackIndex_);
    };
    if (!returnedTracks.empty()) {
        focusTrackKeepingSelection(returnedTracks.front());
        trackSelection_->selectAll(returnedTracks);
        applyTrackSelectionToHeaders();
        if (juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size()))
            showReturned();
    }
}

// The callbacks a new row needs; a kept row already has them.
void TimelinePanelComponent::wireTrackHeader(TimelineTrackHeaderComponent& row) {
    auto* header = &row;
    const auto trackId = row.getTrackId();
    header->setShortcutManager(shortcuts_);
    header->colourGlide().setUndoManager(undoManager_); // a track colour undone or redone glides
    // The header only reports a fold-arrow press; this panel owns the fold state.
    header->onAutomationToggleRequested = [this, trackId](synth::TrackId) { toggleAutomationForTrack(trackId); };
    header->onDrumMachineRequested = [this](synth::TrackId id) { openDrumMachineOnTrack(id); };
    header->onAutomationToggleSelectionRequested = [this](synth::TrackId id) { toggleAutomationForSelection(id); };
    header->onFolderActionRequested = [this](FolderAction action, synth::TrackId id) {
        if (action == FolderAction::Group)
            groupSelectedTracks();
        else if (action == FolderAction::Ungroup)
            ungroupFolder(id);
        else
            toggleFolderCollapsed(id);
    };
    header->onSelectAllTracksRequested = [this] { selectAllTracks(); };
    header->onFreezeRequested = [this](synth::TrackId id) {
        if (doc_ != nullptr)
            freezeUi().toggle(*doc_, id);
    };
    header->getFreezeButton().setLit(freezeUi().amount(trackId));
    header->onMakeSoundRequested = [this, header](synth::TrackId id) {
        if (onMakeSoundRequested)
            onMakeSoundRequested(id, *header);
    };
    // The header menu's "Add automation...": the picker opens anchored on the header row.
    header->onAddAutomationRequested = [this, header](synth::TrackId track) {
        openAddAutomationPicker(track, *header);
    };
    // Click-to-select and Up/Down between rows — see the two callbacks' own doc comments
    // in TimelineTrackHeaderComponent.h for why these are explicit callbacks rather than a real
    // focusGained() round trip.
    header->onSelectRequested = [this, trackId](const juce::ModifierKeys& mods) {
        selectTrackFromClick(trackId, mods);
    };
    header->onFocusRequested = [this, trackId] {
        if (trackSelection_->contains(trackId))
            focusTrackKeepingSelection(trackId);
        else
            setFocusedTrack(trackId);
    };
    header->onRowClickReleased = [this] {
        if (const auto id = std::exchange(pendingClickCollapse_, synth::TrackId{}); id.isValid())
            setFocusedTrack(id);
    };
    header->onExtendSelectionRequested = [this](int direction) { extendTrackSelection(direction); };
    header->onToggleSelectionRequested = [this] { toggleFocusedTrackSelection(); };
    header->onFocusMoveRequested = [this](int direction) { stepTrackFocusFromHeader(direction); };
    header->onEnterClipsRequested = [this, trackId] { return enterTrackClips(trackId); };
    header->onTabRequested = [this] { return focusOpenClipEditor(*this); };
    // Whole-row drag-to-reorder — see TimelineTrackHeaderComponent::onRowDragStarted's
    // own comment for the division of labour (the row detects the gesture, this panel resolves
    // screen Y against the ordered header list). The row hands us raw screen Y rather than
    // computing an insertion index itself because it doesn't know where its siblings are;
    // trackHeaderList_.headers is the ordered list and this panel is the one place that owns it.
    header->onRowPressed = [this, trackId](int screenY) { beginTrackDrag(trackId, screenY); };
    header->onRowDragStarted = [this](int screenY) { updateTrackDrag(screenY); };
    header->onRowDragged = [this](int screenY) { updateTrackDrag(screenY); };
    header->onRowDragEnded = [this](int) { endTrackDrag(); };
    header->isRowDragging = [this] { return trackReorder_.isDragging(); };
    header->onHeightDragStarted = [this](synth::TrackId id) { beginTrackHeightDrag(id); };
    header->onHeightDragged = [this](synth::TrackId id, int delta) { dragTrackHeight(id, delta); };
    header->onHeightDragEnded = [this](synth::TrackId id) { endTrackHeightDrag(id); };
    header->onHeightStepRequested = [this](synth::TrackId id, int direction) { stepTrackHeight(id, direction); };
}

void TimelinePanelComponent::layoutTrackHeaders() {
    // Row geometry comes from rowLayout() — the SAME model synth::ui::TimelineClipLaneArea paints
    // and hit-tests with, so header rows and clip rows never drift apart.
    const auto layout = rowLayout();

    const int count = trackHeaderList_.headers.size();
    const int width = std::max(0, trackHeaderViewport_.getMaximumVisibleWidth());

    // Any height the header viewport has over the lanes region is carried as slack below the last row: without it the
    // viewport clamps the shared scroll short of maxTrackScrollPx() and the last lane row can never be scrolled fully
    // into the lanes.
    const int viewHeight = trackHeaderViewport_.getMaximumVisibleHeight();
    const int slack = std::max(0, viewHeight - gridLanesBounds_.getHeight());
    const int height = std::max(layout.trackTop(count) + slack, viewHeight);
    trackHeaderList_.setSize(width, height);
    // The list's old height can have the scrollbar up while `width` is read. The new height settles the bar, so read
    // the room again, or the list stays narrower (or wider) than what the viewport shows and the rows are cut.
    if (const int settled = std::max(0, trackHeaderViewport_.getMaximumVisibleWidth()); settled != width)
        trackHeaderList_.setSize(settled, height);
    placeTrackHeaders();
}

// The row itself is the real focus target (TimelineTrackHeaderComponent::setWantsKeyboardFocus);
// focusedTrackIndex_ exists so Up/Down and ensureTrackVisible() below have somewhere to read
// "where am I" without walking the component tree asking each row whether it
// hasKeyboardFocus(true) (which is also unreliable headlessly with no native peer).
// Focusing a track on its own (a plain click, an add, a duplicate) selects just that track.
void TimelinePanelComponent::setFocusedTrack(synth::TrackId id) {
    focusTrackKeepingSelection(id);
    trackSelection_->selectOnly(focusedTrackIndex_ >= 0 ? id : synth::TrackId());
    applyTrackSelectionToHeaders();
}

void TimelinePanelComponent::focusTrackKeepingSelection(synth::TrackId id) {
    addTrackFocusRecorded_ = false;
    keyboardStop_ = nullptr;
    for (int i = 0; i < trackHeaderList_.headers.size(); ++i) {
        if (trackHeaderList_.headers.getUnchecked(i)->getTrackId() == id) {
            focusedTrackIndex_ = i;
            refreshRoutingPane();
            return;
        }
    }
    focusedTrackIndex_ = -1; // id no longer resolves (deleted between the click and this call)
    refreshRoutingPane();
}

std::vector<synth::TrackId> TimelinePanelComponent::trackOrder() const {
    std::vector<synth::TrackId> order;
    order.reserve((std::size_t)trackHeaderList_.headers.size());
    for (const auto* header : trackHeaderList_.headers)
        order.push_back(header->getTrackId());
    return order;
}

bool TimelinePanelComponent::isTrackSelected(synth::TrackId id) const { return trackSelection_->contains(id); }

std::vector<synth::TrackId> TimelinePanelComponent::selectedTracks() const {
    return trackSelection_->ordered(trackOrder());
}

void TimelinePanelComponent::applyTrackSelectionToHeaders() {
    for (auto* header : trackHeaderList_.headers)
        header->setSelected(trackSelection_->contains(header->getTrackId()));
    selectionFromMixer_ = inMixerSelect_;
    if (onTrackSelectionChanged)
        onTrackSelectionChanged();
}

void TimelinePanelComponent::selectTrackFromMixer(synth::TrackId id, const juce::ModifierKeys& mods) {
    const juce::ScopedValueSetter<bool> fromMixer(inMixerSelect_, true);
    if (!id.isValid()) { // the mixer drops its selection
        trackSelection_->clear();
        applyTrackSelectionToHeaders();
        return;
    }
    if (mods.isShiftDown() || mods.isCommandDown())
        selectTrackFromClick(id, mods);
    else
        setFocusedTrack(id);
}

// A name in an AI reply brings its track into view, without selecting it or moving the keys.
void TimelinePanelComponent::revealTrack(synth::TrackId id) {
    for (int i = 0; i < trackHeaderList_.headers.size(); ++i)
        if (trackHeaderList_.headers.getUnchecked(i)->getTrackId() == id)
            return ensureTrackVisible(i);
}

void TimelinePanelComponent::selectTracks(const std::vector<synth::TrackId>& ids, synth::TrackId primary) {
    focusTrackKeepingSelection(primary);
    trackSelection_->selectAll(ids);
    applyTrackSelectionToHeaders();
    if (juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size())) {
        trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->grabKeyboardFocus();
        ensureTrackVisible(focusedTrackIndex_);
    }
}

// Cmd+A on a track row: every track is selected and focus stays on the row that had it.
void TimelinePanelComponent::selectAllTracks() {
    auto order = trackOrder();
    const auto primary = juce::isPositiveAndBelow(focusedTrackIndex_, (int)order.size())
                             ? order[(std::size_t)focusedTrackIndex_]
                             : synth::TrackId{};
    for (int i = (int)order.size() - 1; i >= 0; --i) // a folded-away track is not on screen to be selected
        if (isRowHiddenInFolder(i))
            order.erase(order.begin() + i);
    selectTracks(order, primary);
}

void TimelinePanelComponent::selectTrackFromClick(synth::TrackId id, const juce::ModifierKeys& mods) {
    pendingClickCollapse_ = {};
    if (mods.isShiftDown()) {
        trackSelection_->extendTo(id, trackOrder());
    } else if (mods.isCommandDown()) {
        trackSelection_->toggle(id);
    } else if (trackSelection_->contains(id) && trackSelection_->size() > 1) {
        pendingClickCollapse_ = id; // see the member: the release (or a drag) decides
    } else {
        setFocusedTrack(id);
        return;
    }
    focusTrackKeepingSelection(id);
    applyTrackSelectionToHeaders();
}

void TimelinePanelComponent::extendTrackSelection(int direction) {
    const int count = trackHeaderList_.headers.size();
    if (count == 0)
        return;
    if (focusedTrackIndex_ < 0) {
        moveFocusedTrack(direction); // nothing focused yet: lands on row 0 as a plain move
        return;
    }
    const auto current = trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->getTrackId();
    if (!trackSelection_->anchor().isValid())
        trackSelection_->selectOnly(current);
    const int step = stepVisibleRow(focusedTrackIndex_, direction); // folded-away rows are skipped
    const int target = step < 0 ? focusedTrackIndex_ : step;
    focusTrackRowAt(target);
    trackSelection_->extendTo(trackHeaderList_.headers.getUnchecked(target)->getTrackId(), trackOrder());
    applyTrackSelectionToHeaders();
}

void TimelinePanelComponent::toggleFocusedTrackSelection() {
    if (!juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size()))
        return;
    trackSelection_->toggle(trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->getTrackId());
    applyTrackSelectionToHeaders();
}

// Moves keyboard focus to `id`'s row and scrolls it into view.
void TimelinePanelComponent::focusTrackRow(synth::TrackId id) {
    setFocusedTrack(id);
    if (juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size())) {
        trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->grabKeyboardFocus();
        ensureTrackVisible(focusedTrackIndex_);
    }
}

// Nothing focused yet starts at row 0 either direction (there is no "current position" for a
// relative step to be relative TO); otherwise CLAMPS at the ends rather than wrapping, matching
// cycleSnapValue's own "a held key parks at the end" rule.
void TimelinePanelComponent::moveFocusedTrack(int direction) {
    const int count = trackHeaderList_.headers.size();
    if (count == 0)
        return;
    const int step = focusedTrackIndex_ < 0 ? 0 : stepVisibleRow(focusedTrackIndex_, direction);
    focusTrackRowAt(step < 0 ? focusedTrackIndex_ : step); // clamps at the ends; folded-away rows are skipped
    trackSelection_->selectOnly(trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->getTrackId());
    applyTrackSelectionToHeaders();
}

void TimelinePanelComponent::focusTrackRowAt(int index) {
    addTrackFocusRecorded_ = false;
    keyboardStop_ = nullptr;
    focusedTrackIndex_ = index;
    // Best-effort: without a native peer (headless tests) this is a harmless no-op, same as every
    // other grabKeyboardFocus() call in this codebase (see TimelineClipLaneArea's own mouseDown).
    trackHeaderList_.headers.getUnchecked(index)->grabKeyboardFocus();
    ensureTrackVisible(index);
    refreshRoutingPane();
}

// "Add Track" sits above the rows but is also the stop below the last one, so it is entered from both
// ends: Up off the first row lands on it from the top, Down off the last row from the bottom. Anything
// else is the clamped row step. selectAdjacentTrack deliberately does not come through here: it
// selects a track and must keep clamping.
void TimelinePanelComponent::stepTrackFocusFromHeader(int direction) {
    const int count = trackHeaderList_.headers.size();
    // A track row with open lanes: Down enters the first one, and Up off the next track's row lands on the last one.
    if (juce::isPositiveAndBelow(focusedTrackIndex_, count)) {
        const auto stops = keyboardStops();
        const auto* current = trackHeaderList_.headers.getUnchecked(focusedTrackIndex_);
        const auto at = std::find(stops.begin(), stops.end(), current);
        const auto next = direction > 0 ? at + 1 : at - 1;
        if (at != stops.end() && next >= stops.begin() && next < stops.end() &&
            dynamic_cast<TimelineTrackHeaderComponent*>(*next) == nullptr) {
            focusKeyboardStop(**next);
            return;
        }
    }
    keyboardStop_ = nullptr;
    if (direction > 0 && count > 0 && stepVisibleRow(focusedTrackIndex_, 1) < 0 && focusedTrackIndex_ >= 0) {
        addTrackFromTop_ = false;
        focusAddTrackButton();
        return;
    }
    if (direction < 0 && count > 0 && focusedTrackIndex_ >= 0 && stepVisibleRow(focusedTrackIndex_, -1) < 0) {
        addTrackFromTop_ = true;
        focusAddTrackButton();
        return;
    }
    moveFocusedTrack(direction);
}

// Best-effort like every grabKeyboardFocus() here: without a native peer the grab is a no-op, so
// test mode records the move instead.
void TimelinePanelComponent::focusAddTrackButton() {
    if (recordFocusForTest_)
        addTrackFocusRecorded_ = true;
    else
        addTrackButton_.grabKeyboardFocus();
}

bool TimelinePanelComponent::isAddTrackButtonFocused() const {
    return recordFocusForTest_ ? addTrackFocusRecorded_ : addTrackButton_.hasKeyboardFocus(false);
}

// Entered from the top, Up goes to the panel root and Down to the first row. Entered from the last row,
// Up goes back to it (to the panel root when there are no tracks) and Down is consumed (the button is
// the last stop). Return presses it; Space is left alone and bubbles up to toggle playback. The Tempo button shares
// the row, right of Add: Right from Add lands on it, Left from it comes back, and Up and Down from it go where they go
// from Add.
bool TimelinePanelComponent::handleAddTrackButtonKey(const juce::KeyPress& key) {
    if (key.getModifiers().testFlags(juce::ModifierKeys::allKeyboardModifiers))
        return false;
    auto& tempo = tempoLane_->toggleButton();
    if (tempo.hasKeyboardFocus(false)) {
        if (key.isKeyCode(juce::KeyPress::rightKey))
            return true; // the row's last stop
        if (!key.isKeyCode(juce::KeyPress::leftKey) && !key.isKeyCode(juce::KeyPress::upKey) &&
            !key.isKeyCode(juce::KeyPress::downKey))
            return false;
        focusAddTrackButton();
        return key.isKeyCode(juce::KeyPress::leftKey) || handleAddTrackButtonKey(key);
    }
    if (!isAddTrackButtonFocused())
        return false;
    if (key.isKeyCode(juce::KeyPress::rightKey) && tempo.isShowing()) {
        tempo.grabKeyboardFocus();
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey)) {
        addTrackButton_.triggerClick();
        return true;
    }
    const int count = trackHeaderList_.headers.size();
    if (key.isKeyCode(juce::KeyPress::downKey)) {
        if (addTrackFromTop_ && count > 0) {
            focusedTrackIndex_ = -1; // moveFocusedTrack seeds row 0 from "nothing focused"
            moveFocusedTrack(1);
        }
        return true;
    }
    if (!key.isKeyCode(juce::KeyPress::upKey))
        return false;
    if (count == 0 || addTrackFromTop_) {
        if (recordFocusForTest_)
            addTrackFocusRecorded_ = false;
        else
            grabKeyboardFocus();
        // The panel root alone shows no ring, so Up there looked like it went nowhere. Put the ring on
        // the top bar at once; the root keeps focus, as after Up on the root itself.
        topBarKeys_->enter();
        return true;
    }
    focusedTrackIndex_ = std::max(0, stepVisibleRow(count, -1)); // the last row not folded away
    addTrackFocusRecorded_ = false;
    trackSelection_->selectOnly(trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->getTrackId());
    applyTrackSelectionToHeaders();
    const auto stops = keyboardStops();
    if (!stops.empty() && dynamic_cast<TimelineTrackHeaderComponent*>(stops.back()) == nullptr) {
        focusKeyboardStop(*stops.back()); // the last track's last open lane
        return true;
    }
    keyboardStop_ = nullptr;
    if (!recordFocusForTest_)
        trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->grabKeyboardFocus();
    ensureTrackVisible(focusedTrackIndex_);
    refreshRoutingPane();
    return true;
}

// Moves track-header focus one row `direction` (-1 up, +1 down) -- the same step the header's
// own Up/Down keys take, so M/S/R then act on that track. Clamps at the ends. Returns false when the
// timeline has no tracks.
bool TimelinePanelComponent::selectAdjacentTrack(int direction) {
    if (trackHeaderList_.headers.isEmpty())
        return false;
    moveFocusedTrack(direction);
    return true;
}

// Computed against viewState_.trackScrollY + trackHeaderViewport_.getMaximumVisibleHeight() rather
// than trackHeaderViewport_.getViewArea() -- the latter is a cached snapshot (lastVisibleArea) that
// is only correct after a layout round trip and reads zero-height before the panel has ever been
// sized, where trackScrollY is the one value every other scroll/zoom writer in this class already
// treats as ground truth (see syncTrackScroll()).
void TimelinePanelComponent::ensureTrackVisible(int index) {
    if (!juce::isPositiveAndBelow(index, trackHeaderList_.headers.size()))
        return;
    const auto span = rowLayout().trackSpan(index);
    const int rowTop = span.getStart();
    const int rowBottom = span.getEnd();
    const int viewTop = (int)std::llround(viewState_.trackScrollY);
    const int viewHeight = trackHeaderViewport_.getMaximumVisibleHeight();
    if (rowTop < viewTop)
        scrollTrackRows((double)(rowTop - viewTop));
    else if (rowBottom > viewTop + viewHeight)
        scrollTrackRows((double)(rowBottom - (viewTop + viewHeight)));
}

} // namespace synth::ui
