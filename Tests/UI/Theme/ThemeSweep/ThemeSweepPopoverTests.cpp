// ThemeSweepPopoverTests.cpp -- the popovers (the content of a juce::CallOutBox, opened through PopupHost) in every
// built-in theme. A popover's content must paint an opaque themed panel of its own: the call-out's bubble behind it is
// JUCE's translucent dark scheme, so a content that paints nothing showed dark rows on a dark ghost in the light theme
// (the pen's shape flyout). Every content class named in PopoverRegistry.h must be listed here, either swept or
// exempt with a reason; a new popover content that is in neither fails ThemeSweepPopovers.EveryPopoverContentIsListed
// (docs/layout/theming.md, "Theme sweep guard").
#include "../../Layout/PopoverRegistry.h"
#include "../../ModuleViews/EQCompare/FakeEqCompareSource.h"
#include "ThemeSweepSupport.h"
#include "ThemeSweepSurfaces.h"
#include "Transport/TransportService.h"
#include "UI/Assistant/AIChatComponent/UsageCard.h"
#include "UI/Assistant/AIChatComponent/WordReplyBox.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeCard.h"
#include "UI/DrumMachine/DrumIdeasPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutControlPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardControlOptions.h"
#include "UI/ModuleViews/EQKeyList.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/PianoRoll/GrooveFeelPanel.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"
#include "UI/Timeline/MakeASoundPanel.h"
#include "UI/Timeline/MetronomeOptionsPanel.h"
#include "UI/Timeline/MidiDestinationPicker.h"
#include "UI/Timeline/TempoChangeEditor.h"
#include <functional>
#include <gtest/gtest.h>
#include <map>
#include <set>
#include <string>

using namespace synth::test::theme_sweep;
using synth::ui::DrawShape;
using synth::ui::DrawShapeFlyout;

namespace {

struct KnowledgeSweepStore {
    synth::KnowledgeStore store;
};

struct PopoverSurface {
    std::string content;                                    // the class name PopoverRegistry.h gives
    std::function<std::unique_ptr<juce::Component>()> make; // empty for an exempt content
    std::string exemptReason;
};

struct TempoSweepTransport {
    synth::TransportService transport;
};

const std::vector<PopoverSurface>& popoverSurfaces() {
    static const std::vector<PopoverSurface> surfaces = [] {
        std::vector<PopoverSurface> list;
        list.push_back({"DrawShapeFlyout",
                        [] {
                            return std::make_unique<DrawShapeFlyout>(
                                DrawShape::Sine,
                                [](DrawShape shape) { return "Shift+" + juce::String((int)shape + 1); },
                                [](DrawShape) {});
                        },
                        {}});
        list.push_back({"DrumIdeasPanel",
                        [] {
                            synth::ui::DrumIdeasContext ctx;
                            ctx.drumStyle = static_cast<int>(synth::ui::drumideas::Style::House);
                            return std::make_unique<synth::ui::DrumIdeasPanel>([ctx] { return ctx; });
                        },
                        {}});
        list.push_back({"MakeASoundPanel",
                        [] { return std::make_unique<synth::ui::MakeASoundPanel>("Create adds a new track."); },
                        {}});
        list.push_back({"UsageCard",
                        [] {
                            auto summary = synth::UsageSummary::of(true, 7, 30);
                            summary.periodStartIso = "2026-12-01";
                            return std::make_unique<synth::UsageCard>(summary, [] {});
                        },
                        {}});
        list.push_back({"WordReplyBox",
                        [] { return std::make_unique<synth::WordReplyBox>("slow filter sweep", "make it wobble"); },
                        {}});
        list.push_back({"KnowledgeCard",
                        [] {
                            struct Owned
                                : private KnowledgeSweepStore
                                , public synth::ui::KnowledgeCard {
                                Owned()
                                    : synth::ui::KnowledgeCard(store) {}
                            };
                            auto card = std::make_unique<Owned>();
                            card->setSize(synth::ui::KnowledgeCard::kWidth, 320);
                            return card;
                        },
                        {}});
        list.push_back({"TempoChangeEditor",
                        [] {
                            struct Owned
                                : private TempoSweepTransport
                                , public synth::ui::TempoChangeEditor {
                                Owned()
                                    : synth::ui::TempoChangeEditor(transport, 4) {}
                            };
                            return std::make_unique<Owned>();
                        },
                        {}});
        list.push_back({"EQComparePopover", [] { return synth::test::makeComparePopover(); }, {}});
        list.push_back({"EQKeyList", [] { return std::make_unique<synth::ui::EQKeyList>(nullptr); }, {}});
        list.push_back({"GrooveFeelPanel",
                        [] {
                            return std::make_unique<synth::ui::GrooveFeelPanel>(
                                std::vector<synth::ui::GrooveFeelPanel::Source>{
                                    {"Keys: Shuffle", "Off-beats on a 1/8 grid land up to 17% of a step late"},
                                    {"Bass", "Notes snap to its 1/4 grid"}},
                                0, 100);
                        },
                        {}});
        list.push_back({"MetronomeOptionsPanel",
                        [] { return std::make_unique<synth::ui::MetronomeOptionsPanel>(synth::MetronomeOptions{}, 0); },
                        {}});
        list.push_back({"CardLayoutControlPanel",
                        [] {
                            using Panel = synth::ui::CardLayoutControlPanel;
                            auto panel = std::make_unique<Panel>(Panel::Use::Controller);
                            synth::ui::ControlOptions options;
                            options.paramId = "macro1";
                            options.widgetChoices = {synth::CardWidget::Knob, synth::CardWidget::FaderV,
                                                     synth::CardWidget::XYPad, synth::CardWidget::Button};
                            options.widget = synth::CardWidget::XYPad;
                            options.macroKnob = synth::ui::ControlOptions::MacroKnob{0, "Growl", true};
                            options.xyPartner = synth::ui::ControlOptions::XYPartner{{"macro2"}, {"M2"}, 0};
                            options.editsYAxis = false;
                            panel->setOptions(options);
                            return panel;
                        },
                        {}});
        list.push_back(
            {"FormulaPanel",
             [] { return std::make_unique<synth::ui::FormulaPanel>(synth::ui::FormulaSetup{.text = "sin(3*pi*x)*x"}); },
             {}});
        // The same box with a mistake in the text.
        list.push_back(
            {"FormulaPanel",
             [] { return std::make_unique<synth::ui::FormulaPanel>(synth::ui::FormulaSetup{.text = "sin(3*pi*x"}); },
             {}});
        // Not rendered here yet: each needs its own fixture (a graph, a project, a service). They join the sweep one
        // by one; this list only shrinks (an entry that gains a maker moves up).
        for (const char* name :
             {"ColourPickerPopup", "ControlStylePanel", "HostedOutputsPanel", "ModMatrixPicker",
              "CardLayoutOnCardEditor", "KeyPicker", "ActionPickerComponent", "AddControllerPopover", "EQBandTypeMenu",
              "ShapeStackPanel", "StepGridChordPicker", "StepGridRandomizePanel", "juce::ColourSelector",
              "DualIOPerModulePopupContent", "AccountFlowPanel", "MidiDestinationPicker"})
            list.push_back({name, {}, "needs a fixture the sweep does not build yet"});
        // The shape window's variant: a Select row above the shapes, lit.
        list.push_back({"DrawShapeFlyout",
                        [] {
                            auto flyout = std::make_unique<DrawShapeFlyout>(
                                DrawShape::Sine, [](DrawShape shape) { return juce::String((int)shape + 2); },
                                [](DrawShape) {});
                            flyout->setSelectRow({"1", true, [] {}, {}});
                            return flyout;
                        },
                        {}});
        return list;
    }();
    return surfaces;
}

double luminance(juce::Colour c) {
    return 0.2126 * c.getFloatRed() + 0.7152 * c.getFloatGreen() + 0.0722 * c.getFloatBlue();
}

} // namespace

TEST(ThemeSweepPopovers, EveryPopoverContentIsListed) {
    std::set<std::string> listed;
    for (const auto& surface : popoverSurfaces()) {
        listed.insert(surface.content);
        if (!surface.make)
            EXPECT_FALSE(surface.exemptReason.empty()) << surface.content << " is exempt with no reason";
    }
    std::set<std::string> used;
    for (const auto& user : synth::test::popoverUsers())
        for (const auto* content : user.contents)
            used.insert(content);
    for (const auto& content : used)
        EXPECT_TRUE(listed.count(content))
            << content << " opens in a popover but is not in the theme sweep's popover "
            << "list (ThemeSweepPopoverTests.cpp): render it, or exempt it with a reason";
    for (const auto& content : listed)
        EXPECT_TRUE(used.count(content)) << content << " is in the sweep's popover list but no file opens it any more";
}

// The panel is opaque at its corners (inside the rounded ends) and in the middle, is not JUCE's default dark or grey,
// follows the theme (Daylight is light, the rest differ from it), and every row's name and shortcut text read on what
// is drawn behind them (4.5:1, the same bar the text sweep holds Labels to).
TEST(ThemeSweepPopovers, TheShapeFlyoutIsAnOpaqueThemedPanelWithReadableRowsInEveryTheme) {
    juce::MessageManager::getInstance();
    std::map<std::string, std::vector<juce::Colour>> probesByTheme;
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        auto content = popoverSurfaces().front().make();
        env.anchor().addAndMakeVisible(*content);
        auto& flyout = static_cast<DrawShapeFlyout&>(*content);
        const auto image = renderToImage(flyout);
        writeSweepPng("popover-shape-flyout", theme.id, image);

        const int w = flyout.getWidth(), h = flyout.getHeight();
        const std::vector<juce::Point<int>> probes{{5, 5},         {w - 6, 5}, {5, h - 6},
                                                   {w - 6, h - 6}, {w / 2, 1}, {w / 2, h - 5}};
        std::vector<juce::Colour> pixels;
        for (const auto& p : probes) {
            const auto pixel = image.getPixelAt(p.x, p.y);
            pixels.push_back(pixel);
            EXPECT_EQ(pixel.getAlpha(), 255) << theme.id << ": probe at " << p.x << "," << p.y << " is not opaque";
        }
        probesByTheme[theme.id.toStdString()] = pixels;
        // The panel is the theme's window colour, not the call-out's dark scheme.
        EXPECT_EQ(pixels[5], synth::theme::windowBackgroundFor(theme))
            << theme.id; // bottom edge, under no lit row, clear of the text

        for (const auto shape : synth::ui::kAllDrawShapes) {
            auto* row = flyout.getRow(shape);
            ASSERT_NE(row, nullptr);
            // A pixel inside the row, right of the shortcut text: what the text is drawn over (the current row's lit
            // fill included).
            const auto behind = image.getPixelAt(row->getRight() - 4, row->getBounds().getCentreY());
            const auto& colours = theme.colors;
            EXPECT_GE(contrastRatio(colours.textPrimary, behind), kMinTextContrast)
                << theme.id << ": the " << drawShapeName(shape) << " row's name";
            const auto hint = flyout.getCurrentShape() == shape ? colours.textPrimary : colours.textMuted;
            EXPECT_GE(contrastRatio(hint, behind), kMinTextContrast)
                << theme.id << ": the " << drawShapeName(shape) << " row's shortcut";
        }
        content->setLookAndFeel(nullptr);
    }
    // Daylight is the light theme; Obsidian and Neon are dark: the panel follows the theme.
    ASSERT_TRUE(probesByTheme.count("daylight"));
    EXPECT_GT(luminance(probesByTheme["daylight"].front()), 0.6f) << "the light theme's panel is light";
    for (const auto& [id, pixels] : probesByTheme)
        if (id != "daylight" && id.find('@') == std::string::npos) // a Depth variant of Daylight is Daylight
            EXPECT_NE(pixels.front(), probesByTheme["daylight"].front()) << id << ": the panel never reached the theme";
}

// Regression test for FRO1560: the lit genre chip is an accent wash with an accent border in every theme: its fill
// differs from the plain chips', its name reads on that fill (4.5:1) and its border is closer to the accent than the
// plain chips' border.
TEST(ThemeSweepPopovers, TheLitGenreChipReadsAndShowsItsAccentBorderInEveryTheme) {
    juce::MessageManager::getInstance();
    const auto distance = [](juce::Colour a, juce::Colour b) {
        return std::abs(a.getFloatRed() - b.getFloatRed()) + std::abs(a.getFloatGreen() - b.getFloatGreen()) +
               std::abs(a.getFloatBlue() - b.getFloatBlue());
    };
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        auto content = popoverSurfaces().at(1).make();
        ASSERT_EQ(popoverSurfaces().at(1).content, "DrumIdeasPanel");
        env.anchor().addAndMakeVisible(*content);
        auto& panel = static_cast<synth::ui::DrumIdeasPanel&>(*content);
        using synth::ui::drumideas::Style;
        ASSERT_EQ(panel.getSelectedStyle(), static_cast<int>(Style::House)) << "the stored genre opens lit";
        const auto image = renderToImage(panel);
        writeSweepPng("popover-drum-ideas", theme.id, image);
        const auto& lit = panel.getStarterChip(Style::House);
        const auto& plain = panel.getStarterChip(Style::Techno);
        const auto fillOf = [&](const juce::Component& chip) {
            return image.getPixelAt(chip.getX() + 8, chip.getBounds().getCentreY());
        };
        const auto borderOf = [&](const juce::Component& chip) {
            return image.getPixelAt(chip.getX(), chip.getBounds().getCentreY());
        };
        EXPECT_GT(distance(fillOf(lit), fillOf(plain)), 0.02f) << theme.id << ": the wash shows";
        EXPECT_GE(contrastRatio(theme.colors.textPrimary, fillOf(lit)), kMinTextContrast) << theme.id;
        EXPECT_LT(distance(borderOf(lit), theme.colors.accent), distance(borderOf(plain), theme.colors.accent))
            << theme.id << ": the border is the accent";
        content->setLookAndFeel(nullptr);
    }
}

// A control's options (Edit Layout) and a Macros controller's settings are the theme's own opaque panel, and the
// captions read on it.
TEST(ThemeSweepPopovers, TheControlPanelIsAnOpaqueThemedPanelWithReadableCaptionsInEveryTheme) {
    juce::MessageManager::getInstance();
    const auto& surfaces = popoverSurfaces();
    const auto entry = std::find_if(surfaces.begin(), surfaces.end(),
                                    [](const auto& s) { return s.content == "CardLayoutControlPanel"; });
    ASSERT_NE(entry, surfaces.end());
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        auto panel = entry->make();
        env.anchor().addAndMakeVisible(*panel);
        const auto image = renderToImage(*panel);
        writeSweepPng("popover-control-panel", theme.id, image);
        const auto behind = image.getPixelAt(panel->getWidth() - 5, panel->getHeight() / 2);
        EXPECT_EQ(behind, synth::theme::windowBackgroundFor(theme)) << theme.id;
        int captions = 0;
        for (auto* child : panel->getChildren())
            if (auto* caption = dynamic_cast<juce::Label*>(child); caption != nullptr && caption->isVisible()) {
                ++captions;
                EXPECT_GE(contrastRatio(caption->findColour(juce::Label::textColourId), behind), kMinTextContrast)
                    << theme.id << ": " << caption->getText();
            }
        EXPECT_GE(captions, 4);
        panel->setLookAndFeel(nullptr);
    }
}

// The EQ window's key list is opaque and follows the theme, and its words, the window's hint line (muted, on the same
// window colour) and the "All keys" link all read there.
TEST(ThemeSweepPopovers, TheEqKeyListAndHintLineReadInEveryTheme) {
    juce::MessageManager::getInstance();
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        synth::ui::EQKeyList list(nullptr);
        env.anchor().addAndMakeVisible(list);
        const auto image = renderToImage(list);
        writeSweepPng("popover-eq-keys", theme.id, image);
        const auto background = synth::theme::windowBackgroundFor(theme);
        EXPECT_EQ(image.getPixelAt(list.getWidth() / 2, list.getHeight() - 5), background) << theme.id;
        EXPECT_GE(contrastRatio(theme.colors.textMuted, background), kMinTextContrast) << theme.id;
        EXPECT_GE(contrastRatio(theme.colors.textPrimary, theme.colors.surfaceHi), kMinTextContrast) << theme.id;
        EXPECT_GE(contrastRatio(theme.colors.accent, background), 3.0) << theme.id << ": the bold link";
        list.setLookAndFeel(nullptr);
    }
}
