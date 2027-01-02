// MainComponentCommandPalette.cpp -- the command palette's lists and what a pick runs. The rows are listed fresh each
// time it opens (a module added since shows up), ranked by CommandPaletteRows, and every pick runs the code the same
// thing runs elsewhere: an action its command, a view its toggle, a "+" row the Add list's own pick.
#include "MainComponentCommandPalette.h"
#include "MainComponentProjectTemplates.h"
#include "Project/ProjectTemplates.h"
#include "UI/Layout/HearNotes.h"
#include "UI/Layout/PlaybackFlash.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h"
#include "UI/Timeline/HandWaitSetting.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"

#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "MainComponent.h"
#include "MidiRemote/MidiRemotePreferences.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Music/SongKey.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "Plugin/Hosting/HostedPluginSleepGuard.h"
#include "ShortcutManager/AppCommands.h"
#include "Timeline/MidiFunctions.h"
#include "Transport/TransportNudge.h"
#include "UI/AddList/AddList.h"
#include "UI/Chrome/CanvasToolbar/ToolbarLabelsPreference.h"
#include "UI/Chrome/ShortcutHint/ShortcutHintText.h"
#include "UI/CommandPalette/CommandPaletteComponent.h"
#include "UI/CommandPalette/CommandPaletteRows.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Library/LibrarySidebarSwitch.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/Library/SoundBrowser/SoundDetailFields.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/Timeline/AutomationLanes/Modulators/RemoveLfoConfirm.h"
#include "UI/Timeline/DeleteTrackConfirm.h"
#include "UI/Timeline/TimelinePanelComponent/AddTrackPicker.h"
#include "UI/Timeline/TimelineSectionStrip/SectionStripSettings.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include "UI/Timeline/TimelineViewFit.h"
#include "UserSettings.h"

using synth::ui::PaletteEntry;
using synth::ui::PaletteKind;
using Tab = synth::ui::BottomDockComponent::Tab;

namespace {

constexpr int kTopGap = 8;        // between the top bar and the palette's default spot
constexpr int kLevelSlidePx = 28; // how far a level change slides, with its fade, in the palette bar
constexpr const char* kPaletteTitle = "Search everything";
constexpr const char* kSearchTitle = "Search actions, views, modules, tracks and settings";
constexpr const char* kSearchPlaceholder = "Search everything, or type + to add";

// The on/off preferences the palette flips in place: the same key, default and live effect as their Preferences
// checkbox. A setting read at use needs no apply.
struct SwitchSpec {
    const char* key;
    const char* label;
    const char* keywords;
    bool defaultOn;
    void (*apply)(MainComponent&, bool);
    std::vector<const char*> forgetOnEnable{}; // answers the Preferences checkbox forgets when it is turned on
    const char* onValue = "1";                 // what the key holds when on and off, where it is not a boolean
    const char* offValue = "0";
};

} // namespace

static const std::vector<SwitchSpec>& switchSpecs(); // the table sits at the end of this file

struct MainComponentCommandPalette::AddRows {
    std::vector<synth::ui::ModMatrixPicker::Item> items;
};

MainComponentCommandPalette::MainComponentCommandPalette(MainComponent& owner)
    : mc_(owner) {}

MainComponentCommandPalette::~MainComponentCommandPalette() = default;

MainComponentCommandPalette& MainComponentCommandPalette::of(MainComponent& mc) {
    if (mc.commandPalette_ == nullptr)
        mc.commandPalette_ = std::make_unique<MainComponentCommandPalette>(mc);
    return *mc.commandPalette_;
}

void MainComponentCommandPalette::toggle(MainComponent& mc) {
    auto& palette = of(mc);
    if (palette.isOpen())
        palette.close();
    else
        palette.open();
}

// ---- Opening and closing ----

// The bar is a child of the main window, over everything, where the user last dragged it (else centred under the top
// bar). Keyboard focus goes to its search field and comes back on close.
void MainComponentCommandPalette::open() {
    if (isOpen())
        return;
    palette_.reset(); // a close still fading out ends here
    closing_ = false;
    openChoice_ = -1;
    queryBeforeChoices_ = {};
    focusBeforeOpen_ = mc_.getFocusedComponentForMenu();
    addRows_.reset();
    rebuildEntries();

    auto picker = std::make_unique<synth::ui::ModMatrixPicker>(
        "command", std::vector<synth::ui::ModMatrixPicker::Item>{}, -1, [this](int id) { pick(id); });
    picker->setAccessibleNames(kPaletteTitle, kSearchTitle);
    picker->setSearchPlaceholder(kSearchPlaceholder);
    picker->setSearchShortcutHint(
        synth::ui::hint::formatKeyCapTextForPlatform(mc_.shortcutManager.getBinding("openCommandPalette")));
    picker->onRowAction = [this](int id) { pressRowAction(id); };
    picker->onDismissRequested = [this] { dismissOneLevel(); };

    palette_ = std::make_unique<synth::ui::CommandPaletteComponent>(std::move(picker));
    palette_->onMoved = [this](juce::Point<int> topLeft) { savePosition(topLeft); };
    // Rows go in once the bar has sized the picker: filled at its empty-list height, the first row's scroll-into-view
    // would leave the list scrolled past its first header.
    palette_->getPicker().setRowSource([this](const juce::String& query) {
        if (openChoice_ >= 0 && (size_t)openChoice_ < choiceSettings_.size()) {
            const auto& setting = choiceSettings_[(size_t)openChoice_];
            std::vector<synth::ui::PaletteChoice> choices;
            for (int i = 0; i < setting.choices.size(); ++i)
                choices.push_back({setting.choices[i], i == setting.current});
            return synth::ui::buildPaletteChoiceRows(setting.name, choices, query);
        }
        const auto recent = juce::StringArray::fromLines(
            mc_.appProperties.getUserSettings()->getValue(synth::kCommandPaletteRecentSettingKey));
        static const std::vector<synth::ui::ModMatrixPicker::Item> none;
        return synth::ui::buildCommandPaletteRows(entries_, synth::ui::isAddListQuery(query) ? addRows().items : none,
                                                  recent, query);
    });
    palette_->setTopLeftPosition(startPosition());
    mc_.addChildComponent(*palette_);
    palette_->toFront(false);
    palette_->fadeIn();
    palette_->getPicker().grabKeyboardFocus();
}

void MainComponentCommandPalette::close() {
    if (palette_ == nullptr || closing_)
        return;
    closing_ = true;
    restoreFocus();
    // The close runs inside the picker's own key or pick handler, so the bar is freed on a later message, once its
    // fade has ended.
    juce::Component::SafePointer<synth::ui::CommandPaletteComponent> faded(palette_.get());
    palette_->fadeOut([this, faded] {
        juce::MessageManager::callAsync([this, faded, safeOwner = juce::Component::SafePointer<MainComponent>(&mc_)] {
            if (safeOwner != nullptr && faded != nullptr && faded.getComponent() == palette_.get() && closing_) {
                palette_.reset();
                closing_ = false;
            }
        });
    });
}

void MainComponentCommandPalette::restoreFocus() {
    focusRestoredForTest_ = nullptr;
    auto* target = focusBeforeOpen_.getComponent();
    // Gone, or hidden since (a panel the pick closed): the window keeps whatever focus it has.
    if (target == nullptr || !target->isVisible())
        return;
    focusRestoredForTest_ = target;
    target->grabKeyboardFocus();
}

juce::Point<int> MainComponentCommandPalette::startPosition() const {
    const auto bounds = mc_.getLocalBounds();
    const auto saved = juce::StringArray::fromTokens(
        mc_.appProperties.getUserSettings()->getValue(synth::kCommandPalettePositionSettingKey), ",", "");
    if (saved.size() == 2)
        return synth::ui::CommandPaletteComponent::clampedPosition({saved[0].getIntValue(), saved[1].getIntValue()},
                                                                   bounds);
    return synth::ui::CommandPaletteComponent::defaultPosition(bounds, mc_.toolbar.getBottom() + kTopGap);
}

void MainComponentCommandPalette::savePosition(juce::Point<int> topLeft) {
    auto* settings = mc_.appProperties.getUserSettings();
    settings->setValue(synth::kCommandPalettePositionSettingKey,
                       juce::String(topLeft.x) + "," + juce::String(topLeft.y));
    settings->saveIfNeeded();
}

// ---- Picks ----

void MainComponentCommandPalette::pick(int id) {
    if (id == synth::ui::kPaletteBackId) {
        leaveChoices();
        return;
    }
    if (const auto choice = synth::ui::paletteChoiceIndexForId(id)) {
        pickChoice(*choice);
        return;
    }
    const auto index = synth::ui::paletteEntryIndexForId(id);
    if (!index) {
        // An Add list row: the Add list's own pick, as from a click (the palette already handed focus back).
        if (libraryRows_ != nullptr)
            runAddListPick(mc_, *libraryRows_, id, false, false, {});
        return;
    }
    const auto i = (size_t)*index;
    if (i >= entries_.size())
        return;
    if (entries_[i].switchOn) {
        flipSetting(i);
        return;
    }
    if (entries_[i].opensChoices) {
        enterChoices(i);
        return;
    }
    rememberPick(entries_[i].key);
    if (auto run = runners_[i])
        run();
}

// The window button on a plugin track's row: opens or closes that plugin's window.
void MainComponentCommandPalette::pressRowAction(int id) {
    const auto index = synth::ui::paletteEntryIndexForId(id);
    if (!index || (size_t)*index >= entryTracks_.size() || !entryTracks_[(size_t)*index].isValid())
        return;
    const auto track = entryTracks_[(size_t)*index];
    if (togglePluginWindowForTest)
        togglePluginWindowForTest(track);
    else
        mc_.toggleTrackPluginWindow(track);
}

void MainComponentCommandPalette::flipSetting(size_t entryIndex) {
    auto& entry = entries_[entryIndex];
    const bool on = !*entry.switchOn;
    entry.switchOn = on;
    for (const auto& spec : switchSpecs())
        if (entry.key == juce::String("setting:") + spec.key) {
            auto* settings = mc_.appProperties.getUserSettings();
            settings->setValue(spec.key, on ? spec.onValue : spec.offValue);
            if (on)
                for (const char* key : spec.forgetOnEnable)
                    settings->removeValue(key);
            settings->saveIfNeeded();
            if (spec.apply != nullptr)
                spec.apply(mc_, on);
        }
    rememberPick(entry.key);
}

// A dropdown setting's choices replace the list in the same bar. The search field starts empty for them and gets its
// text back when the bar steps back, so "theme" is still there to show the row with its new value.
void MainComponentCommandPalette::enterChoices(size_t entryIndex) {
    for (size_t i = 0; i < choiceSettings_.size(); ++i)
        if (choiceSettings_[i].entry == entryIndex && palette_ != nullptr) {
            queryBeforeChoices_ = palette_->getPicker().getSearchText();
            openChoice_ = (int)i;
            palette_->getPicker().reloadRows({}, kLevelSlidePx); // the choices come in from the right
            return;
        }
}

void MainComponentCommandPalette::pickChoice(int choiceIndex) {
    if (openChoice_ < 0 || (size_t)openChoice_ >= choiceSettings_.size())
        return;
    auto& setting = choiceSettings_[(size_t)openChoice_];
    if (choiceIndex < 0 || choiceIndex >= setting.choices.size())
        return;
    if (setting.apply)
        setting.apply(choiceIndex);
    setting.current = choiceIndex;
    setting.currentText = setting.choices[choiceIndex];
    if (setting.entry < entries_.size())
        entries_[setting.entry].hint = setting.currentText;
    rememberPick(setting.key);
    // The list stays open to try another: the tick moves, a typed filter clears and the highlight stays on this choice.
    if (palette_ == nullptr || closing_)
        return;
    palette_->getPicker().refreshRows(synth::ui::kPaletteChoiceBase + 1 + choiceIndex);
    juce::AccessibilityHandler::postAnnouncement(setting.currentText + ", current",
                                                 juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void MainComponentCommandPalette::leaveChoices() {
    if (openChoice_ < 0 || palette_ == nullptr)
        return;
    openChoice_ = -1;
    palette_->getPicker().reloadRows(queryBeforeChoices_, -kLevelSlidePx); // the list comes back from the left
}

// Escape and a click away: one level back while a setting's choices show, else the bar closes.
void MainComponentCommandPalette::dismissOneLevel() {
    if (openChoice_ >= 0)
        leaveChoices();
    else
        close();
}

void MainComponentCommandPalette::rememberPick(const juce::String& key) {
    auto* settings = mc_.appProperties.getUserSettings();
    const auto recent = juce::StringArray::fromLines(settings->getValue(synth::kCommandPaletteRecentSettingKey));
    settings->setValue(synth::kCommandPaletteRecentSettingKey,
                       synth::ui::pushRecentPaletteKey(recent, key).joinIntoString("\n"));
    settings->saveIfNeeded();
}

// The Add list's pick, shared by the Add list and the palette's "+" rows. A library row is activated by identity; a
// track row is added on the Timeline, which slides into view first when it is not on screen.
void MainComponentCommandPalette::runAddListPick(MainComponent& mc,
                                                 const std::vector<synth::ui::AddListLibraryRow>& libraryRows, int id,
                                                 bool fromKeyboard, bool fromCanvas,
                                                 const std::function<void()>& handBackFocus) {
    if (const auto index = synth::ui::libraryIndexForAddListId(id)) {
        if (*index < (int)libraryRows.size())
            mc.moduleLibrary.activateAddListRow(libraryRows[(size_t)*index]);
        if (fromKeyboard && !fromCanvas)
            mc.focusRegions_.focusRegionById("canvas");
        else if (handBackFocus)
            handBackFocus();
        return;
    }
    juce::Component::SafePointer<MainComponent> safe(&mc);
    auto addTrack = [safe, id, fromKeyboard, fromCanvas] {
        if (safe == nullptr)
            return;
        safe->timelinePanel.finishAddTrackMenu(id, fromKeyboard && !fromCanvas);
        if (fromKeyboard && fromCanvas)
            safe->canvasToolbar_.focusSlot(synth::ui::CanvasToolbar::Add);
    };
    if (mc.isViewOnScreen(Tab::Timeline)) {
        addTrack();
        return;
    }
    mc.showBottomDockTab(Tab::Timeline);
    mc.timelineSlide_.whenSettled(addTrack);
}

// ---- The lists ----

void MainComponentCommandPalette::rebuildEntries() {
    entries_.clear();
    runners_.clear();
    entryTracks_.clear();
    choiceSettings_.clear();
    addPlaceEntries();
    addModuleEntries();
    addTrackAndMarkerEntries();
    addActionEntries();
    addSettingEntries();
    addFileEntries();
    entryTracks_.resize(entries_.size());
}

// The "+" rows are the Add list's own, read the first time a query asks for them.
const MainComponentCommandPalette::AddRows& MainComponentCommandPalette::addRows() {
    if (addRows_ == nullptr) {
        libraryRows_ = std::make_shared<std::vector<synth::ui::AddListLibraryRow>>(mc_.moduleLibrary.getAddListRows());
        const bool canvasFirst = mc_.isViewOnScreen(Tab::Canvas) || !mc_.isViewOnScreen(Tab::Timeline);
        addRows_ = std::make_unique<AddRows>();
        addRows_->items = synth::ui::buildAddListItems(
            synth::ui::flattenAddTrackMenu(mc_.timelinePanel.buildAddMenuWithChannels()), *libraryRows_,
            canvasFirst ? synth::ui::AddListOrigin::Canvas : synth::ui::AddListOrigin::Timeline);
    }
    return *addRows_;
}

// Every rebindable command, under its Settings name and with its key; one that cannot run now is listed greyed out.
void MainComponentCommandPalette::addActionEntries() {
    for (const auto& actionId : mc_.shortcutManager.getActionIds()) {
        const auto command = AppCommands::getCommandForAction(actionId);
        if (command == AppCommands::kNoCommand || command == AppCommands::openCommandPalette)
            continue;
        PaletteEntry entry;
        entry.kind = PaletteKind::Action;
        entry.key = "action:" + actionId;
        entry.text = ShortcutManager::getActionDescription(actionId);
        entry.hint = ShortcutManager::keyPressToDisplayString(mc_.shortcutManager.getBinding(actionId));
        for (const auto& spec : mc_.commandTable())
            if (spec.id == command && spec.isActive)
                entry.enabled = spec.isActive(mc_);
        entries_.push_back(entry);
        runners_.push_back([this, command] { mc_.commandManager.invokeDirectly(command, true); });
    }
    addSplitAtPlayheadEntry();
    addAudioClipProcessEntries();
    addZoomFitEntries();
    addMidiFunctionEntries();
    addAllEqsEntry();
}

// The timeline's zoom-to-fit verbs: not commands (they act on the timeline's own view), so their own rows with the
// key's text. A pick shows the timeline first, then fits as the key does (the view glides there).
void MainComponentCommandPalette::addZoomFitEntries() {
    using synth::ui::ViewFitKind;
    for (const auto kind : {ViewFitKind::Song, ViewFitKind::Selection, ViewFitKind::Loop, ViewFitKind::Previous}) {
        const juce::String actionId = synth::ui::viewfit::actionIdFor(kind);
        PaletteEntry entry;
        entry.kind = PaletteKind::Action;
        entry.key = "action:" + actionId;
        entry.text = ShortcutManager::getActionDescription(actionId);
        entry.hint = ShortcutManager::keyPressToDisplayString(mc_.shortcutManager.getBinding(actionId));
        entry.keywords = "zoom fit view whole song arrangement selection loop range back previous";
        entries_.push_back(entry);
        runners_.push_back([this, kind] {
            mc_.showBottomDockTabFromShortcut(Tab::Timeline);
            auto& audio = mc_.timelinePanel.getAudioClipEditor();
            if (audio.isOpen())
                audio.viewport().fitTo(kind);
            else
                mc_.timelinePanel.viewFit().run(kind);
        });
    }
}

// Not a command: the row does what the Mixer's "All EQs" button does, from the same channel.
void MainComponentCommandPalette::addAllEqsEntry() {
    PaletteEntry entry;
    entry.kind = PaletteKind::Action;
    entry.key = "action:allEqs";
    entry.text = "All EQs";
    entry.keywords = "eq equalizer equaliser parametric window mixer tracks compare spectrum";
    entries_.push_back(entry);
    runners_.push_back([this] { mc_.bottomDock.openAllEqs(); });
}

// The piano roll's note fixes (legato, fixed length, velocity, delete overlapping or duplicate notes): not commands
// (they act on the open roll), so their own rows with the key's text. Greyed out unless a clip is open in the roll.
void MainComponentCommandPalette::addMidiFunctionEntries() {
    const bool rollOpen = mc_.timelinePanel.clipEditorOpen() && mc_.timelinePanel.getPianoRoll().isOpen();
    for (const auto& verb : synth::midifn::verbs()) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Action;
        entry.key = juce::String("action:") + verb.actionId;
        entry.text = ShortcutManager::getActionDescription(verb.actionId);
        entry.hint = ShortcutManager::keyPressToDisplayString(mc_.shortcutManager.getBinding(verb.actionId));
        entry.keywords = "midi notes piano roll legato length velocity overlap duplicate doubles function";
        entry.enabled = rollOpen;
        entries_.push_back(entry);
        runners_.push_back([this, request = verb.request] {
            mc_.showBottomDockTabFromShortcut(Tab::Timeline);
            mc_.timelinePanel.getPianoRoll().performMidiFunction(request);
        });
    }
}

// Not a command (it acts on the timeline's clips, like its key, which only the timeline takes): its own row, with the
// key's text. A pick shows the timeline first so the cut is seen, then cuts as the key does.
void MainComponentCommandPalette::addSplitAtPlayheadEntry() {
    constexpr auto actionId = "timelineSplitAtPlayhead";
    PaletteEntry entry;
    entry.kind = PaletteKind::Action;
    entry.key = juce::String("action:") + actionId;
    entry.text = ShortcutManager::getActionDescription(actionId);
    entry.hint = ShortcutManager::keyPressToDisplayString(mc_.shortcutManager.getBinding(actionId));
    entry.keywords = "cut slice clips playhead cursor";
    entries_.push_back(entry);
    runners_.push_back([this] {
        auto& m = mc_;
        m.showBottomDockTabFromShortcut(Tab::Timeline);
        m.timelinePanel.splitAtPlayhead();
    });
}

// Reverse and Normalize act on the selected audio clips, like their keys, which only the timeline takes: their own rows
// with the key's text, greyed out while no audio clip is selected. A pick shows the timeline first, then acts. With a
// part selected in the open audio clip editor, the two act on that part instead, as their keys do there.
void MainComponentCommandPalette::addAudioClipProcessEntries() {
    auto& lane = mc_.timelinePanel.getClipLaneArea();
    const auto* doc = lane.getTimelineDoc();
    bool anyAudio = false;
    if (doc != nullptr)
        for (const auto id : mc_.timelinePanel.getClipSelection().getSelected())
            if (const auto* clip = doc->getClip(id); clip != nullptr && !clip->assetRef.isEmpty())
                anyAudio = true;
    const auto row = [&](const char* actionId, const char* keywords, bool enabled, std::function<void()> run) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Action;
        entry.key = juce::String("action:") + actionId;
        entry.text = ShortcutManager::getActionDescription(actionId);
        entry.hint = ShortcutManager::keyPressToDisplayString(mc_.shortcutManager.getBinding(actionId));
        entry.keywords = keywords;
        entry.enabled = enabled;
        entries_.push_back(entry);
        runners_.push_back(std::move(run));
    };
    const auto process = [&](const char* actionId, const char* keywords, bool reverse) {
        using Edit = synth::ui::AudioClipEditorComponent::SelectionEdit;
        const auto edit = reverse ? Edit::Reverse : Edit::Normalize;
        const auto& editor = mc_.timelinePanel.getAudioClipEditor();
        const bool enabled = editor.selectedPart().has_value() ? editor.canApplySelectionEdit(edit) : anyAudio;
        row(actionId, keywords, enabled, [this, reverse, edit] {
            mc_.showBottomDockTabFromShortcut(Tab::Timeline);
            if (auto& open = mc_.timelinePanel.getAudioClipEditor(); open.selectedPart().has_value()) {
                open.applySelectionEdit(edit);
                return;
            }
            auto& clips = mc_.timelinePanel.getClipLaneArea();
            reverse ? clips.clipProcess().reverseSelected() : clips.clipProcess().normalizeSelected();
        });
    };
    process("timelineClipReverse", "audio clip backwards riser process", true);
    process("timelineClipNormalize", "audio clip level loudest peak gain volume process", false);
    const auto& editor = mc_.timelinePanel.getAudioClipEditor();
    const bool canNormalizeTo =
        editor.selectedPart().has_value()
            ? editor.canApplySelectionEdit(synth::ui::AudioClipEditorComponent::SelectionEdit::Normalize)
            : anyAudio;
    row("timelineClipNormalizeTo", "audio clip level loudest peak target decibels set process", canNormalizeTo, [this] {
        mc_.showBottomDockTabFromShortcut(Tab::Timeline);
        if (auto& open = mc_.timelinePanel.getAudioClipEditor(); open.selectedPart().has_value()) {
            open.openNormalizeTo();
            return;
        }
        mc_.timelinePanel.getClipLaneArea().clipProcess().openNormalizeToSelected();
    });
    for (const auto& [actionId, semitones] :
         {std::pair{"timelineClipPitchUp", 1.0}, std::pair{"timelineClipPitchDown", -1.0}})
        row(actionId, "audio clip transpose key semitone higher lower shift tune", anyAudio, [this, step = semitones] {
            mc_.showBottomDockTabFromShortcut(Tab::Timeline);
            mc_.timelinePanel.getClipLaneArea().clipProcess().nudgePitchSelected(step);
        });
}

void MainComponentCommandPalette::addPlaceEntries() {
    const auto place = [this](const char* key, const char* text, const char* keywords, std::function<void()> run) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Place;
        entry.key = juce::String("place:") + key;
        entry.text = text;
        entry.keywords = keywords;
        entries_.push_back(entry);
        runners_.push_back(std::move(run));
    };
    auto& m = mc_;
    place("canvas", "Canvas", "patch modules cards graph show", [&m] {
        m.ensureCanvasShowing();
        m.focusRegions_.focusRegionById("canvas");
    });
    place("timeline", "Timeline", "arrange tracks clips song show",
          [&m] { m.showBottomDockTabFromShortcut(Tab::Timeline); });
    place("mixer", "Mixer", "channels faders levels show", [&m] { m.showBottomDockTabFromShortcut(Tab::Mixer); });
    place("midiRemote", "MIDI Remote", "controller mapping learn show",
          [&m] { m.showBottomDockTabFromShortcut(Tab::MidiRemote); });
    place("aiPanel", "AI panel", "assistant chat show", [&m] { m.focusRegions_.focusRegionById("aiPanel"); });
    place("modMatrix", "Mod Matrix", "modulation matrix show", [&m] {
        m.ensureCanvasShowing();
        if (!m.graphEditor.isModMatrixVisible())
            m.commandManager.invokeDirectly(AppCommands::toggleModMatrix, false);
        m.focusRegions_.focusRegionById("modMatrix");
    });
    place("library", "Library", "modules browser sidebar show", [&m] {
        if (!m.isLibraryVisible || m.librarySidebar_->getView() != synth::ui::SidebarView::Modules)
            m.toggleLibraryView(synth::ui::SidebarView::Modules);
        m.focusRegions_.focusRegionById("library");
    });
    place("sounds", "Sounds", "samples browser sidebar library show", [&m] {
        if (!m.isLibraryVisible || m.librarySidebar_->getView() != synth::ui::SidebarView::Sounds)
            m.toggleLibraryView(synth::ui::SidebarView::Sounds);
        m.focusRegions_.focusRegionById("library");
    });
    for (const auto* tab :
         {"Audio", "AI", "Account", "Keyboard Shortcuts", "Preferences", "Appearance", "Feedback", "Sound packs"}) {
        const juce::String name(tab);
        PaletteEntry entry;
        entry.kind = PaletteKind::Place;
        entry.key = "settingsTab:" + name;
        entry.text = name + " settings";
        entry.keywords = "settings preferences tab open";
        entries_.push_back(entry);
        runners_.push_back([&m, name] { m.launchSettingsWindow(name); });
    }
}

// Every module on the canvas by the title its card shows; a pick selects the card and centres the view on it.
void MainComponentCommandPalette::addModuleEntries() {
    for (auto* node : mc_.audioEngine.getGraph().getNodes()) {
        if (node == nullptr || dynamic_cast<const ModuleBase*>(node->getProcessor()) == nullptr ||
            synth::isMacroSnapshotsNode(node->getProcessor())) // it has no card to show
            continue;
        const auto uuid = node->properties["uuid"].toString();
        const auto title = synth::moduleTitle(*node);
        if (uuid.isEmpty() || title.isEmpty())
            continue;
        PaletteEntry entry;
        entry.kind = PaletteKind::Module;
        entry.key = "module:" + uuid;
        entry.text = title;
        entry.keywords = "focus show select card";
        entries_.push_back(entry);
        runners_.push_back([this, uuid] { mc_.showNodeOnCanvas(uuid); });
    }
}

// The window button's chord and name on a plugin track's row.
static synth::ui::ModMatrixPicker::RowAction pluginWindowAction(const juce::String& trackName,
                                                                const juce::String& chord) {
    synth::ui::ModMatrixPicker::RowAction action;
    action.title = "Show plugin window, " + trackName;
    action.tooltip =
        "Show or hide this track's plugin window" + (chord.isEmpty() ? juce::String() : " (" + chord + ")");
    action.icon = synth::theme::Icon::ActionDetachWindow;
    return action;
}

void MainComponentCommandPalette::addTrackAndMarkerEntries() {
    const auto chord = ShortcutManager::keyPressToDisplayString(
        mc_.shortcutManager.getBinding("timelineToggleFocusedTrackPluginWindow"));
    auto showTimelineThen = [this](std::function<void()> then) {
        if (mc_.isViewOnScreen(Tab::Timeline)) {
            then();
            return;
        }
        mc_.showBottomDockTab(Tab::Timeline);
        mc_.timelineSlide_.whenSettled(std::move(then));
    };
    for (const auto& track : mc_.timelineDoc.getTracks()) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Track;
        entry.key = "track:" + juce::String(track.id.value);
        entry.text = track.name.isEmpty() ? juce::String("Track") : track.name;
        entry.keywords = "focus show row";
        const auto id = track.id;
        const bool hasPlugin = isPluginTrackForTest ? isPluginTrackForTest(id) : [&] {
            auto* node = mc_.trackModuleNode(id);
            return node != nullptr && dynamic_cast<synth::HostedPluginModule*>(node->getProcessor()) != nullptr;
        }();
        if (hasPlugin)
            entry.action = pluginWindowAction(entry.text, chord);
        entries_.push_back(entry);
        entryTracks_.resize(entries_.size());
        entryTracks_.back() = hasPlugin ? id : synth::TrackId{};
        runners_.push_back([this, id, showTimelineThen] {
            juce::Component::SafePointer<MainComponent> safe(&mc_);
            showTimelineThen([safe, id] {
                if (safe != nullptr)
                    safe->timelinePanel.focusTrackRow(id);
            });
        });
    }
    const auto& tempoMap = mc_.audioEngine.getTransport().getTempoMap();
    for (const auto& marker : mc_.timelineDoc.getMarkers()) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Marker;
        entry.key = "marker:" + juce::String(marker.id.value);
        entry.text = marker.text.isEmpty() ? juce::String("Marker") : marker.text;
        entry.detail = "Bar " + juce::String(tempoMap.barAtBeat(marker.beat) + 1);
        entry.keywords = "jump playhead locate go to";
        entries_.push_back(entry);
        const double beat = marker.beat;
        runners_.push_back([this, beat] {
            mc_.timelinePanel.getPlayhead().armLocateGlide();
            mc_.audioEngine.getTransport().locateBeat(beat);
        });
    }
}

void MainComponentCommandPalette::addSettingEntries() {
    auto* settings = mc_.appProperties.getUserSettings();
    for (const auto& spec : switchSpecs()) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Setting;
        entry.key = juce::String("setting:") + spec.key;
        entry.text = spec.label;
        entry.keywords = juce::String(spec.keywords) + " on off toggle preference";
        const auto stored = settings->getValue(spec.key, spec.defaultOn ? spec.onValue : spec.offValue);
        entry.switchOn =
            stored.equalsIgnoreCase(spec.onValue) || (stored != spec.offValue && stored.getIntValue() != 0);
        entries_.push_back(entry);
        runners_.push_back({});
    }
    addChoiceSettingEntries();
    // Settings that are neither on/off nor a short list of choices open the Settings tab that holds them.
    struct TabSetting {
        const char* text;
        const char* keywords;
        const char* tab;
    };
    for (const auto& s :
         {TabSetting{"Audio device", "output input sample rate buffer interface", "Audio"},
          TabSetting{"Keyboard shortcuts", "keys bindings chords rebind", "Keyboard Shortcuts"},
          TabSetting{"AI model", "assistant provider key", "AI"},
          // The Preferences rows with no in-bar form: a number field, a per-type list, a folder, or a
          // choice that asks for consent. They open Settings > Preferences.
          TabSetting{"Follow playhead point", "timeline smooth follow percent", "Preferences"},
          TabSetting{synth::ui::kHandWaitName, "hand wins lane read release glide wait seconds timeline",
                     "Preferences"},
          TabSetting{"Autosave backups to keep", "autosave history snapshots", "Preferences"},
          TabSetting{"Default Audio track preset", "mixer new track chain", "Preferences"},
          TabSetting{"Default Instrument track preset", "mixer new track chain", "Preferences"},
          TabSetting{"Controllers default takeover", "midi remote knob jump pick-up scale", "Preferences"},
          TabSetting{"Patch save location", "patches folder project open dialog", "Preferences"},
          TabSetting{"Share anonymous usage statistics", "telemetry privacy analytics", "Preferences"},
          TabSetting{"Use my Knowledge", "ai assistant notes taste master switch", "Preferences"},
          TabSetting{"Learn from my edits", "ai assistant notes learned learning", "Preferences"}}) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Setting;
        entry.key = juce::String("settingTab:") + s.text;
        entry.text = s.text;
        entry.keywords = juce::String(s.keywords) + " settings";
        entry.detail = juce::String(s.tab) + " settings";
        entries_.push_back(entry);
        const juce::String tab(s.tab);
        runners_.push_back([this, tab] { mc_.launchSettingsWindow(tab); });
    }
}

void MainComponentCommandPalette::addFileEntries() {
    if (MainComponentProjectTemplates::available(mc_)) {
        for (const auto& info :
             synth::ProjectTemplates::list(synth::ProjectTemplates::getDefaultTemplatesDirectory())) {
            PaletteEntry entry;
            entry.kind = PaletteKind::Project;
            entry.key = "template:" + info.name;
            entry.text = "New from template: " + info.name;
            entry.detail = "Template";
            entry.keywords = "new project start template";
            entries_.push_back(entry);
            runners_.push_back([this, dir = info.dir] { MainComponentProjectTemplates::newFromTemplate(mc_, dir); });
        }
    }
    for (const auto& file : mc_.getRecentProjects().getEntries()) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Project;
        entry.key = "project:" + file.getFullPathName();
        entry.text = file.getFileNameWithoutExtension();
        entry.detail = file.getParentDirectory().getFileName();
        entry.keywords = "open recent project";
        entries_.push_back(entry);
        runners_.push_back([this, file] { mc_.openRecentProjectGuarded(file); });
    }
    const auto presets = synth::PresetManager::getPresetList();
    for (int i = 0; i < presets.size(); ++i) {
        PaletteEntry entry;
        entry.kind = PaletteKind::Preset;
        entry.key = "preset:" + presets[i].name;
        entry.text = presets[i].name;
        entry.detail = presets[i].category;
        entry.keywords = "load patch preset";
        entries_.push_back(entry);
        runners_.push_back([this, i] { mc_.loadPresetGuarded(i); });
    }
}

// Each apply mirrors its Preferences checkbox's persist function, minus the settings write the caller already made.
static const std::vector<SwitchSpec>& switchSpecs() {
    static const std::vector<SwitchSpec> specs{
        {"showCurvesOnCables", "Show curves on cables", "modulation cable curve button", false,
         [](MainComponent& m, bool on) {
             m.getGraphEditor().showCurvesOnCables = on;
             m.getGraphEditor().notifyModuleContentChanged();
         }},
        {"showShapedOutputs", "Show shaped outputs", "ring output jack bent curve macro knob", true,
         [](MainComponent& m, bool on) {
             m.getGraphEditor().showShapedOutputs = on;
             m.getGraphEditor().notifyModuleContentChanged();
         }},
        {"cablesOnTop", "Draw cables on top of modules", "cables front behind cards", false,
         [](MainComponent& m, bool on) {
             m.getGraphEditor().cablesOnTop = on;
             m.getGraphEditor().repaint();
         }},
        {"alignmentGuidesEnabled", "Show alignment guides", "snap guides drag canvas", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().setAlignmentGuidesEnabled(on); }},
        {"doubleClickPortDisconnect", "Double-click port to disconnect", "jack cable unplug", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().setDoubleClickPortDisconnectEnabled(on); }},
        {"reconnectChainOnDelete", "Reconnect the chain when deleting a module", "delete cables bridge", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().setReconnectChainOnDeleteEnabled(on); }},
        {MainComponent::kNaturalScrollingKey, "Natural scrolling", "scroll direction trackpad", true,
         [](MainComponent& m, bool) { m.applyNaturalScrollingPreference(); }},
        {MainComponent::kZoomScrollUpZoomsInKey, "Scroll up to zoom in", "zoom wheel direction", true,
         [](MainComponent& m, bool) { m.applyZoomScrollPreference(); }},
        // Written as the Appearance switch writes it; MainComponent's settings listener re-skins every control.
        {"knobColourByFamily", "Colour controls by module family", "knobs faders tint family accent look appearance",
         true, nullptr},
        {"autosaveEnabled", "Autosave", "save backup crash recovery", true, nullptr},
        {synth::ui::kPlaybackFlashKey, synth::ui::kPlaybackFlashName,
         "flash flicker blink pads drum names steps hit light animation", true,
         [](MainComponent&, bool on) { synth::ui::setPlaybackFlashes(on); }},
        {synth::ui::kShowInfoTooltipsKey, "Show info tooltips", "help hover tips", true, nullptr},
        {synth::ui::kRecordStartsPlaybackKey, "Record also starts playback", "transport recording", true, nullptr},
        // Turning the question back on forgets the remembered answers, as the Preferences checkbox does.
        {synth::ui::kAskBeforeDeletingTrackKey,
         "Ask before deleting a track or its macro",
         "confirm delete",
         true,
         nullptr,
         {synth::ui::kDeleteMacroChoiceKey, synth::ui::kDeleteTrackMacroChoiceKey}},
        {synth::ui::kTimelineToolHintKey, "Timeline: show the tool name in the status bar when a tool is picked",
         "timeline tool hint", true, nullptr},
        {synth::kMidiRemoteShowBadgesSettingKey, "Show MIDI badges on mapped controls", "midi remote learn", true,
         [](MainComponent& m, bool) { m.applyMidiRemotePreferences(); }},
        // The rest of the Preferences checkboxes. Graph pushes mirror the persist function of each one.
        {"macroAutoCreatePortsOnDrag", "Auto-create macro ports when a cable or mixer send crosses a boundary",
         "macro ports cable drag", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().setAutoCreateMacroPortsOnDragEnabled(on); }},
        {"macroAutoDeletePortsOnLastCable", "Auto-delete macro ports when their last cable is removed",
         "macro ports cable remove", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().setAutoDeleteMacroPortsOnLastCableEnabled(on); }},
        {"macroSpliceCableOnPortDelete", "Deleting a macro port by hand reconnects its cable",
         "macro port delete splice cable back together instead of dropping", false,
         [](MainComponent& m, bool on) { m.getGraphEditor().setSpliceCableOnMacroPortDeleteEnabled(on); }},
        {"macroDragWithoutCmd", "Drag modules into and out of macros without Cmd", "macro membership reparent", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().setMacroDragWithoutCmdEnabled(on); }},
        {"moveMacroOnHullDrag", "Drag inside a macro's outline to move the macro instead of panning",
         "macro hull outline pan", false,
         [](MainComponent& m, bool on) { m.getGraphEditor().setMoveMacroOnHullDragEnabled(on); }},
        {"packMacrosOnCollapse", "Collapsing also packs macros together", "macro fold tidy grid", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().getMacroController().setPackMacrosOnCollapse(on); }},
        {"tidyCanvasOnPack", "Packing also tidies the rest of the canvas", "macro auto arrange", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().getMacroController().setTidyCanvasOnPack(on); }},
        {"mixerAutoCreateChannelOnConnect", "Auto-create a mixer channel when a MIDI track is connected",
         "mixer channel midi cable", true,
         [](MainComponent& m, bool on) { m.getGraphEditor().setAutoCreateChannelOnConnectEnabled(on); }},
        {"timelineLoopSelectionArms", "Timeline: P (loop selection) also switches looping on",
         "loop locators selection", true, nullptr},
        {synth::ui::kTimelineShowSectionsStripKey, "Timeline: show the Sections strip", "song sections arrangement",
         true, nullptr}, // MainComponent's settings listener shows or hides the strip
        {"timelineDoubleClickSpansLocators", "Timeline: double-click inside the locators spans them",
         "clip loop locators create", true, nullptr},
        {synth::ui::kAskBeforeRemovingLfoKey,
         "Ask before removing an LFO's last destination",
         "confirm modulator",
         true,
         nullptr,
         {"timelineRemoveLastSourceChoice"}},
        {synth::kPlayScaleOnBrowseSettingsKey, "Play the scale when browsing keys", "song key piano roll hover", true,
         nullptr},
        {synth::ui::kHearNotesSettingsKey, "Hear notes while editing", "piano roll drum step grid audition preview",
         true, nullptr},
        {synth::ui::kShowToolbarLabelsKey, "Show button labels", "toolbar icons text top bar", true, nullptr},
        // MainComponent's settings listener cross-fades the Sounds view's rows.
        {synth::ui::kSoundRowShowBpmKey, "Sound list: show BPM", "sounds browser loop tempo row", true, nullptr},
        {synth::ui::kSoundRowShowBarsKey, "Sound list: show bars", "sounds browser loop row", true, nullptr},
        {synth::ui::kSoundRowShowLengthKey, "Sound list: show length", "sounds browser duration row", true, nullptr},
        {synth::ui::kSoundRowShowKeyKey, "Sound list: show key", "sounds browser loop scale row", true, nullptr},
        {synth::kApplyPlansByThemselvesSettingKey, "Apply plans by themselves",
         "ai assistant chat auto apply edit plan automatically", false, nullptr},
        {synth::kShowFollowUpSuggestionsSettingKey, "Show follow-up suggestions", "ai assistant chat chips", true,
         nullptr}, // MainComponent's settings listener hides or shows the chat's row
        {synth::kKeepAddedContextSettingKey, "Keep added context after sending", "ai assistant chat chips pin", true,
         nullptr}, // read at each send
        // Flipping it re-lays the modules already on the canvas too, as the Preferences switch does.
        {"defaultDualIOForNewModules", "Split Left/Right jacks on new modules", "dual io stereo ports", false,
         [](MainComponent& m, bool on) {
             m.getGraphEditor().setDefaultDualIOForNewModules(on);
             m.getGraphEditor().applyDualIOToExistingModules(on);
         }},
        {"pianoRollKeyLabels", "Label every key", "piano roll keys column c notes", true, nullptr, {}, "all", "c"},
        {synth::kUnloadPluginsDuringSleepKey, "Unload plugins while the Mac sleeps", "vst au sleep wake", true,
         nullptr},
    };
    return specs;
}
