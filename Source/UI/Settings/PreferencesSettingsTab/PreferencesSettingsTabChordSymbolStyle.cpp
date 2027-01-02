#include "PreferencesSettingsTab.h"
#include "PreferencesSettingsTabInternal.h"
#include "UI/ModuleViews/StepGrid/ChordSymbolStyle.h"

// Concern: the "Chord symbols" combo (docs/modules/sequencer-design.md#poly-sequencer-chords; Panels & Windows) --
// Standard (Cmaj7, Cm7, Cm7b5, default) / Spelled out (Cmin7) / Compact (the chart marks) / Lead sheet (the jazz
// marks). The choice is persisted under
// synth::ui::stepgrid::kChordSymbolStyleKey and applied process-wide through setChordSymbolStyle at once, so every
// Poly Sequencer card and chord picker follows without a restart; MainComponent applies the saved value at launch.
// Chained between the "Animations" row and the "Show info tooltips" row.

namespace {
using synth::ui::stepgrid::ChordSymbolStyle;

// Item ids stay fixed per style (1 Standard and 2 Lead sheet came first, so their ids never move); the menu lists
// them in kChordSymbolStyles order.
int comboIdOf(ChordSymbolStyle style) {
    switch (style) {
    case ChordSymbolStyle::leadSheet:
        return 2;
    case ChordSymbolStyle::spelledOut:
        return 3;
    case ChordSymbolStyle::compact:
        return 4;
    case ChordSymbolStyle::standard:
        break;
    }
    return 1;
}

ChordSymbolStyle styleOfComboId(int id) {
    for (const auto style : synth::ui::stepgrid::kChordSymbolStyles)
        if (comboIdOf(style) == id)
            return style;
    return ChordSymbolStyle::standard;
}
} // namespace

ChordSymbolStyle PreferencesSettingsTab::getChordSymbolStyle() const {
    return styleOfComboId(chordSymbolStyleCombo.getSelectedId());
}

void PreferencesSettingsTab::setChordSymbolStyle(ChordSymbolStyle style) {
    chordSymbolStyleCombo.setSelectedId(comboIdOf(style), juce::dontSendNotification);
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
        juce::String::fromUTF8("How chord names are written on the Poly Sequencer: Standard (Cm7), Spelled out "
                               "(Cmin7), Compact (CM7, C\xC3\xB8"
                               "7) or Lead sheet (C\xCE\x94"
                               "7, C-7)."));
    for (const auto style : synth::ui::stepgrid::kChordSymbolStyles)
        chordSymbolStyleCombo.addItem(synth::ui::stepgrid::chordSymbolStyleMenuName(style), comboIdOf(style));
    // Show the saved value without re-applying it: MainComponent already applied it at launch, and a tab opened in a
    // test must not change the process-wide style just by being built.
    chordSymbolStyleCombo.setSelectedId(
        comboIdOf(synth::ui::stepgrid::chordSymbolStyleFromString(
            appProperties.getUserSettings()->getValue(synth::ui::stepgrid::kChordSymbolStyleKey, "standard"))),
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
