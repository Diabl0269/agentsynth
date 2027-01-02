#pragma once

#include "UI/Graph/CableColour.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Mixer/MeterColourStops.h"
#include "UI/PianoRoll/NoteColour.h"
#include "UI/Settings/DepthPicker.h"
#include "UI/Settings/KnobStylePicker.h"
#include "UI/Settings/MeterColourStopsEditor.h"
#include "UI/Theme/ThemeManager.h"
#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>
class GraphEditor; // forward declaration for AppearanceSettingsTab
namespace synth::ui {
class ColourPickerPopup;
class NoteOverrideGlide;
} // namespace synth::ui

// The Settings "Appearance" tab. Lists all themes (built-in + user) as selectable rows with
// a small color-swatch preview, applies instantly via ThemeManager::setActiveTheme(), and
// offers "Open Themes Folder" (File::revealToUser) and "Reload Themes"
// (ThemeManager::loadUserThemesFromFolder). Highlights the active row; updates if the manager
// broadcasts (it is a ChangeListener so external changes reflect here too).
class AppearanceSettingsTab
    : public juce::Component
    , private juce::ChangeListener {
public:
    AppearanceSettingsTab(synth::theme::ThemeManager& manager, juce::ApplicationProperties& props);
    ~AppearanceSettingsTab() override;

    void resized() override;
    void paint(juce::Graphics&) override;

    // Testing hooks (mirrors SettingsWindow's pattern).
    // Row count == the list model's row count == number of registered themes. (juce::ListBox
    // itself exposes no getNumRows(); read from the manager, which the model also defers to.)
    int getThemeRowCount() const { return (int)themeManager.getThemes().size(); }
    void selectThemeRow(int row);         // simulates a click -> setActiveTheme
    void setGraphEditor(GraphEditor* ge); // called by MainComponent; pushes cable config too

    // ---- Cable colours -----------------
    // The tab owns the persisted config; GraphEditor is handed the resolved values and never
    // touches ApplicationProperties itself.
    synth::ui::CableColourMode getCableColourMode() const noexcept { return cableColourMode; }
    void setCableColourMode(synth::ui::CableColourMode mode); // persists + repaints
    const synth::ui::CableColourOverrides& getCableColourOverrides() const noexcept { return cableColourOverrides; }

    /** Number of swatches shown for the active mode: 6 signal kinds or 8 module categories. */
    int getCableSwatchCount() const noexcept;
    /** Display label for swatch `index` under the active mode. */
    juce::String getCableSwatchLabel(int index) const;
    /** Colour swatch `index` currently resolves to (override if pinned, else the theme token). */
    juce::Colour getCableSwatchColour(int index) const;
    /** True when swatch `index` is pinned by the user rather than following the theme. */
    bool isCableSwatchOverridden(int index) const;
    /** Pin swatch `index` to `colour`; persists and repaints the canvas. */
    void setCableSwatchColour(int index, juce::Colour colour);
    /** Unpin swatch `index` so it follows the active theme again. */
    void resetCableSwatch(int index);
    /** Unpin every swatch in BOTH modes. */
    void resetAllCableColours();

    // ---- Piano roll note colours ----
    // Twelve pitch-class swatches (C..B), backed by synth::ui::NoteColourOverrides — the same
    // sparse-override shape PianoRollComponent reads from via synth::ui::resolveNoteColour. An
    // unset swatch previews the active theme's noteFill through that SAME resolver (see
    // getNoteSwatchPreviewColour below) rather than a hand-dimmed stand-in, so "not set" can never
    // read as a darker colour than the note the roll actually paints; "not set" vs. "pinned" is
    // told apart by the swatch's ring instead (bright ring = pinned, subtle ring = theme default).
    static constexpr int kNoteSwatchCount = 12;
    // Representative velocity for the settings preview: resolveNoteColour's brightness multiplier
    // is 0.5 + 0.7 * (velocity / 127), which equals 1.0 -- i.e. the swatch reads as the base
    // colour itself, neither the low-velocity dimming nor the high-velocity boost -- at
    // velocity / 127 = 5/7 ≈ 0.714286. 127 * 5/7 ≈ 90.7, rounded to the nearest integer velocity.
    static constexpr int kNoteSwatchPreviewVelocity = 91;
    juce::String getNoteSwatchLabel(int pitchClass) const;
    juce::Colour getNoteSwatchColour(int pitchClass) const;
    /** The colour actually painted for swatch `pitchClass`: synth::ui::resolveNoteColour's fill at
     *  a representative, unselected/unmuted/in-scale note state (kNoteSwatchPreviewVelocity),
     *  composited over the panel background so the resolver's deliberate fill alpha can't read as
     *  a washed-out/darker chip. Overridden and un-overridden swatches both go through this — the
     *  SAME resolver the piano roll paints notes with, so the two can never drift apart again. */
    juce::Colour getNoteSwatchPreviewColour(int pitchClass) const;
    bool isNoteSwatchOverridden(int pitchClass) const noexcept;
    void setNoteSwatchColour(int pitchClass, juce::Colour colour);
    void resetNoteSwatch(int pitchClass);
    void resetAllNoteColours();
    /** The picker a click on swatch `pitchClass` opens, not launched; null out of range. */
    std::unique_ptr<synth::ui::ColourPickerPopup> buildNoteColourPicker(int pitchClass);
    synth::ui::NoteOverrideGlide& noteColourGlideForTest();

    // ---- Meter colours ---------------------------------------------------------------
    // The actual scale/handles/drag-drop/keyboard editor lives in its own component
    // (MeterColourStopsEditor) so this file stays under the repo's 1,000-line cap -- this tab
    // only owns persistence + the live-apply push (see MeterColourStopsEditor.h's own comment on
    // why that push goes through MainComponent, not a direct pointer from here).
    bool hasMeterColourStopsOverrideForTest() const noexcept { return meterColourStopsOverride.has_value(); }
    synth::ui::MeterColourStopsEditor& getMeterColourStopsEditorForTest() { return *meterColourStopsEditor; }
    juce::Rectangle<int> getMeterColoursTitleBoundsForTest() const { return meterColoursTitleLabel.getBounds(); }
    juce::Rectangle<int> getResetMeterColoursButtonBoundsForTest() const { return resetMeterColoursButton.getBounds(); }
    juce::Rectangle<int> getRemoveMeterStopButtonBoundsForTest() const { return removeMeterStopButton.getBounds(); }

    // ---- Testing hooks: real-layout regression coverage (bug: "Piano roll notes" invisible in
    // the actual Settings window) ----
    // Bounds are in the SCROLLED CONTENT's coordinate space (ContentHost below), which is what
    // resized() actually assigns them — the same space getContentHeightForTest() measures, so a
    // test can check both "was this laid out with real, non-empty space" and "does the scrollable
    // content area actually reach that far" without caring whether the Viewport's visible window
    // happens to be scrolled to it right now.
    juce::Rectangle<int> getNoteColoursTitleBoundsForTest() const { return noteColoursTitleLabel.getBounds(); }
    // Defined in the .cpp: NoteSwatchRow is only forward-declared here, so the header cannot
    // dereference it.
    juce::Rectangle<int> getNoteSwatchRowBoundsForTest() const;
    juce::Rectangle<int> getResetNoteColoursButtonBoundsForTest() const { return resetNoteColoursButton.getBounds(); }
    /** Full height of the scrollable content host — the ceiling a laid-out section's bottom edge
     *  must fall within for it to be reachable at all (by scrolling, if the viewport is shorter). */
    int getContentHeightForTest() const { return contentHost.getHeight(); }
    synth::ui::DepthPicker& getDepthPickerForTest() { return *depthPicker; }

    // ---- Testing hooks: theme-gallery wheel bubbling (bug: "vertical scroll only sometimes
    // works" in the Appearance tab) ----
    juce::Rectangle<int> getThemeListBoundsForTest() const { return themeList.getBounds(); }
    bool isThemeListScrollbarVisibleForTest() const { return themeList.getVerticalScrollBar().isVisible(); }
    int getThemeListScrollPositionForTest() const {
        return (int)std::llround(themeList.getVerticalScrollBar().getCurrentRangeStart());
    }
    /** The outer scrollable content's own vertical scroll position — what a wheel gesture that
     *  BUBBLES past the theme list (see ThemeListBox) should move. */
    int getContentScrollYForTest() const { return contentViewport.getViewPositionY(); }
    /** Synthesizes a wheel gesture over the theme list's own centre and routes it straight to
     *  `themeList.mouseWheelMove`, the same call juce::Desktop's real dispatch would make when the
     *  pointer sits there — a headless test has no OS to generate a real wheel event with. */
    void simulateWheelOverThemeListForTest(float deltaY) {
        juce::MouseWheelDetails wheel{};
        wheel.deltaY = deltaY;
        const auto pos = themeList.getBounds().getCentre().toFloat();
        juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys(), 0.0f, 0.0f,
                           0.0f, 0.0f, 0.0f, &themeList, &themeList, juce::Time::getCurrentTime(), pos,
                           juce::Time::getCurrentTime(), 1, false);
        themeList.mouseWheelMove(e, wheel);
    }

private:
    class SwatchStrip;    // shared keyboard + mouse behaviour of the two swatch rows
    class CableSwatchRow; // strip of clickable colour swatches for the active mode
    class NoteSwatchRow;  // strip of clickable pitch-class swatches (piano roll note colours)
    class ThemeListModel; // juce::ListBoxModel drawing name + swatches; defined in .cpp? No —
                          // header-only tab keeps it inline. Implementers: define as a nested
                          // class here or in an AppearanceSettingsTab.cpp if they prefer; if a
                          // .cpp is added it MUST be added to BOTH CMakeLists (app + tests).
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void nameControlsForAccessibility();
    void buildKnobsSection(const juce::Font& sectionHeaderFont);

    // The scrolled content: a bare host whose paint delegates back to the tab so the section
    // dividers are drawn in the same coordinate space the controls are laid out in — same idiom as
    // ShortcutsSettingsTab::RowsHost. Needed because SettingsWindow opens this tab at a FIXED size
    // (MainComponent's settingsComp->setSize(500, 450), giving this tab roughly 498x419 once the
    // TabbedComponent's tab bar and outline are subtracted) that is smaller than every section's
    // combined natural height — without a Viewport, resized() used to lay the trailing sections
    // (part of Cables, and all of Piano Roll Notes) into an already-exhausted Rectangle, handing
    // them a zero-height juce::Rectangle: present in the tree via addAndMakeVisible, but with no
    // area to paint or hit-test, i.e. invisible.
    struct ContentHost : juce::Component {
        explicit ContentHost(AppearanceSettingsTab& o)
            : owner(o) {}
        void paint(juce::Graphics& g) override { owner.paintContent(g); }
        AppearanceSettingsTab& owner;
    };
    void paintContent(juce::Graphics& g);

    // juce::ListBox::mouseWheelMove (juce_ListBox.cpp) consumes the wheel whenever its OWN vertical
    // scrollbar is merely VISIBLE — with no "am I already at the limit" check the way
    // juce::Viewport itself has for its own wheel handling (Viewport::useMouseWheelMoveIfNeeded
    // only consumes when the position actually changes, else falls through to bubble). The theme
    // gallery is a ListBox nested inside this tab's OWN taller Viewport (contentViewport): with the
    // built-in default row height on ~4+ themes it needs its own scrollbar inside a fixed-height
    // 160px box, so a plain wheel gesture anywhere over the gallery always scrolled the LIST and
    // never the outer settings page, however far the list itself already was from its own top/
    // bottom — reading as "vertical scroll only sometimes works" depending on precisely where the
    // pointer sat. This restores Viewport's own parity: scroll the list when that would actually
    // move it, otherwise fall through to the base Component's default bubble-to-parent behaviour.
    class ThemeListBox : public juce::ListBox {
    public:
        void focusGained(FocusChangeType) override { repaint(); }
        void focusLost(FocusChangeType) override { repaint(); }
        void paintOverChildren(juce::Graphics& g) override {
            juce::ListBox::paintOverChildren(g);
            synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this, 2.0f);
        }

        void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
            auto& bar = getVerticalScrollBar();
            if (bar.isVisible()) {
                const auto before = bar.getCurrentRangeStart();
                juce::ListBox::mouseWheelMove(e, wheel);
                if (bar.getCurrentRangeStart() != before)
                    return; // actually scrolled the list -- consumed
            }
            // No internal scrollbar, or already at its limit in this direction: let the tab's own
            // Viewport have it, exactly like a plain juce::Component would.
            juce::Component::mouseWheelMove(e, wheel);
        }
    };

    juce::Viewport contentViewport;
    ContentHost contentHost{*this};
    synth::ui::ScrollIntoViewOnFocus followFocus_{contentViewport};

    synth::theme::ThemeManager& themeManager;
    juce::ApplicationProperties& appProperties;
    GraphEditor* graphEditor{nullptr}; // weak, owned by MainComponent
    ThemeListBox themeList;
    std::unique_ptr<ThemeListModel> listModel;
    juce::TextButton openFolderButton{"Open Themes Folder"};
    juce::TextButton reloadButton{"Reload Themes"};

    // Section headers, styled identically (see sectionHeaderFont in the .cpp constructor) so
    // "Theme", "Theme Gallery" and "Cables" read as one family of group titles rather than one-offs.
    juce::Label themeSectionLabel;
    juce::Label themeGallerySectionLabel;

    juce::Label modeLabel;
    juce::ComboBox modeCombo;
    juce::Label defaultDarkLabel;
    juce::ComboBox defaultDarkCombo;
    juce::Label defaultLightLabel;
    juce::ComboBox defaultLightCombo;

    // Hairline rules between sections, painted in paint() from these bounds — same pattern as
    // PreferencesSettingsTab::dividerBounds.
    std::vector<juce::Rectangle<int>> dividerBounds;

    // ---- Knob style ----
    juce::Label knobsTitleLabel;
    std::unique_ptr<synth::ui::KnobStylePicker> knobStylePicker;
    std::unique_ptr<synth::ui::DepthPicker> depthPicker; // below the knob picker, same section

    // ---- Cable colour controls ----
    juce::Label cablesTitleLabel;
    juce::Label cableModeLabel;
    juce::ComboBox cableModeCombo;
    std::unique_ptr<CableSwatchRow> cableSwatchRow;
    juce::TextButton resetCableColoursButton{"Reset Cable Colours"};

    synth::ui::CableColourMode cableColourMode = synth::ui::CableColourMode::BySignalType;
    synth::ui::CableColourOverrides cableColourOverrides;

    // Index of the swatch whose ColourSelector callout is open, or -1. The callout owns the
    // selector, so this is how changeListenerCallback knows what the user is editing.
    int activeSwatchIndex = -1;

    /** Pushes the current mode + overrides to the canvas. */
    void applyCableColoursToEditor();
    /** Opens a ColourSelector callout for swatch `index`. */
    void openCableColourPicker(int index, juce::Rectangle<int> screenArea);

    // ---- Piano roll note colours ----
    juce::Label noteColoursTitleLabel;
    std::unique_ptr<NoteSwatchRow> noteSwatchRow;
    juce::TextButton resetNoteColoursButton{"Reset Note Colours"};
    synth::ui::NoteColourOverrides noteColourOverrides;
    void showNoteColourOverrides();

    /** Opens a ColourPickerPopup (with favourites) for pitch class `pitchClass`. */
    void openNoteColourPicker(int pitchClass, juce::Rectangle<int> screenArea);

    // ---- Meter colours -------------
    juce::Label meterColoursTitleLabel;
    std::unique_ptr<synth::ui::MeterColourStopsEditor> meterColourStopsEditor;
    juce::TextButton removeMeterStopButton{"Remove"};
    juce::TextButton resetMeterColoursButton{"Reset to Theme"};

    // nullopt = no pinned override, meters follow the active theme -- the in-memory mirror of
    // whether "meterColourStops" is present in appProperties (see MeterColourStops.h).
    std::optional<synth::ui::MeterColourStops> meterColourStopsOverride;

    /** MeterColourStopsEditor::onChanged -- pins an override (any edit means "no longer follow
     *  the theme"), persists it, and returns (see the header's own comment for why the live push
     *  to AppLookAndFeel/the mixer happens elsewhere). */
    void applyMeterColourStopsChange(const synth::ui::MeterColourStops& stops, bool committed);
    /** MeterColourStopsEditor::onColourPickerRequested -- opens a ColourPickerPopup and routes its
     *  preview/commit back into the editor's setStopColour(). */
    void openMeterColourStopPicker(int index, juce::Rectangle<int> screenArea, juce::Colour current);
    /** "Reset to Theme": clears the override, removes the persisted key, and reloads the editor
     *  from the active theme's own four stops. */
    void resetMeterColoursToTheme();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppearanceSettingsTab)
};
