// MixerColumnHeaderLayoutTests.cpp (docs/mixer/panel.md#what-the-mixer-shows): every column kind's header (a track
// strip, a bus, Master, Direct) has the same height and starts its name at the same x, so the header row reads as one
// line across the mixer. Master and Direct show their kind mark (speaker, cable) in the colour dot's place; the mark is
// painted, not a control, so it adds no Tab stop. A real off-screen MainComponent.
#include "MixerHeaderTestRig.h"
#include "UI/Mixer/MixerDirectColumn.h"
#include "UI/Mixer/MixerMasterColumn.h"
#include <gtest/gtest.h>

namespace {

using mixer_header_test::HeaderRig;
using synth::ui::MixerColumnHeader;
using KindMark = MixerColumnHeader::KindMark;

struct HeaderKind {
    const char* name;
    juce::Component* column;
    MixerColumnHeader* header;
};

// The name's left edge in its column's own coordinates, so a column inset that drifts is caught too.
int nameXInColumn(const HeaderKind& kind) { return kind.header->getX() + kind.header->getNameLabelForTest().getX(); }

std::vector<HeaderKind> everyColumnKind(HeaderRig& rig) {
    auto& strip = rig.firstColumn();
    auto* bus = rig.busColumn();
    auto* master = rig.panel().getMasterColumnForTest();
    auto* direct = rig.panel().getDirectColumnForTest();
    if (bus == nullptr || master == nullptr || direct == nullptr)
        return {};
    // Direct is only shown while something plays straight into Master; lay it out at a strip's size to measure it.
    if (direct->getBounds().isEmpty())
        direct->setSize(strip.getWidth(), strip.getHeight());
    return {{"track strip", &strip, &strip.getHeaderForTest()},
            {"bus", bus, &bus->getHeaderForTest()},
            {"Master", master, &master->getHeaderForTest()},
            {"Direct", direct, &direct->getHeaderForTest()}};
}

TEST(MixerColumnHeaderLayoutTest, EveryColumnKindSharesTheHeaderHeightAndTheNameX) {
    HeaderRig rig;
    const auto kinds = everyColumnKind(rig);
    ASSERT_EQ(kinds.size(), 4u);
    const auto& track = kinds.front();
    ASSERT_GT(track.header->getHeight(), 0);
    for (const auto& kind : kinds) {
        SCOPED_TRACE(kind.name);
        EXPECT_EQ(kind.header->getHeight(), track.header->getHeight());
        EXPECT_EQ(kind.header->getY(), track.header->getY());
        EXPECT_EQ(nameXInColumn(kind), nameXInColumn(track));
    }
}

TEST(MixerColumnHeaderLayoutTest, MasterAndDirectShowTheirKindMarkWhereATrackShowsItsDot) {
    HeaderRig rig;
    const auto kinds = everyColumnKind(rig);
    ASSERT_EQ(kinds.size(), 4u);
    const auto dotBounds = kinds[0].header->getColourDotForTest().getBounds();
    EXPECT_EQ(kinds[0].header->getKindMarkBoundsForTest(), juce::Rectangle<int>()) << "a track shows its colour";
    EXPECT_EQ(kinds[1].header->getKindMarkBoundsForTest(), juce::Rectangle<int>()) << "a bus shows its colour";
    EXPECT_EQ(kinds[2].header->getKindMark(), KindMark::Master);
    EXPECT_EQ(kinds[3].header->getKindMark(), KindMark::Direct);
    for (size_t i = 2; i < kinds.size(); ++i) {
        SCOPED_TRACE(kinds[i].name);
        EXPECT_EQ(kinds[i].header->getKindMarkBoundsForTest(), dotBounds);
        EXPECT_FALSE(kinds[i].header->getColourDotForTest().isVisible()) << "no colour, so no dot button";
    }
}

TEST(MixerColumnHeaderLayoutTest, AColourReplacesTheKindMarkAndTheNameStaysPut) {
    MixerColumnHeader header;
    header.setSize(180, 24);
    header.setKindMark(KindMark::Master);
    const int nameX = header.getNameLabelForTest().getX();
    EXPECT_FALSE(header.getKindMarkBoundsForTest().isEmpty());
    header.setColour(juce::Colours::red);
    EXPECT_TRUE(header.getKindMarkBoundsForTest().isEmpty());
    EXPECT_EQ(header.getNameLabelForTest().getX(), nameX);
    header.setColour({});
    EXPECT_EQ(header.getNameLabelForTest().getX(), nameX) << "an uncoloured header keeps the dot's slot";
}

// The mark is painted by the header itself: it adds no child, so it is no Tab stop and no screen-reader node.
TEST(MixerColumnHeaderLayoutTest, TheKindMarkAddsNoFocusableChild) {
    MixerColumnHeader plain;
    MixerColumnHeader marked;
    marked.setKindMark(KindMark::Direct);
    EXPECT_EQ(marked.getNumChildComponents(), plain.getNumChildComponents());
}

juce::Image paintHeader(MixerColumnHeader& header) {
    juce::Image image(juce::Image::ARGB, header.getWidth(), header.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    header.paintEntireComponent(g, false);
    return image;
}

TEST(MixerColumnHeaderLayoutTest, TheKindMarkPaintsInAHeaderWithoutAColour) {
    MixerColumnHeader plain;
    plain.setSize(180, 24);
    const auto without = paintHeader(plain);
    for (const auto mark : {KindMark::Master, KindMark::Direct}) {
        SCOPED_TRACE(mark == KindMark::Master ? "speaker" : "cable");
        MixerColumnHeader header;
        header.setSize(180, 24);
        header.setKindMark(mark);
        const auto with = paintHeader(header);
        const auto area = header.getKindMarkBoundsForTest();
        int differing = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                differing += with.getPixelAt(x, y) != without.getPixelAt(x, y) ? 1 : 0;
        EXPECT_GT(differing, 10);
    }
}

} // namespace
