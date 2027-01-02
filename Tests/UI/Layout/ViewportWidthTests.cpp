// ViewportWidthTests.cpp -- bug kind width-read-before-scrollbar-settles: a list sized to its viewport keeps rows as
// wide as what shows when the scrollbar comes and when it goes, and every width read goes through the shared helper.

#include "../SourceScan.h"
#include "UI/Layout/ViewportWidth.h"
#include <gtest/gtest.h>

namespace {

struct List {
    List() {
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        viewport.setBounds(0, 0, 200, 100);
    }
    void layOut(int height) {
        synth::ui::layoutAtVisibleWidth(viewport, [this, height](int width) {
            row.setBounds(0, 0, width, height);
            content.setSize(width, height);
        });
    }
    bool barShown() { return viewport.getVerticalScrollBar().isVisible(); }
    juce::Component content, row;
    juce::Viewport viewport;
};

// Files that read the width to scroll, and never size content from it.
const std::set<std::string> kScrollOnlyReaders{"Source/UI/Layout/ViewportWidth.h",
                                               "Source/UI/Layout/ReorderDrag/ViewportDragScroll.cpp",
                                               "Source/UI/Mixer/MixerSections/MixerSectionViewport.h"};

} // namespace

TEST(ViewportWidth, RowsGiveUpTheScrollbarsWidthWhenItAppearsAndTakeItBackWhenItGoes) {
    juce::MessageManager::getInstance();
    List list;
    list.layOut(50);
    ASSERT_FALSE(list.barShown());
    EXPECT_EQ(list.row.getWidth(), 200);

    list.layOut(400);
    ASSERT_TRUE(list.barShown());
    EXPECT_EQ(list.row.getWidth(), list.viewport.getMaximumVisibleWidth());
    EXPECT_LT(list.row.getWidth(), 200);

    list.layOut(50);
    ASSERT_FALSE(list.barShown());
    EXPECT_EQ(list.row.getWidth(), 200);
}

TEST(ViewportWidth, NoListReadsTheVisibleWidthItself) {
    for (const auto& [path, code] : synth::test::source_scan::sourceTexts())
        if (code.find("getMaximumVisibleWidth") != std::string::npos && !kScrollOnlyReaders.count(path))
            ADD_FAILURE() << path << ": size a viewport's content through synth::ui::layoutAtVisibleWidth "
                          << "(UI/Layout/ViewportWidth.h); a width read before the new height is set is stale";
}
