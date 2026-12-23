// PreferencesSettingsTabChordSymbolStyleTests.cpp (docs/modules/sequencer-design.md#poly-sequencer-chords): the
// "Chord symbols" combo -- default Standard, changing it persists "chordSymbolStyle" and applies the style app-wide at
// once, and a fresh tab shows the saved choice.
#include "PreferencesSettingsTabTestFixture.h"
#include "UI/ModuleViews/StepGrid/ChordSymbolStyle.h"

namespace {
using synth::ui::stepgrid::ChordSymbolStyle;

// The style is process-wide: put it back after every test here.
struct StyleGuard {
    ~StyleGuard() { synth::ui::stepgrid::setChordSymbolStyle(ChordSymbolStyle::standard); }
};
} // namespace

TEST_F(PreferencesSettingsTabTest, ChordSymbolsDefaultsToStandard) {
    StyleGuard guard;
    PreferencesSettingsTab tab(appProperties);
    EXPECT_EQ(tab.getChordSymbolStyle(), ChordSymbolStyle::standard);
}

TEST_F(PreferencesSettingsTabTest, ChoosingAChordSymbolsItemPersistsAndAppliesTheStyle) {
    StyleGuard guard;
    PreferencesSettingsTab tab(appProperties);
    juce::ComboBox* combo = nullptr;
    for (auto* child : descendantsOf(tab))
        if (auto* c = dynamic_cast<juce::ComboBox*>(child); c != nullptr && c->getTitle() == "Chord symbols")
            combo = c;
    ASSERT_NE(combo, nullptr);
    EXPECT_FALSE(combo->getTooltip().isEmpty());

    combo->setSelectedId(2, juce::sendNotificationSync); // Lead sheet
    EXPECT_EQ(appProperties.getUserSettings()->getValue("chordSymbolStyle"), "leadSheet");
    EXPECT_EQ(synth::ui::stepgrid::chordSymbolStyle(), ChordSymbolStyle::leadSheet);

    combo->setSelectedId(3, juce::sendNotificationSync); // Spelled out
    EXPECT_EQ(appProperties.getUserSettings()->getValue("chordSymbolStyle"), "spelledOut");
    EXPECT_EQ(synth::ui::stepgrid::chordSymbolStyle(), ChordSymbolStyle::spelledOut);

    combo->setSelectedId(4, juce::sendNotificationSync); // Compact
    EXPECT_EQ(appProperties.getUserSettings()->getValue("chordSymbolStyle"), "compact");
    EXPECT_EQ(synth::ui::stepgrid::chordSymbolStyle(), ChordSymbolStyle::compact);

    // The menu lists the four styles, Standard first, then Spelled out, Compact and Lead sheet.
    ASSERT_EQ(combo->getNumItems(), 4);
    EXPECT_EQ(combo->getItemId(0), 1);
    EXPECT_EQ(combo->getItemId(1), 3);
    EXPECT_EQ(combo->getItemId(2), 4);
    EXPECT_EQ(combo->getItemId(3), 2);

    combo->setSelectedId(1, juce::sendNotificationSync); // Standard
    EXPECT_EQ(appProperties.getUserSettings()->getValue("chordSymbolStyle"), "standard");
    EXPECT_EQ(synth::ui::stepgrid::chordSymbolStyle(), ChordSymbolStyle::standard);
}

TEST_F(PreferencesSettingsTabTest, ChordSymbolsChoiceSurvivesAFreshTabAndUnknownValuesReadAsStandard) {
    StyleGuard guard;
    {
        PreferencesSettingsTab tab(appProperties);
        tab.setChordSymbolStyle(ChordSymbolStyle::leadSheet);
    }
    PreferencesSettingsTab tab2(appProperties);
    EXPECT_EQ(tab2.getChordSymbolStyle(), ChordSymbolStyle::leadSheet);
    tab2.setChordSymbolStyle(ChordSymbolStyle::compact);
    EXPECT_EQ(PreferencesSettingsTab(appProperties).getChordSymbolStyle(), ChordSymbolStyle::compact);

    appProperties.getUserSettings()->setValue("chordSymbolStyle", "notARealValue");
    PreferencesSettingsTab tab3(appProperties);
    EXPECT_EQ(tab3.getChordSymbolStyle(), ChordSymbolStyle::standard);
}
