// Which details a loop lists: the key joins BPM, bars and length, a narrow row drops length, bars, BPM and the key
// last, and the row, the spoken text and the footer list the same switched-on fields in the same order.
#include "SoundBrowserTestKit.h"
#include "UI/Library/SoundBrowser/SoundBrowserComponent.h"
#include "UI/Library/SoundBrowser/SoundBrowserText.h"
#include <cmath>

using namespace sound_browser_test;
using synth::soundbrowser::SoundEntry;
using synth::soundbrowser::SoundKind;
using synth::ui::SoundDetailFields;
using Field = synth::ui::SoundDetailPart::Field;

namespace {

juce::String dot() { return juce::String::fromUTF8(" \xc2\xb7 "); }

SoundEntry keyedLoop() {
    SoundEntry e;
    e.name = "dusty";
    e.placeName = "core";
    e.kind = SoundKind::Loop;
    e.tempo = 120.0;
    e.lengthSeconds = 4.0;
    e.key = "A minor";
    return e;
}

// The order the given words appear in `text`; every word must be there.
std::vector<int> positions(const juce::String& text, const juce::StringArray& words) {
    std::vector<int> out;
    for (const auto& word : words)
        out.push_back(text.indexOf(word));
    return out;
}

} // namespace

TEST(SoundDetailFieldsTest, ANarrowRowDropsLengthThenBarsThenBpmAndTheKeyLast) {
    const auto loop = keyedLoop();
    EXPECT_EQ(synth::ui::soundDetailText(loop, {}, 4), "120 BPM" + dot() + "2 bars" + dot() + "4.0 s" + dot() + "Am");
    EXPECT_EQ(synth::ui::soundDetailText(loop, {}, 3), "120 BPM" + dot() + "2 bars" + dot() + "Am");
    EXPECT_EQ(synth::ui::soundDetailText(loop, {}, 2), "120 BPM" + dot() + "Am");
    EXPECT_EQ(synth::ui::soundDetailText(loop, {}, 1), "Am");

    const juce::Font font(juce::FontOptions(12.0f));
    EXPECT_EQ(synth::ui::soundDetailTextFitting(loop, font, 1.0f), "Am") << "never less than one field";
    EXPECT_EQ(synth::ui::soundDetailTextFitting(loop, font, 400.0f), synth::ui::soundDetailText(loop));
    const float narrow = synth::ui::soundDetailMaxWidth(200); // the narrowest sidebar
    const auto fitted = synth::ui::soundDetailTextFitting(loop, font, narrow);
    EXPECT_LE(juce::GlyphArrangement::getStringWidth(font, fitted), narrow);
    EXPECT_TRUE(fitted.endsWith("Am"));

    auto oneShot = loop;
    oneShot.kind = SoundKind::OneShot;
    EXPECT_EQ(synth::ui::soundDetailText(oneShot), "4.0 s") << "only a loop lists a key";
}

TEST(SoundDetailFieldsTest, RowSpokenTextAndFooterListTheSameFieldsInTheSameOrder) {
    const auto loop = keyedLoop();
    const juce::StringArray rowWords{"120 BPM", "2 bars", "4.0 s", "Am"};
    const juce::StringArray spokenWords{"120 BPM", "2 bars", "4.0 seconds", "A minor"};
    const juce::StringArray footerWords{"120 BPM", "2 bars", "4.0 s", "Key Am"};
    for (int mask = 0; mask < 16; ++mask) {
        const SoundDetailFields fields{(mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0, (mask & 8) != 0};
        const auto row = synth::ui::soundDetailText(loop, fields);
        const auto spoken = synth::ui::describeSoundForAccessibility(loop, 1, 3, fields);
        const auto footer = synth::ui::soundFooterFieldsText(loop, fields, "D minor");
        int lastRow = -1, lastSpoken = -1, lastFooter = -1;
        for (int i = 0; i < 4; ++i) {
            const bool on = (mask & (1 << i)) != 0;
            const auto at = positions(row, {rowWords[i]})[0];
            const auto said = positions(spoken, {spokenWords[i]})[0];
            const auto foot = positions(footer, {footerWords[i]})[0];
            EXPECT_EQ(at >= 0, on) << mask << " row " << row;
            EXPECT_EQ(said >= 0, on) << mask << " spoken " << spoken;
            EXPECT_EQ(foot >= 0, on) << mask << " footer " << footer;
            if (on) {
                EXPECT_GT(at, lastRow);
                EXPECT_GT(said, lastSpoken);
                EXPECT_GT(foot, lastFooter);
                lastRow = at;
                lastSpoken = said;
                lastFooter = foot;
            }
        }
    }
    EXPECT_TRUE(synth::ui::soundFooterFieldsText(loop, {}, "D minor").endsWith("Key Am" + dot() + "song Dm"));
}

TEST(SoundDetailFieldsTest, SwitchingAFieldOffCrossFadesTheViewsRowsAndFooter) {
    TempTree tree;
    tree.fill();
    synth::soundbrowser::SoundLists lists;
    auto index = makeIndex(tree);
    index->setUserFolders({tree.user});
    scanAndWait(*index);
    synth::ui::SoundBrowserComponent view(*index, lists);
    view.setSize(400, 700);
    view.setAnimateOffscreenForTest(true);
    view.getFilters().setKind(SoundKind::Loop, true);
    view.applyFiltersChanged();
    view.completeFilterMotionForTest();
    view.completeListAnimationForTest();
    ASSERT_EQ(view.getRows().size(), 1u);
    view.selectRow(0);
    EXPECT_TRUE(view.shownDetailText(0).endsWith("Am")) << view.shownDetailText(0);

    SoundDetailFields noKey;
    noKey.key = false;
    view.setDetailFields(noKey);
    EXPECT_LT(view.getDetailFadeForTest(), 1.0f) << "the old details fade out, they do not pop";
    view.completeDetailFadeForTest();
    EXPECT_FLOAT_EQ(view.getDetailFadeForTest(), 1.0f);
    EXPECT_FALSE(view.shownDetailText(0).contains("Am"));
    EXPECT_FALSE(view.footerLineForTest(0).contains("Key"));
    EXPECT_FALSE(view.spokenRowForTest().containsIgnoreCase("minor")) << view.spokenRowForTest();
}

TEST(SoundDetailFieldsTest, TheFourKeysDefaultToOnAndAreReadFromTheSettings) {
    juce::TemporaryFile file;
    juce::PropertiesFile settings(file.getFile(), juce::PropertiesFile::Options{});
    EXPECT_EQ(SoundDetailFields::from(&settings), SoundDetailFields{});
    settings.setValue(synth::ui::kSoundRowShowKeyKey, false);
    EXPECT_FALSE(SoundDetailFields::from(&settings).key);
    EXPECT_TRUE(SoundDetailFields::from(&settings).bpm);
}
