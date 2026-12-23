#pragma once

#include "Music/SongKey.h"
#include "UI/Layout/FilteredRowFades.h"
#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {
class SearchPillField;

class KeyPickerButton;
class KeyPickerFollowRow;
class KeyPickerKeyboard;
class KeyPickerRow;
class KeyPickerStateProbe;
class KeyPickerToggleRow;

/** The key picker: a popover for choosing a musical key (root plus scale). Lives in a juce::CallOutBox the caller
 *  launches (like ModMatrixPicker); it never launches one itself. A pick reports through `onPick` and closes the box.
 *
 *  Typing "d dor" sets the root to D and filters the scales; Up/Down move the highlight, Return picks it, Escape
 *  closes without a pick. A keyboard strip shows the highlighted key's notes, and clicking a key on it sets the root.
 */
class KeyPicker
    : public juce::Component
    , public AppUndoAware
    , private juce::Timer {
public:
    struct Options {
        std::optional<MusicalScale> current; // the key shown ticked; nullopt = no key
        bool showFollowRow = false;          // a "Follow song key" row at the top
        bool following = false;              // that row is on (ticked) instead of a key
        juce::String followDetail;           // muted text at the right of the follow row
        bool showNoKey = true;               // the "No key" button
        bool showRelative = true;            // the "Relative" button (off where only the exact key matters)
        std::vector<UserScale> userScales;   // a "Your scales" group at the end, each at the picker's root
        juce::String what = "Song key";      // accessible title prefix
        juce::StringArray onlyScales;        // preset names offered (empty = every key scale)
        juce::String noKeyText = "No key";   // the "No key" button's words and tooltip
        juce::String noKeyTooltip = "Turn the song key off";
        bool showPreviewSound = false;           // a "Preview sound" combo above the buttons
        std::vector<juce::String> previewTracks; // its choices after "Default sound", one per instrument track
        int previewSelected = 0;                 // 0 = Default sound, n = previewTracks[n - 1]
        bool showFitProject = false;             // a "Fit project to key" button above the buttons
        bool fitProjectEnabled = false;          // that button can be pressed (the owner has a key to fit to)
    };

    KeyPicker(Options options, std::function<void(std::optional<MusicalScale>)> onPick);
    ~KeyPicker() override;

    /** A key was picked (nullopt = no key); the picker closes. Callers may clear it when they go first. */
    std::function<void(std::optional<MusicalScale>)> onPick;
    /** The follow row was chosen; the picker closes. */
    std::function<void()> onFollow;
    /** The highlighted key settled for kAuditionDelayMs; nullopt when it leaves, or the picker closes. */
    std::function<void(std::optional<MusicalScale>)> onAudition;
    /** The Preview sound combo changed: 0 = Default sound, n = Options::previewTracks[n - 1]. */
    std::function<void(int choice)> onPreviewSoundChanged;
    /** "Detect from notes": the key that fits the notes. Unset hides the button; set it before the picker is shown. */
    std::function<std::optional<MusicalScale>()> detect;
    /** "Fit project to key" was pressed; the picker closes first. Needs Options::showFitProject. */
    std::function<void()> onFitProject;
    /** The "Play the scale when browsing keys" row was switched; the picker has already stopped any scale it was
     *  playing when it went off. Set through setPlayScale. */
    std::function<void(bool on)> onPlayScaleChanged;
    /** Runs once from the destructor, however the picker closed. */
    std::function<void()> onClosed;

    static constexpr int kAuditionDelayMs = 150;
    static constexpr int kWidth = 330;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;
    void mouseExit(const juce::MouseEvent& e) override;
    void focusOfChildComponentChanged(FocusChangeType) override { repaint(); }

    /** Gives the "Play the scale when browsing keys" row its state: ticked when `on`; unusable unless `available` (a
     *  setting to write to exists), and unusable with a "playback is running" tooltip while `playbackRunning`.
     * `changed` receives each click. The row is always shown, greyed until this is called. */
    void setPlayScale(bool on, bool available, bool playbackRunning, std::function<void(bool on)> changed);

    /** Closes the launching CallOutBox, if any. */
    void dismiss();

    /** The ticked key and the Fit enabled state were read when it opened: it closes without picking. */
    void appUndoneOrRedone() override { dismiss(); }

    // ---- Test seams ----
    void setQuery(const juce::String& text);
    int getRoot() const noexcept { return root_; }
    std::optional<MusicalScale> getHighlighted() const;
    std::vector<MusicalScale> visibleKeys() const;
    bool isVisibleKeyTicked(int index) const;
    juce::String getStatusText() const;
    bool isRelativeEnabled() const;
    bool isDetectShown() const;
    juce::String getRelativeText() const;
    void pickHighlighted();
    void clickRelative();
    void clickDetect();
    void clickNoKey();
    void clickFitProject();
    void clickPlayScale();
    bool isPlayScaleOn() const;
    bool isPlayScaleEnabled() const;
    juce::String getPlayScaleTooltip() const;
    juce::String getPlayScaleName() const;
    bool isFitProjectShown() const;
    bool isFitProjectEnabled() const;
    void clickFollow();
    void clickKeyboardRoot(int pitchClass);
    bool isPreviewSoundShown() const;
    juce::StringArray getPreviewSoundItems() const;
    int getPreviewSoundChoice() const;
    void choosePreviewSound(int choice);
    void hoverVisibleKey(int index);
    bool sendKey(const juce::KeyPress& key);
    std::vector<juce::String> visibleGroupTitles() const;

private:
    void fillTestModeState(juce::DynamicObject& into) const;
    void buildPreviewSound();
    void buildFitProject();
    void buildPlayScale();
    void playScaleToggled();
    void buildRows();
    void applyFilter();
    void layoutRowColumn();
    void setRoot(int root);
    void refreshTicks();
    void moveHighlight(int delta);
    void setHighlight(int index);
    void highlightKey(const MusicalScale& key);
    void highlightChanged();
    void hoverRow(KeyPickerRow& row);
    void pick(std::optional<MusicalScale> key);
    void applyColours();
    void setStatus(const juce::String& text);
    std::optional<MusicalScale> relativeTarget() const;
    void updateRelativeButton();
    std::vector<KeyPickerRow*> visibleItemRows() const;
    void timerCallback() override;
    void endAudition();
    static int preferredHeight(bool followRow, bool previewRow, bool fitRow, int listHeight);
    int listHeightForRows() const;

    Options options_;
    int root_ = 0;
    bool ready_ = false;
    bool auditioning_ = false;
    std::optional<MusicalScale> lastHighlight_;

    std::unique_ptr<KeyPickerFollowRow> follow_;
    std::unique_ptr<SearchPillField> search_;
    std::unique_ptr<KeyPickerKeyboard> keyboard_;
    juce::Viewport viewport_;
    juce::Component rowColumn_;
    std::vector<std::unique_ptr<KeyPickerRow>> rows_;
    FilteredRowFades fades_; // index-aligned with rows_, declared after it so it goes first
    int highlighted_ = 0;    // index among the visible scale rows
    juce::Label status_;
    std::unique_ptr<KeyPickerButton> relative_;
    std::unique_ptr<KeyPickerButton> detectButton_;
    std::unique_ptr<KeyPickerButton> noKey_;
    juce::Label previewLabel_;
    juce::ComboBox previewCombo_;
    std::unique_ptr<KeyPickerButton> fitProject_;
    std::unique_ptr<KeyPickerToggleRow> playScale_;
    // A 1x1 child (id "keyPicker") that answers test-mode getState, so this header stays free of TestModeStateSource.h.
    std::unique_ptr<KeyPickerStateProbe> stateProbe_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeyPicker)
};

} // namespace synth::ui
