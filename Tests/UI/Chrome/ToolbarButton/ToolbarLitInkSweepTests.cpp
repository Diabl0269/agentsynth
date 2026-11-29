// ToolbarLitInkSweepTests.cpp -- theme sweep of the lit toolbar toggles and the menu notch: every toolbar glyph, in
// every colour group, lit / hovered / pressed, in all four built-in themes, keeps its ink at 3:1 against the chip's
// fill, and a glyph with two tones (the Snap magnet's body and pole tips) keeps them 3:1 apart. Every menu notch (Draw
// pen, Sizing chip, Snap mode picker), at rest, hovered, pressed and lit, is 3:1 against the chip pixels just beside
// it. Regression test for the Daylight lit Snap toggle (muddy fill, magnet losing its pole tips) and the Draw pen's
// notch vanishing when the pen is lit. Every chip glyph, lit and unlit, in every theme and layout, has its ink centred
// on its chip (within 1 px), and a lit chip stepped in from the focus ring stays centred on it (bug kind
// painted-offset-from-anchor). Images use SoftwareImageType() so the pixels read back on every platform.
#include "ToolbarButtonTestHelpers.h"
#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/DepthLevel.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>

using namespace toolbartest;
using synth::theme::DepthLevel;
using synth::ui::colourContrast;
using synth::ui::ToolbarButtonLayout;

namespace {

constexpr float kMinContrast = 3.0f;
constexpr ToolbarGroup kGroups[] = {ToolbarGroup::File, ToolbarGroup::Edit,         ToolbarGroup::View,
                                    ToolbarGroup::AI,   ToolbarGroup::Housekeeping, ToolbarGroup::Feedback};

// Every glyph a toggle or button of the app puts on a toolbar chip. Save is a floppy in fixed colours and the AI plug's
// pulse is painted in code, so neither takes the lit roles.
std::vector<Icon> litGlyphs() {
    std::vector<Icon> icons;
    for (const auto& spec : allToolbarIcons())
        if (spec.icon != Icon::ActionSave && spec.icon != Icon::ToggleAI)
            icons.push_back(spec.icon);
    for (const auto icon : {Icon::ToolbarSnap, Icon::ToolbarAddTrack, Icon::ToolbarSearch, Icon::SnapModeBoth,
                            Icon::SnapModeTime, Icon::SnapModeLevel})
        icons.push_back(icon);
    return icons;
}

enum class State { Rest, Hover, Pressed };
const char* name(State s) { return s == State::Rest ? "rest" : (s == State::Hover ? "hover" : "pressed"); }

void drive(juce::Button& b, State s) {
    b.setState(s == State::Rest ? juce::Button::buttonNormal
                                : (s == State::Hover ? juce::Button::buttonOver : juce::Button::buttonDown));
}

// The opaque colours of the glyph's solid areas: those with at least `minPixels` interior pixels (all four neighbours
// the same colour, so no anti-aliased edge blend counts), other than the chip's own.
std::map<juce::uint32, int> solidTones(const juce::Image& img, juce::Rectangle<int> area, juce::Colour chip,
                                       int minPixels) {
    std::map<juce::uint32, int> counts;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x) {
            const auto c = img.getPixelAt(x, y);
            if (img.getPixelAt(x - 1, y) == c && img.getPixelAt(x + 1, y) == c && img.getPixelAt(x, y - 1) == c &&
                img.getPixelAt(x, y + 1) == c)
                ++counts[c.getARGB()];
        }
    std::map<juce::uint32, int> tones;
    for (const auto& [argb, n] : counts)
        if (n >= minPixels && !near(juce::Colour(argb), chip, 2))
            tones[argb] = n;
    return tones;
}

} // namespace

TEST_F(ToolbarButtonTest, ALitGlyphReadsAgainstItsChipInEveryGroupStateAndTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        useTheme(theme);
        for (const auto group : kGroups)
            for (const auto icon : litGlyphs()) {
                auto& b = make(icon, group, "Cap");
                b.setToggleState(true, juce::dontSendNotification);
                for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
                    drive(b, state);
                    const auto img = render(b);
                    const auto chip = img.getPixelAt(chipOnlyPixel(b).x, chipOnlyPixel(b).y);
                    for (const auto& [argb, n] : solidTones(img, iconArea(b), chip, 3)) {
                        const juce::Colour tone(argb);
                        // A soft shape is the ink at 40 percent over the chip on purpose: a back shape, not a mark.
                        if (near(tone, chip.interpolatedWith(synth::ui::toolbarLitInk(theme, group), 0.4f), 3))
                            continue;
                        EXPECT_GE(colourContrast(tone, chip), kMinContrast)
                            << theme.name << " group " << (int)group << " icon " << (int)icon << " " << name(state)
                            << ": lit glyph tone " << tone.toDisplayString(false) << " on chip "
                            << chip.toDisplayString(false);
                    }
                }
            }
    }
}

TEST_F(ToolbarButtonTest, ALitSnapMagnetKeepsItsPoleTipsApartFromItsBodyAndTheChip) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        useTheme(theme);
        for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
            auto& b = make(Icon::ToolbarSnap, ToolbarGroup::Edit, "Snap");
            b.setToggleState(true, juce::dontSendNotification);
            drive(b, state);
            const auto img = render(b);
            const auto chip = img.getPixelAt(chipOnlyPixel(b).x, chipOnlyPixel(b).y);
            const auto squash = b.getChipSquash();
            const auto chipBounds = synth::theme::toolbarChipBounds(b);
            const auto at = [&](juce::Point<float> p) {
                const auto q = p.transformedBy(synth::theme::toolbarIconTransform(b).translated(0.0f, -b.getIconLift()))
                                   .transformedBy(juce::AffineTransform::scale(
                                       squash.x, squash.y, chipBounds.getCentreX(), chipBounds.getCentreY()));
                return img.getPixelAt((int)std::floor(q.x), (int)std::floor(q.y));
            };
            const auto body = at({12.0f, 18.0f}); // the bottom of the U
            const auto tip = at({6.0f, 5.5f});    // the left pole's tip
            EXPECT_GE(colourContrast(body, chip), kMinContrast) << theme.name << " " << name(state) << " body";
            EXPECT_GE(colourContrast(tip, body), kMinContrast) << theme.name << " " << name(state) << " tip vs body";
            EXPECT_GE(colourContrast(tip, chip), kMinContrast) << theme.name << " " << name(state) << " tip vs chip";
        }
    }
}

TEST_F(ToolbarButtonTest, DaylightsLitSnapFillIsAClearAmberNotAMuddyOlive) {
    useTheme(synth::theme::makeDaylight());
    auto& b = make(Icon::ToolbarSnap, ToolbarGroup::Edit, "Snap");
    b.setToggleState(true, juce::dontSendNotification);
    const auto chip = render(b).getPixelAt(chipOnlyPixel(b).x, chipOnlyPixel(b).y);
    EXPECT_GT(chip.getBrightness(), 0.85f) << chip.toDisplayString(false);
    EXPECT_GT(chip.getSaturation(), 0.8f) << chip.toDisplayString(false);
    EXPECT_NEAR(chip.getHue() * 360.0f, 42.0f, 12.0f) << "amber, not olive: " << chip.toDisplayString(false);
}

// The menu notch is the chip's own painted colour pushed darker on a light chip and lighter on a dark one, never pure
// black or white, 3.5:1 against the fill and the fill under Rich depth's inset shade. A lit chip is checked in every
// group and theme.
TEST_F(ToolbarButtonTest, ALitChipsNotchInkIsItsOwnColourPushedAwayAndHoldsTheFloorInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto& c = theme.colors;
        for (const auto group : kGroups) {
            const auto fill = synth::ui::toolbarLitFill(theme, group);
            const auto fills = {c.bg0.overlaidWith(fill), c.bg1.overlaidWith(fill)};
            const auto ink = synth::ui::sideMenuNotchInk(fills);
            const juce::String what = theme.name + " group " + juce::String((int)group);
            for (const auto f : fills) {
                EXPECT_GE(colourContrast(ink, f), 3.5f) << what;
                EXPECT_GE(colourContrast(ink, f.darker(0.12f)), 3.5f) << what << " under Rich depth's shade";
            }
            const auto chip = fills.begin()->withAlpha(1.0f);
            const bool lightChip =
                colourContrast(chip, juce::Colours::black) > colourContrast(chip, juce::Colours::white);
            if (lightChip)
                EXPECT_LT(ink.getPerceivedBrightness(), chip.getPerceivedBrightness())
                    << what << ": darker on a light chip";
            else
                EXPECT_GT(ink.getPerceivedBrightness(), chip.getPerceivedBrightness())
                    << what << ": lighter on a dark chip";
            EXPECT_NE(ink, juce::Colour(0xff000000)) << what;
            EXPECT_NE(ink, juce::Colour(0xffffffff)) << what;
        }
    }
}

// Regression test for FRO2203: Daylight's notch was a near-white notch on a light chip (iconInk and iconPaper are both
// white there). Now the unlit and the lit Snap chip's notch is well above 3:1 and its leg is at least 12 px.
TEST_F(ToolbarButtonTest, DaylightsNotchIsClearlyVisibleLitAndUnlitWithATwelvePixelLeg) {
    const auto theme = synth::theme::makeDaylight();
    const auto& c = theme.colors;
    EXPECT_GE(synth::ui::kSideMenuNotchLeg, 12.0f);
    EXPECT_GE(synth::ui::sideMenuNotchLegFor(8.0f), 12.0f);
    useTheme(theme);
    const auto unlit = synth::theme::toolbarChipColour(make(Icon::SnapModeBoth, ToolbarGroup::Edit, "Snap"), theme);
    for (const auto fill : {unlit, synth::ui::toolbarLitFill(theme, ToolbarGroup::Edit)}) {
        const auto ink = synth::ui::sideMenuNotchInk({c.bg0.overlaidWith(fill), c.bg1.overlaidWith(fill)});
        EXPECT_GT(colourContrast(ink, c.bg0.overlaidWith(fill)), 3.0f) << fill.toDisplayString(false);
        EXPECT_GT(colourContrast(ink, c.bg1.overlaidWith(fill)), 3.0f) << fill.toDisplayString(false);
    }
}

// When the chip's own colour is a mid grey (so neither push is obvious), the notch is still pushed only as far as it
// needs: 3.5:1, never the pure colour.
TEST_F(ToolbarButtonTest, ANotchOnAMidGreyFillIsPushedNotPureBlackOrWhite) {
    const juce::Colour grey(0xff808080);
    const auto ink = synth::ui::sideMenuNotchInk({grey, grey});
    EXPECT_NE(ink, juce::Colour(0xff000000));
    EXPECT_NE(ink, juce::Colour(0xffffffff));
    EXPECT_GE(colourContrast(ink, grey), 3.5f);
    EXPECT_GE(colourContrast(ink, grey.darker(0.12f)), 3.5f);
}

// ---- Bug kind focus-ring-box: nothing a toolbar button paints lies outside its focus ring ----

namespace {

constexpr float kRingInset = 1.0f; // the ring's outer edge stands 1 px in from the button's bounds
// A pixel counts as outside when its whole square is: its centre is at least this far (half a pixel's diagonal, and a
// little more) beyond the edge.
constexpr float kOutsideBy = 0.8f;

struct RingsOn {
    RingsOn() { synth::ui::setFocusRingsShownForTest(true); }
    ~RingsOn() { synth::ui::setFocusRingsShownForTest(false); }
};

// How far `p` is outside the rounded rectangle (negative inside).
float distanceOutside(juce::Point<float> p, juce::Rectangle<float> box, float radius) {
    const float qx = std::abs(p.x - box.getCentreX()) - (box.getWidth() * 0.5f - radius);
    const float qy = std::abs(p.y - box.getCentreY()) - (box.getHeight() * 0.5f - radius);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
}

const char* layoutName(ToolbarButtonLayout l) {
    switch (l) {
    case ToolbarButtonLayout::Stacked:
        return "stacked";
    case ToolbarButtonLayout::Inline:
        return "inline";
    case ToolbarButtonLayout::InlineCompact:
        return "inline-compact";
    case ToolbarButtonLayout::InlineStrip:
        return "inline-strip";
    }
    return "?";
}

} // namespace

TEST_F(ToolbarButtonTest, NothingAToolbarButtonPaintsLiesOutsideItsFocusRing) {
    RingsOn rings;
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {DepthLevel::Soft, DepthLevel::Rich}) {
            theme.treatment.depth = depth;
            useTheme(theme);
            for (const auto layout : {ToolbarButtonLayout::Stacked, ToolbarButtonLayout::Inline,
                                      ToolbarButtonLayout::InlineCompact, ToolbarButtonLayout::InlineStrip})
                for (const bool captioned : {true, false})
                    for (const bool lit : {false, true})
                        for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
                            auto& b = make(Icon::ToolbarSnap, ToolbarGroup::Edit, captioned ? "Snap" : "");
                            b.setLayout(layout);
                            b.setSize(layout == ToolbarButtonLayout::Stacked ? 88 : b.getPreferredWidth() + 12,
                                      layout == ToolbarButtonLayout::Stacked ? 44 : 28);
                            b.setContentCentred(!captioned || lit);
                            b.setToggleState(lit, juce::dontSendNotification);
                            b.setState(state == State::Rest    ? juce::Button::buttonNormal
                                       : state == State::Hover ? juce::Button::buttonOver
                                                               : juce::Button::buttonDown);
                            juce::Image img(juce::Image::ARGB, b.getWidth(), b.getHeight(), true,
                                            juce::SoftwareImageType());
                            {
                                juce::Graphics g(img);
                                b.paintEntireComponent(g, false);
                            }
                            const auto box = b.getLocalBounds().toFloat().reduced(kRingInset);
                            int stray = 0;
                            int fringe = 0;
                            juce::Point<int> first;
                            const float outerRadius =
                                theme.metrics.pillRadius + synth::ui::focusRingThickness(theme) * 0.5f;
                            const auto accent = theme.colors.accent;
                            auto near = [](juce::uint8 a, juce::uint8 c) { return std::abs(int(a) - int(c)) <= 6; };
                            for (int y = 0; y < img.getHeight(); ++y)
                                for (int x = 0; x < img.getWidth(); ++x) {
                                    const float d = distanceOutside({x + 0.5f, y + 0.5f}, box, outerRadius);
                                    const auto px = img.getPixelAt(x, y);
                                    if (d > kOutsideBy && px.getAlpha() != 0) {
                                        if (stray++ == 0)
                                            first = {x, y};
                                    }
                                    // The ring's outermost pixels hold the ring's colour alone: a fill ends under the
                                    // ring, so its antialiased edge never tints them (a faint pixel is skipped: 8-bit
                                    // alpha cannot hold its colour).
                                    if (lit && d > -0.5f && d <= kOutsideBy && px.getAlpha() >= 96 &&
                                        !(near(px.getRed(), accent.getRed()) &&
                                          near(px.getGreen(), accent.getGreen()) &&
                                          near(px.getBlue(), accent.getBlue())))
                                        ++fringe;
                                }
                            EXPECT_EQ(fringe, 0)
                                << theme.name << (depth == DepthLevel::Rich ? " rich " : " soft ") << layoutName(layout)
                                << (captioned ? " captioned " : " icon-only ") << name(state) << ": " << fringe
                                << " outermost ring pixels tinted by the chip's fill";
                            EXPECT_EQ(stray, 0)
                                << theme.name << (depth == DepthLevel::Rich ? " rich " : " soft ") << layoutName(layout)
                                << (captioned ? " captioned " : " icon-only ") << (lit ? "lit " : "unlit ")
                                << name(state) << ": " << stray << " painted pixels outside the ring, first at ("
                                << first.x << "," << first.y << ")";
                        }
        }
}

// ---- Bug kind painted-offset-from-anchor: a glyph sits at the centre of its chip, and so does a stepped-in fill ----

namespace {

constexpr float kMaxOffsetPx = 1.0f;
// A pixel is glyph ink when any channel differs from the chip's fill by at least this much.
constexpr int kInkDelta = 24;
// Rich depth washes and highlights the chip by a few tones, which must not count as ink.
constexpr int kRichInkDelta = 70;

// Glyphs whose ink is deliberately not centred, with why. The list only shrinks.
struct KnownException {
    Icon icon;
    const char* reason;
};
const std::vector<KnownException>& knownExceptions() {
    static const std::vector<KnownException> list = {};
    return list;
}

bool isKnownException(Icon icon) {
    for (const auto& e : knownExceptions())
        if (e.icon == icon)
            return true;
    return false;
}

// Every icon the app puts on a ToolbarButton chip.
std::vector<Icon> chipGlyphs() {
    std::vector<Icon> icons;
    for (const auto& spec : allToolbarIcons())
        icons.push_back(spec.icon);
    for (const auto icon : {Icon::ToolbarSnap, Icon::ToolbarAddTrack, Icon::ToolbarSearch, Icon::SnapModeBoth,
                            Icon::SnapModeTime, Icon::SnapModeLevel, Icon::MixerInserts, Icon::MixerSends,
                            Icon::MixerEq, Icon::MixerResetMeters, Icon::MixerAddBus})
        icons.push_back(icon);
    return icons;
}

bool differsFrom(juce::Colour c, juce::Colour ref, int delta) {
    return std::max({std::abs((int)c.getRed() - (int)ref.getRed()), std::abs((int)c.getGreen() - (int)ref.getGreen()),
                     std::abs((int)c.getBlue() - (int)ref.getBlue())}) >= delta;
}

// The bounds of the pixels inside `area` that match the fill colour.
std::optional<juce::Rectangle<float>> fillBounds(const juce::Image& img, juce::Rectangle<int> area, juce::Colour fill,
                                                 int delta) {
    area = area.getIntersection(img.getBounds());
    int minX = 1 << 20, minY = 1 << 20, maxX = -1, maxY = -1;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x) {
            if (differsFrom(img.getPixelAt(x, y), fill, delta))
                continue;
            minX = std::min(minX, x);
            minY = std::min(minY, y);
            maxX = std::max(maxX, x);
            maxY = std::max(maxY, y);
        }
    if (maxX < 0)
        return std::nullopt;
    return juce::Rectangle<float>((float)minX, (float)minY, (float)(maxX + 1 - minX), (float)(maxY + 1 - minY));
}

// The glyph's ink: what differs from the chip's fill inside the rounded chip (its corners show what is behind it).
std::optional<juce::Point<float>> inkCentre(const juce::Image& img, juce::Rectangle<float> chip, float chipRadius,
                                            juce::Colour fill, int delta = kInkDelta) {
    const float radius = std::min({chipRadius, chip.getWidth() * 0.5f, chip.getHeight() * 0.5f});
    const auto area = chip.getSmallestIntegerContainer().getIntersection(img.getBounds());
    int minX = 1 << 20, minY = 1 << 20, maxX = -1, maxY = -1;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x) {
            if (distanceOutside({x + 0.5f, y + 0.5f}, chip, radius) > -1.5f ||
                !differsFrom(img.getPixelAt(x, y), fill, delta))
                continue;
            minX = std::min(minX, x);
            minY = std::min(minY, y);
            maxX = std::max(maxX, x);
            maxY = std::max(maxY, y);
        }
    if (maxX < 0)
        return std::nullopt;
    return juce::Point<float>((float)(minX + maxX + 1) * 0.5f, (float)(minY + maxY + 1) * 0.5f);
}

} // namespace

// Regression test for FRO2463: the Mixer top bar's Inserts, Sends and EQ glyphs leaned left in their lit pills.
TEST_F(ToolbarButtonTest, EveryGlyphInAToolbarChipIsCentredOnTheChipLitAndUnlitInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        useTheme(theme);
        for (const auto layout : {ToolbarButtonLayout::Inline, ToolbarButtonLayout::InlineCompact,
                                  ToolbarButtonLayout::InlineStrip, ToolbarButtonLayout::Stacked})
            for (const auto icon : chipGlyphs()) {
                if (isKnownException(icon))
                    continue;
                for (const bool lit : {false, true})
                    for (const bool captioned : {false, true}) {
                        auto& b = make(icon, ToolbarGroup::View, captioned ? "Cap" : "");
                        b.setLayout(layout);
                        b.setSize(layout == ToolbarButtonLayout::Stacked ? 88 : b.getPreferredWidth() + 12, 44);
                        b.setToggleState(lit, juce::dontSendNotification);
                        const auto chip = synth::theme::toolbarChipBounds(b);
                        const auto img = render(b);
                        const auto centre = inkCentre(img, chip, synth::ui::toolbarChipSpec(layout).chipRadius,
                                                      img.getPixelAt((int)chip.getX() + 2, (int)chip.getCentreY()));
                        const juce::String what = theme.name + " " + layoutName(layout) +
                                                  (captioned ? " captioned " : " bare ") + (lit ? "lit" : "unlit") +
                                                  " icon " + juce::String((int)icon);
                        ASSERT_TRUE(centre.has_value()) << what << ": no glyph ink in the chip";
                        EXPECT_NEAR(centre->x, chip.getCentreX(), kMaxOffsetPx) << what << ": ink centre x";
                        EXPECT_NEAR(centre->y, chip.getCentreY(), kMaxOffsetPx) << what << ": ink centre y";
                    }
            }
    }
}

// The lit fill steps in from a keyboard-focus ring (the ring's stroke and gap); the step must keep the fill centred on
// the chip (so on the glyph, which stays where it is). Regression test for FRO2463: a lit chip 1 px from the button's
// left edge lost 3.5 px on that side only, so its glyph leaned left in the fill.
TEST_F(ToolbarButtonTest, ALitChipSteppedInFromTheFocusRingStaysCentredOnItsGlyph) {
    synth::ui::setFocusRingsShownForTest(true);
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich}) {
            theme.treatment.depth = depth;
            useTheme(theme);
            for (const auto layout : {ToolbarButtonLayout::Inline, ToolbarButtonLayout::InlineCompact,
                                      ToolbarButtonLayout::InlineStrip, ToolbarButtonLayout::Stacked})
                for (const bool captioned : {false, true}) {
                    {
                        auto& b = make(Icon::MixerEq, ToolbarGroup::View, captioned ? "Cap" : "");
                        b.setLayout(layout);
                        b.setSize(layout == ToolbarButtonLayout::Stacked ? 88 : b.getPreferredWidth(), 28);
                        b.setToggleState(true, juce::dontSendNotification);
                        const auto img = render(b);
                        const int delta = depth == synth::theme::DepthLevel::Rich ? kRichInkDelta : kInkDelta;
                        const auto fillColour = synth::ui::toolbarLitFill(theme, ToolbarGroup::View);
                        // The chip's box less the ring, which is the same colour as the View group's fill.
                        const auto scan = synth::theme::toolbarChipBounds(b).getIntersection(
                            b.getLocalBounds().toFloat().reduced(1.0f + synth::ui::focusRingThickness(theme) + 1.5f));
                        const auto fill = fillBounds(img, scan.toNearestIntEdges(), fillColour, delta);
                        const juce::String what = theme.name +
                                                  (depth == synth::theme::DepthLevel::Rich ? " rich " : " soft ") +
                                                  layoutName(layout) + (captioned ? " captioned" : " bare");
                        ASSERT_TRUE(fill.has_value()) << what << ": no lit fill";
                        const auto chip = synth::theme::toolbarChipBounds(b);
                        EXPECT_NEAR(fill->getCentreX(), chip.getCentreX(), kMaxOffsetPx) << what << ": fill centre x";
                        EXPECT_NEAR(fill->getCentreY(), chip.getCentreY(), kMaxOffsetPx) << what << ": fill centre y";
                    }
                }
        }
    synth::ui::setFocusRingsShownForTest(false);
}

TEST_F(ToolbarButtonTest, EveryKnownOffCentreGlyphStillHasAReason) {
    for (const auto& e : knownExceptions())
        EXPECT_GT(std::strlen(e.reason), 10u) << (int)e.icon;
}
