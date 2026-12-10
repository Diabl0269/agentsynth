#include "PreferencesSettingsTab.h"
#include "PreferencesSettingsTabInternal.h"

// Concern: the "Chord symbols" combo (docs/modules/sequencer-design.md#poly-sequencer-chords; Panels & Windows) --
// Standard (Cmaj7, Cm7, Cm7b5, default) / Lead sheet (the jazz marks). The choice is persisted under
// synth::ui::stepgrid::kChordSymbolStyleKey and applied process-wide through setChordSymbolStyle at once, so every
// Poly Sequencer card and chord picker follows without a restart; MainComponent applies the saved value at launch.
// Chained between the "Animations" row and the "Show info tooltips" row.

namespace {
constexpr int kStandardComboId = 1;
constexpr int kLeadSheetComboId = 2;
using synth::ui::stepgrid::ChordSymbolStyle;
} // namespace

ChordSymbolStyle PreferencesSettingsTab::getChordSymbolStyle() const {
    return chordSymbolStyleCombo.getSelectedId() == kLeadSheetComboId ? ChordSymbolStyle::leadSheet
                                                                      : ChordSymbolStyle::standard;
}

void PreferencesSettingsTab::setChordSymbolStyle(ChordSymbolStyle style) {
    chordSymbolStyleCombo.setSelectedId(style == ChordSymbolStyle::leadSheet ? kLeadSheetComboId : kStandardComboId,
                                        juce::dontSendNotification);
    persistChordSymbolStyle(style);
}

void PreferencesSettingsTab::persistChordSymbolStyle(ChordSymbolStyle style) {
    appProperties.getUserSettings()->setValue(synth::ui::stepgrid::kChordSymbolStyleKey,
                                              synth::ui::stepgrid::chordSymbolStyleToString(style));
    appProperties.getUserSettings()->saveIfNeeded();
    synth::ui::stepgrid::setChordSymbolStyle(style);
}

void PreferencesSettingsTab::setupChordSymbolStyleControls() {
    contentHost.addAndMakeVisible(chordSymbolStyleLabel);
    chordSymbolStyleLabel.setText("Chord symbols:", juce::dontSendNotification);
    chordSymbolStyleLabel.setFont(juce::Font(juce::FontOptions(13.0f)));

    contentHost.addAndMakeVisible(chordSymbolStyleCombo);
    chordSymbolStyleCombo.setTitle("Chord symbols");
    chordSymbolStyleCombo.setTooltip(
        juce::String::fromUTF8("How chord names are written on the Poly Sequencer: spelled out (Cmaj7, Cm7) or "
                               "with lead-sheet marks (C\xCE\x94"
                               "7, C-7)."));
    chordSymbolStyleCombo.addItem("Standard (Cmaj7, Cm7, Cm7b5)", kStandardComboId);
    chordSymbolStyleCombo.addItem(juce::String::fromUTF8("Lead sheet (C\xCE\x94"
                                                         "7, C-7, C\xC3\xB8"
                                                         "7)"),
                                  kLeadSheetComboId);
    // Show the saved value without re-applying it: MainComponent already applied it at launch, and a tab opened in a
    // test must not change the process-wide style just by being built.
    chordSymbolStyleCombo.setSelectedId(
        synth::ui::stepgrid::chordSymbolStyleFromString(appProperties.getUserSettings()->getValue(
            synth::ui::stepgrid::kChordSymbolStyleKey, "standard")) == ChordSymbolStyle::leadSheet
            ? kLeadSheetComboId
            : kStandardComboId,
        juce::dontSendNotification);
    chordSymbolStyleCombo.onChange = [this] { persistChordSymbolStyle(getChordSymbolStyle()); };
    setupInfoTooltipsControls(); // Chained here, the constructor is baselined
}

void PreferencesSettingsTab::layoutChordSymbolStyleGroup(
    int& y, int contentWidth, bool previousGroupWasVisible,
    const std::function<bool(std::initializer_list<juce::Component*>)>& groupMatches,
    const std::function<void(std::initializer_list<juce::Component*>, bool)>& setGroupVisible) {
    enterCategory(Category::Panels, y);
    const std::initializer_list<juce::Component*> comps = {&chordSymbolStyleLabel, &chordSymbolStyleCombo};
    const bool visible = groupMatches(comps);
    setGroupVisible(comps, visible);
    const auto chainNext = [&] {
        layoutInfoTooltipsGroup(y, contentWidth, visible || previousGroupWasVisible, groupMatches, setGroupVisible);
    };
    if (!visible) {
        chainNext();
        return;
    }
    if (previousGroupWasVisible) {
        // Same divider math as layoutPanelDetachModeGroup().
        y += 10;
        dividerBounds.push_back(juce::Rectangle<int>{0, y, contentWidth, 1});
        y += 11;
    }
    juce::Rectangle<int> row(0, y, contentWidth, 24);
    chordSymbolStyleLabel.setBounds(row.removeFromLeft(230));
    row.removeFromLeft(4);
    chordSymbolStyleCombo.setBounds(row.removeFromLeft(240));
    y += 24;
    chainNext();
}
