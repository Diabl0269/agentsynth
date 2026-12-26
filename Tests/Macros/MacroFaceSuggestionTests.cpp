// MacroFaceSuggestionTests.cpp
//
// The first face Edit Layout suggests (Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceSuggestion.cpp): which of a
// macro's controls it takes, how it groups them, and how each arrangement places them.
// docs/macros/custom-module-design.md.

#include "MacroFaceRig.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/EdgeResizeHandle.h"

using namespace macro_face_test;

namespace {

const juce::String kOsc2 = "aaaaaaaa-0000-4000-8000-000000000011";
const juce::String kDist = "aaaaaaaa-0000-4000-8000-000000000012";

/** The controls the face shows now, by the name the eye reads: the hidden half of a Rate and its Sync button are not
 *  places of their own. */
juce::StringArray places(FaceRig& rig) {
    juce::StringArray out;
    for (const auto& item : rig.card()->getCardBody()->getPlan().items)
        if (item.param != nullptr && item.shown && !item.sync)
            out.add(item.captionText());
    return out;
}

struct Group {
    juce::String title;
    juce::StringArray controls;
    juce::Rectangle<int> header;
    int top = 0;
};

std::vector<Group> groups(FaceRig& rig) {
    std::vector<Group> out;
    const auto& plan = rig.card()->getCardBody()->getPlan();
    for (const auto& section : plan.sections) {
        Group group;
        group.title = section.title.value_or(juce::String());
        if (section.header != nullptr)
            group.header = section.header->getBounds();
        group.top = section.cellTop;
        for (int i : section.items)
            if (const auto& item = plan.items[(size_t)i]; item.shown && !item.sync)
                group.controls.add(item.captionText());
        out.push_back(group);
    }
    return out;
}

juce::StringArray titles(FaceRig& rig) {
    juce::StringArray out;
    for (const auto& group : groups(rig))
        out.add(group.title);
    return out;
}

void setSync(juce::var& project, bool on) { project["nodes"][2]["params"].getDynamicObject()->setProperty("mode", on); }

synth::ui::CardSegmentedSwitch& arrangeSwitch(FaceRig& rig) {
    return rig.onCard()->getEditBarForTest().getArrangeSwitch();
}

void pressKey(juce::Component& target, int code) { target.keyPressed(juce::KeyPress(code)); }

} // namespace

TEST(MacroFaceSuggestion, WobbleBassOpensInTitledColumnsWithItsOwnKnobsAcrossTheTop) {
    FaceRig rig(kWobbleBass);
    ASSERT_NE(rig.open(), nullptr);
    const auto shown = groups(rig);
    ASSERT_EQ(shown.size(), 4u);
    EXPECT_EQ(titles(rig), juce::StringArray({"", "Oscillator", "Filter", "LFO"}));
    EXPECT_EQ(shown[0].controls.size(), 2);
    EXPECT_EQ(shown[1].controls, juce::StringArray({"Waveform", "Octave", "Coarse", "Fine"}));
    EXPECT_EQ(shown[2].controls, juce::StringArray({"Type", "Cutoff", "Resonance"}));
    EXPECT_EQ(shown[3].controls, juce::StringArray({"Shape", "Rate", "Bipolar"}));
    EXPECT_EQ(places(rig).size(), synth::ui::kSuggestedControls) << "the Rate and its Sync button take one place";
    // Side by side: one title line, left to right, under the macro's own knobs.
    EXPECT_EQ(shown[1].header.getY(), shown[2].header.getY());
    EXPECT_EQ(shown[2].header.getY(), shown[3].header.getY());
    EXPECT_LT(shown[1].header.getRight(), shown[2].header.getX());
    EXPECT_LT(shown[2].header.getRight(), shown[3].header.getX());
    EXPECT_LT(shown[0].top, shown[1].header.getY());
}

TEST(MacroFaceSuggestion, OneRateWithItsSyncButtonWhateverSyncIs) {
    for (const bool sync : {true, false}) {
        FaceRig rig(kWobbleBass, [sync](juce::var& project) { setSync(project, sync); });
        ASSERT_NE(rig.open(), nullptr);
        const auto shown = places(rig);
        EXPECT_EQ(std::count(shown.begin(), shown.end(), juce::String("Rate")), 1) << "sync " << sync;
        EXPECT_LT(shown.indexOf("Rate"), shown.indexOf("Bipolar")) << "the main control goes ahead of the switches";
        const auto& plan = rig.card()->getCardBody()->getPlan();
        const auto item = [&plan](const char* id) {
            for (const auto& i : plan.items)
                if (i.param != nullptr && i.param->paramID == id)
                    return &i;
            return static_cast<const synth::CardBodyItem*>(nullptr);
        };
        ASSERT_NE(item("rateHz"), nullptr);
        ASSERT_NE(item("rateSync"), nullptr);
        ASSERT_NE(item("mode"), nullptr) << "the LFO's own Sync button comes along";
        EXPECT_TRUE(item("rateHz")->when.has_value());
        EXPECT_TRUE(item("rateSync")->when.has_value());
        EXPECT_EQ(item("rateHz")->widget->isVisible(), !sync);
        EXPECT_EQ(item("rateSync")->widget->isVisible(), sync);
        ASSERT_NE(item("mode")->widget, nullptr);
        EXPECT_TRUE(item("mode")->widget->isVisible());
        // It stands in the Rate's caption, not in a cell of its own.
        EXPECT_LT(item("mode")->widget->getBottom(), item(sync ? "rateSync" : "rateHz")->widget->getBottom());
    }
}

// With the LFO's Shape taken off, the Rate led its group and its box, taller by the Sync button, ran through the title.
TEST(MacroFaceSuggestion, NoBoxRunsThroughAGroupsTitleWhicheverControlLeads) {
    FaceRig rig(kWobbleBass);
    ASSERT_NE(rig.open(), nullptr);
    juce::String lead;
    for (const auto& item : rig.card()->getCardBody()->getPlan().items)
        if (item.shown && item.captionText() == "Shape")
            lead = item.key();
    ASSERT_TRUE(lead.isNotEmpty());
    ASSERT_TRUE(rig.remove(lead));
    rig.onCard()->finishMotionForTest();
    rig.onCard()->runQueuedSyncForTest();
    ASSERT_EQ(groups(rig).back().controls[0], "Rate");
    for (const bool rows : {false, true}) {
        SCOPED_TRACE(rows ? "rows" : "columns");
        if (rows)
            pressKey(arrangeSwitch(rig), juce::KeyPress::leftKey);
        const auto& plan = rig.card()->getCardBody()->getPlan();
        for (const auto& section : plan.sections)
            for (int i : section.items) {
                const auto& item = plan.items[(size_t)i];
                auto* outline = rig.onCard()->getOutlineForTest(item.key());
                if (section.header == nullptr || !item.shown || outline == nullptr || outline->isPassThrough())
                    continue;
                // The title is one line of small capitals, 4 px either side of its middle.
                const auto box =
                    rig.card()->getLocalArea(outline, outline->getOutlineArea().getSmallestIntegerContainer());
                EXPECT_GE(box.getY(), section.header->getBounds().getCentreY() + 5) << item.captionText();
            }
    }
}

TEST(MacroFaceSuggestion, OneModuleHasNoTitleAndNoSwitch) {
    FaceRig rig(kWobbleBass, [](juce::var& project) { dropMembers(project, {kFilter, kLfo, kBank}); });
    ASSERT_NE(rig.open(), nullptr);
    EXPECT_EQ(titles(rig), juce::StringArray({""}));
    EXPECT_FALSE(arrangeSwitch(rig).isVisible());
    EXPECT_EQ(rig.card()->getWidth(), synth::LayoutUtil::kSingleWidth);
}

TEST(MacroFaceSuggestion, FiveModulesShareTheTwelvePlacesUnderFiveTitles) {
    FaceRig rig(kWobbleBass, [](juce::var& project) {
        addMember(project, 11, "Oscillator", kOsc2, 200);
        addMember(project, 12, "Distortion", kDist, 700);
    });
    ASSERT_NE(rig.open(), nullptr);
    EXPECT_EQ(places(rig).size(), synth::ui::kSuggestedControls);
    auto named = titles(rig);
    EXPECT_EQ(named.size(), 6);
    for (const auto* title : {"Oscillator", "Oscillator 2", "Filter", "LFO", "Distortion"})
        EXPECT_TRUE(named.contains(title)) << title;
    for (const auto& group : groups(rig))
        EXPECT_EQ(group.controls.size(), 2) << group.title;
}

TEST(MacroFaceSuggestion, TheSwitchGoesToRowsAndBackAsOneUndoStepEach) {
    FaceRig rig(kWobbleBass);
    ASSERT_NE(rig.open(), nullptr);
    ASSERT_TRUE(arrangeSwitch(rig).isVisible());
    EXPECT_EQ(arrangeSwitch(rig).getSelectedIndex(), 1) << "it opens as columns";
    const auto width = rig.card()->getWidth();
    const auto before = places(rig);

    pressKey(arrangeSwitch(rig), juce::KeyPress::leftKey);
    rig.onCard()->runQueuedSyncForTest();
    auto shown = groups(rig);
    ASSERT_EQ(shown.size(), 4u);
    EXPECT_LT(shown[1].header.getY(), shown[2].header.getY());
    EXPECT_LT(shown[2].header.getY(), shown[3].header.getY());
    EXPECT_EQ(places(rig), before);
    EXPECT_EQ(rig.card()->getWidth(), width);
    EXPECT_EQ(arrangeSwitch(rig).getSelectedIndex(), 0);

    pressKey(arrangeSwitch(rig), juce::KeyPress::rightKey);
    rig.onCard()->runQueuedSyncForTest();
    EXPECT_EQ(arrangeSwitch(rig).getSelectedIndex(), 1);
    EXPECT_EQ(groups(rig)[1].header.getY(), groups(rig)[2].header.getY());

    ASSERT_TRUE(rig.undoOnce());
    EXPECT_EQ(arrangeSwitch(rig).getSelectedIndex(), 0) << "undo brings the rows back and lights them";
    ASSERT_TRUE(rig.undoOnce());
    EXPECT_EQ(arrangeSwitch(rig).getSelectedIndex(), 1);
    EXPECT_FALSE(rig.undo.canUndo());
}

TEST(MacroFaceSuggestion, SpaceOnTheSwitchAndTheEdgeIsLeftForPlayAndStop) {
    FaceRig rig(kWobbleBass);
    ASSERT_NE(rig.open(), nullptr);
    const juce::KeyPress space(juce::KeyPress::spaceKey, juce::ModifierKeys::noModifiers, ' ');
    EXPECT_FALSE(arrangeSwitch(rig).keyPressed(space));
    EXPECT_FALSE(rig.onCard()->getWidthHandleForTest()->keyPressed(space));
    EXPECT_EQ(arrangeSwitch(rig).getSelectedIndex(), 1);
    EXPECT_TRUE(arrangeSwitch(rig).getWantsKeyboardFocus());
}

TEST(MacroFaceSuggestion, TheSwitchNeverBringsBackARemovedControl) {
    FaceRig rig(kWobbleBass);
    ASSERT_NE(rig.open(), nullptr);
    ASSERT_TRUE(rig.remove(FaceRig::key(kFilter, "resonance")));
    rig.onCard()->runQueuedSyncForTest();
    EXPECT_EQ(arrangeSwitch(rig).getSelectedIndex(), 1) << "a removal is not a new arrangement";
    pressKey(arrangeSwitch(rig), juce::KeyPress::leftKey);
    rig.onCard()->runQueuedSyncForTest();
    EXPECT_FALSE(places(rig).contains("Resonance"));
    EXPECT_EQ(places(rig).size(), synth::ui::kSuggestedControls - 1);
}

TEST(MacroFaceSuggestion, ASavedFaceIsNotRearrangedAndLightsNeitherSide) {
    FaceRig rig(true);
    const auto before = rig.macro().face->layout;
    ASSERT_NE(rig.open(), nullptr);
    EXPECT_EQ(rig.macro().face->layout, before);
    ASSERT_TRUE(arrangeSwitch(rig).isVisible());
    EXPECT_EQ(arrangeSwitch(rig).getSelectedIndex(), -1);
    pressKey(arrangeSwitch(rig), juce::KeyPress::rightKey);
    rig.onCard()->runQueuedSyncForTest();
    EXPECT_NE(rig.macro().face->layout, before);
    EXPECT_GE(arrangeSwitch(rig).getSelectedIndex(), 0);
    ASSERT_TRUE(rig.undoOnce());
    EXPECT_EQ(rig.macro().face->layout, before);
}

TEST(MacroFaceSuggestion, ColumnsStackOnANarrowCardAndOpenUpWithTheWidth) {
    for (const double step : {1.0, 1.5, 2.0, 2.5}) {
        FaceRig rig(kWobbleBass);
        ASSERT_NE(rig.open(), nullptr);
        auto face = *rig.macro().previewFace;
        face.widthStep = step;
        rig.editor.getMacroController().setMacroFace(rig.macroId, face);
        rig.onCard()->runQueuedSyncForTest();
        const auto shown = groups(rig);
        const bool second = shown[1].header.getY() == shown[2].header.getY();
        const bool third = shown[1].header.getY() == shown[3].header.getY();
        EXPECT_EQ(second, step > 1.0) << step;
        EXPECT_EQ(third, step >= 2.0) << step;
        // Every control stays inside the card and off the others.
        std::vector<juce::Rectangle<int>> boxes;
        for (const auto& item : rig.card()->getCardBody()->getPlan().items)
            if (item.widget != nullptr && item.widget->isVisible() && !item.sync)
                boxes.push_back(item.widget->getBounds());
        // However wide its place, a knob's caption stands over its dial and a pill is as wide as its word.
        for (const auto& item : rig.card()->getCardBody()->getPlan().items) {
            if (!item.shown || item.sync || item.widget == nullptr)
                continue;
            if (const auto* label = dynamic_cast<juce::Label*>(item.label);
                label != nullptr && item.kind == synth::CardBodyItem::Kind::Knob) {
                EXPECT_EQ(label->getJustificationType().getFlags(), juce::Justification::centred) << item.captionText();
                if (item.captionText() != "Rate") // its caption shares the width with its Sync button
                    EXPECT_NEAR(label->getBounds().getCentreX(), item.widget->getBounds().getCentreX(), 1) << step;
            }
            if (item.pill)
                EXPECT_EQ(item.widget->getWidth(), synth::theme::AppLookAndFeel::togglePillWidth(item.captionText()))
                    << step;
        }
        for (size_t i = 0; i < boxes.size(); ++i) {
            EXPECT_TRUE(rig.card()->getLocalBounds().contains(boxes[i])) << step << " " << boxes[i].toString();
            for (size_t j = i + 1; j < boxes.size(); ++j)
                EXPECT_FALSE(boxes[i].intersects(boxes[j])) << step;
        }
        if (auto dir = juce::SystemStats::getEnvironmentVariable("FACE_PNG", {}); dir.isNotEmpty()) {
            for (const bool rows : {false, true}) {
                if (rows)
                    pressKey(arrangeSwitch(rig), juce::KeyPress::leftKey);
                rig.onCard()->runQueuedSyncForTest();
                const auto area = rig.onCard()->getBounds().expanded(30);
                const auto image = rig.editor.createComponentSnapshot(
                    rig.editor.getLocalArea(rig.onCard()->getParentComponent(), area), true, 1.0f);
                juce::PNGImageFormat png;
                juce::File out(dir + "/face-" + juce::String(step) + (rows ? "-rows" : "-cols") + ".png");
                out.deleteFile();
                juce::FileOutputStream stream(out);
                png.writeImageToStream(image, stream);
            }
        }
    }
}
