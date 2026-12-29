#pragma once

#include <array>
#include <juce_graphics/juce_graphics.h>

namespace synth::theme {

// Number of module-category cable colours. Mirrors synth::ui::kModuleCategoryCount — kept as a
// separate constant so Theme.h stays free of any UI-layer include.
inline constexpr int kCableCategoryCount = 8;

// Stable persisted ids for the cableCategory[] entries, index-aligned with
// synth::ui::ModuleCategory. Defined here (rather than in CableColour.h) so ThemeLoader can
// parse user JSON without pulling the module layer in — CableColour.h reads these same strings,
// so there is exactly one definition and the two cannot drift apart.
// These appear in user theme files and settings keys: never renumber or rename a shipped id.
inline constexpr std::array<const char*, kCableCategoryCount> kCableCategoryIds{
    "sources", "sequencing", "envelopes", "filters", "modfx", "timefx", "dynamics", "utility"};

// Surface treatment family. JSON string mapping in section 4.
enum class ThemeStyle {
    Flat,    // Obsidian: flat fill + soft drop shadow, restrained.
    Glass,   // Neon: translucent fill + frost gradient + glow, glassmorphism.
    Textured // Warm: brushed-metal gradient + low-opacity noise/striations + warm glow.
};

// Semantic color tokens. Every color the UI needs is named here; nothing hardcoded
// at call sites. Defaults below match the Obsidian theme so a half-populated theme
// still renders sanely.
struct Colors {
    juce::Colour bg0{0xff0B0D10};       // deepest page / window background
    juce::Colour bg1{0xff13161B};       // canvas / graph editor background
    juce::Colour surface{0xff1B1F26};   // module cards / panels
    juce::Colour surfaceHi{0xff232833}; // raised surface / card top gradient stop
    juce::Colour border{0xff2A2F38};    // hairline borders
    // A popover's own ground, its hovered row and the line round it, always opaque. The ground is lighter than a card
    // where the theme is dark; the line reads 3:1 or more on a card. A theme file without them takes them from its own
    // surface and text (derivePopoverColours).
    juce::Colour popoverGround{0xff303743};
    juce::Colour popoverHover{0xff3F4857};
    juce::Colour popoverEdge{0xff717B8B};
    juce::Colour accent{0xff00D1FF};           // primary accent (selection, value arc)
    juce::Colour accent2{0xff00D1FF};          // secondary accent (Neon cyan vs magenta etc.)
    juce::Colour audioWire{0xffE8EDF2};        // audio signal wires
    juce::Colour midiWire{0xffB48EF5};         // MIDI note/event wires
    juce::Colour modWire{0xff00D1FF};          // modulation CV wires (DirectCV / attenuverter)
    juce::Colour pitchWire{0xffAAD4FF};        // poly pitch fan wires (GraphEditor role==Pitch)
    juce::Colour gateWire{0xffFFA500};         // poly gate fan wires (GraphEditor role==Gate)
    juce::Colour polyBusWire{0xff00E5FF};      // poly ModCV bus wires (RoutingKind::PolyBus)
    juce::Colour textPrimary{0xffEAEEF3};      // primary text
    juce::Colour textMuted{0xff8A93A0};        // secondary/label text
    juce::Colour textDisabled{0xff5C6470};     // disabled / bypassed text
    juce::Colour success{0xff46C66B};          // activity LED / OK
    juce::Colour warning{0xffE0A33D};          // warning / mute-pending
    juce::Colour error{0xffE5484D};            // error / mute
    juce::Colour knobBody{0xff13161B};         // knob body gradient inner stop (outer = surfaceHi)
    juce::Colour knobPointer{0xffEAEEF3};      // knob pointer line
    juce::Colour knobSkirt{0xff0E1014};        // Chunky control style: the fader slot
    juce::Colour knobCapHighlight{0x2effffff}; // Chunky control style: the sheen on the fader cap
    // Module-family hues for knobs when "Colour controls by module family" is on (see familyHue()).
    juce::Colour hueAmber{0xffF5C542};  // sources
    juce::Colour hueGreen{0xff4ADE80};  // sequencing, envelopes
    juce::Colour hueRose{0xffFF6FA8};   // modulation FX, time FX, dynamics
    juce::Colour hueViolet{0xffB48EF5}; // toolbar icon family hue (not used by knobs)
    juce::Colour hueAmberFill{
        0xffF5C542};                  // a lit Edit-group toolbar chip's solid fill (hueAmber, unless that is too dark)
    juce::Colour iconInk{0xff0B0D10}; // dark glyph ink for icons drawn on a light fill
    juce::Colour iconPaper{0xffF4F6F8}; // light glyph paper for icons drawn on a dark fill
    // The side-menu notch (the corner triangle of the Sizing chip, Snap picker and Draw pen), the same in every state:
    // it sits on the chip's edge, so it reads against the toolbar first (4.5:1 or more), lit or not. A theme file
    // without it takes textPrimary mixed 10% toward the toolbar (bg0).
    juce::Colour menuNotch{0xffDCE0E4};
    // The outline that fades around cells a pattern change touched (undo, redo, an idea, an AI edit): a tint of the
    // accent, apart from the accent itself so it never reads as the focus ring. 3:1 or more on the canvas and cell
    // surface. A theme file without it takes its accent mixed 60% toward textPrimary.
    juce::Colour changeOutline{0xffBDF1FF};
    juce::Colour meterFill{0xff00D1FF}; // output meter LOW zone fill (below -18 dBFS)
    // The meter's remaining three level zones, mid/high/clip ascending -- meterFill above stays
    // the LOW zone for theme back-compat (it predates the zone model). See MeterColourStops.h
    // for the exact band edges (-18/-6/0 dBFS) and docs/mixer/meters.md#colour-zones.
    juce::Colour meterMid{0xffFFD43B};        // -18..-6 dBFS
    juce::Colour meterHigh{0xffFF922B};       // -6..0 dBFS
    juce::Colour meterClip{0xffFF4D4F};       // above 0 dBFS
    juce::Colour modRingPositive{0xff00E5FF}; // mod ring, positive modulation
    juce::Colour modRingNegative{0xffFF6E00}; // mod ring, negative modulation

    // Piano-roll note colours (default here mirrors makeObsidian()'s explicit values, same
    // convention as every other token above — a theme JSON that omits these keys falls back to
    // this struct's default, and that default IS the Obsidian value).
    juce::Colour noteFill{0xffB48EF5};       // unselected note body (Obsidian starts from midiWire)
    juce::Colour noteBorder{0xff4A3B75};     // unselected note outline — distinct from noteFill, not a .darker() of it
    juce::Colour noteSelected{0xff00D1FF};   // selected-note border/highlight (defaults to accent)
    juce::Colour noteOutOfScale{0xffFF6B57}; // "outside the active scale" warning fill — red/orange family
    juce::Colour pianoKeyWhite{0xffEDEFF3};  // piano-roll keyboard gutter: white key fill
    juce::Colour pianoKeyBlack{0xff15171C};  // piano-roll keyboard gutter: black key fill

    // Timeline track-header M/S/R button active-state colours. Families are fixed across every
    // theme (mute=amber/orange, solo=yellow, arm/record=red); only the exact shade varies.
    juce::Colour trackMuteOn{0xffFFA033}; // mute button, active
    juce::Colour trackSoloOn{0xffFFD23D}; // solo button, active
    juce::Colour trackArmOn{0xffE5484D};  // arm/record button, active

    // Parametric EQ band kinds (docs/modules/fx-modules.md#parametric-eq-module): the ring of a band's dot and the
    // body of its chip. Fixed across every theme, so a band reads the same wherever the EQ is shown.
    juce::Colour eqKindBell{0xff00D1FF};     // bell (peak)
    juce::Colour eqKindShelf{0xffF5B94A};    // low and high shelf
    juce::Colour eqKindCut{0xffA78BFA};      // low and high cut
    juce::Colour eqKindNotch{0xffFF6B9A};    // notch
    juce::Colour eqKindTilt{0xff3DDC97};     // tilt
    juce::Colour eqKindBandPass{0xff7BE495}; // band pass

    // Active-tool highlight in the timeline edit-tool strip (Select/Split/Glue/Erase/Mute/Draw
    // — see Source/UI/Timeline/EditTool.h). Defaults to the same literal as `accent`'s Obsidian default:
    // there is no existing precedent in this struct for one token defaulting FROM another at
    // construction time (accent2 merely repeats accent's literal too), so this follows that same
    // static-literal convention rather than introducing a new "derives from" mechanism.
    juce::Colour toolActive{0xff00D1FF}; // active edit-tool button highlight

    // The MIDI Learn "mapped" badge (docs/control/midi-remote-ui.md#the-learn-interaction): a 6 px
    // dot on a control that has a MIDI assignment. Defaults to the same literal as `midiWire`'s
    // Obsidian default (same "static literal, not a derives-from" convention as toolActive above)
    // — the existing MIDI-wire hue reads as "MIDI" without competing with `accent`'s "selected"
    // meaning, in every theme (Obsidian has glow 0, so this must never rely on a glow to read).
    juce::Colour midiMapped{0xffB48EF5}; // MIDI Learn "this control is mapped" badge

    // Cable colours for CableColourMode::BySourceCategory, indexed by synth::ui::ModuleCategory
    // (Sources, Sequencing, Envelopes & Control, Filters, Modulation FX, Time FX, Dynamics,
    // Utility). Eight distinguishable hues rather than one per module type — see CableColour.h.
    std::array<juce::Colour, kCableCategoryCount> cableCategory{
        juce::Colour(0xffFFB454), // Sources
        juce::Colour(0xffC792EA), // Sequencing
        juce::Colour(0xff7FD962), // Envelopes & Control
        juce::Colour(0xff4FC1FF), // Filters
        juce::Colour(0xffFF7AB2), // Modulation FX
        juce::Colour(0xff56D4C0), // Time FX
        juce::Colour(0xffF07178), // Dynamics
        juce::Colour(0xffA0A8B4)  // Utility
    };
};

// The knob colour for a module family, given as the int index of synth::ui::ModuleCategory (the
// kCableCategoryIds order). Filters and utility use the theme accent. Out-of-range -> accent.
inline juce::Colour familyHue(const Colors& c, int categoryIndex) {
    switch (categoryIndex) {
    case 0:
        return c.hueAmber; // sources
    case 1:
    case 2:
        return c.hueGreen; // sequencing, envelopes
    case 4:
    case 5:
    case 6:
        return c.hueRose; // modfx, timefx, dynamics
    default:
        return c.accent; // filters, utility
    }
}

// Component property a ModuleComponent sets on itself (value: int ModuleCategory) so every knob
// inside it can find its family by walking the parent chain.
inline constexpr const char* kKnobFamilyProperty = "knobFamily";

// Component properties a ModuleComponent sets on itself (value: int KnobStyle) when its module, or its
// module type, has its own knob or fader style; absent means the app-wide Settings choice.
inline constexpr const char* kKnobStyleProperty = "knobStyleOverride";
// An opaque ARGB colour (int) a knob or fader draws its value in, whatever the theme or the family switch say.
inline constexpr const char* kKnobValueColourProperty = "knobValueColour";
inline constexpr const char* kFaderStyleProperty = "faderStyleOverride";

// Geometry / spacing. Pixel units at zoom 1.0.
struct Metrics {
    float cornerRadius{10.0f};   // card / panel corner radius
    float windowRadius{14.0f};   // top-level window radius (cosmetic; native title bar in use)
    float pillRadius{8.0f};      // buttons / pills
    int padding{14};             // card body padding
    int spacingUnit{6};          // base grid spacing unit
    int captionGap{6};           // label text to its control's visible edge; code-only
    float knobTrackWidth{4.0f};  // rotary track + value arc stroke width
    float knobRingWidth{3.5f};   // outer modulation ring stroke width
    float borderWidth{1.0f};     // hairline border stroke
    float wireCoreWidth{2.5f};   // connection wire core stroke
    float wireCasingWidth{5.0f}; // connection wire casing (dark underlay) stroke

    // --- Visual treatment constants (not parsed from user JSON, code-only defaults) ---
    int gridSize{8};                    // snap quantum (kGridSize in LayoutUtil)
    float guideAlpha{0.7f};             // alignment guide opacity
    float guideLineWidth{1.5f};         // alignment guide stroke width
    float cornerRadiusSmall{4.0f};      // pill / small element radius
    float modDepthBandAlpha{0.3f};      // reachable-range band under a modulation ring; code-only
    float modRingHoverWidthBoost{1.5f}; // ring-width boost when hover-correlated with its cable; code-only

    // --- Chrome layout constants (code-only; not parsed from user JSON) ---
    // 44 (was 36): the old height only left room for a 9px icon-band trim and ~7px label text
    // (LookAndFeel_V2::drawDrawableButton's fixed min(16, 25%-of-height) split) — a few extra
    // px buys a readable ~11px label and a consistent ~18px icon via DrawableButton::edgeIndent.
    int toolbarHeight{44};        // code-only; not parsed from user JSON
    int statusBarHeight{24};      // code-only; not parsed from user JSON
    int controlPadding{4};        // code-only; not parsed from user JSON
    int minWindowWidth{480};      // code-only; not parsed from user JSON
    int minWindowHeight{400};     // code-only; not parsed from user JSON
    int sidebarCollapsedWidth{0}; // code-only; not parsed from user JSON
    int librarySidebarWidth{200}; // code-only; not parsed from user JSON
    int aiPanelWidth{300};        // code-only; not parsed from user JSON
    int iconSize{16};             // code-only; not parsed from user JSON

    // Timeline panel (bottom-docked, toggled via the toolbar / Cmd+J).
    int timelinePanelHeight{220}; // code-only; not parsed from user JSON
    // 200 (was 190, 160 before that): 190 was widened alongside the M/S/R toggle row (TimelineTrackHeaderComponent::
    // kToggleWidth 20->24, plus an explicit inter-button gap) so the wider toggles don't crush the
    // name label down to a handful of pixels next to the fold arrow and lane badge; 200 leaves room for an LFO
    // modulator row's shape combo beside a sync-rate combo that now lists "1/128".
    int timelineTrackHeaderWidth{240}; // code-only; not parsed from user JSON; leaves "AI Pad A" whole beside M/S/R
    // 35 (was 34, 28 before that): the glyph buttons (TimelineTransportBar kButtonSize 22->26) need more than 28, and
    // the Snap and Sizing chips (24 px) need their focus ring room: 24 + kChipRingPad (11) tall, with no bar margin.
    int timelineTransportBarHeight{35}; // code-only; not parsed from user JSON
    // 30, up from 24: the strip carries TWO tiled rows now — the bar/beat numbers and the marker
    // band below them (see TimelineRulerComponent's rulerLabelRowHeight). At 24 the marker flag had
    // to be squeezed to 9 px, which is where "the flag is barely visible" came from; 30 gave the
    // numbers 17 px and the flags 13; 35 lets the Add Track chip (24 px) stands in the track header column
    // beside the ruler and needs 24 + kChipRingPad (11) of height; the extra 5 px go to the numbers row (22 px).
    // Code-only; not parsed from user JSON.
    int timelineRulerHeight{35};
    // The Sections strip above the ruler: one row of section blocks (3 px inset above and below, so an 18 px block).
    // Code-only, like the ruler's height; not parsed from user JSON.
    int timelineSectionStripHeight{24};
    // The row height BOTH the track-header column and the clip-lane area lay their rows
    // out at — the single source that keeps header rows and clip rows aligned. Replaces what used
    // to be TimelineTrackHeaderComponent::kRowHeight's exclusive say in the matter; that constant
    // now only serves as the headless literal fallback and is kept equal to this default.
    int timelineTrackRowHeight{56}; // code-only; not parsed from user JSON

    // One automation lane row folded out under its track (lane header + curve editor), before the
    // vertical zoom scales it the same way it scales timelineTrackRowHeight.
    int timelineAutomationLaneRowHeight{40}; // code-only; not parsed from user JSON
};

// Font family NAMES (resolved to embedded typefaces by the LnF) + a type scale (pt).
struct Typography {
    juce::String uiFamily{"Inter"};
    juce::String monoFamily{"JetBrains Mono"};
    float h1{18.0f};    // window / large headings
    float h2{13.0f};    // card titles (drawn in the module's own case)
    float label{10.5f}; // knob names, port labels, section heads
    float value{10.0f}; // mono value readouts
    float micro{8.5f};  // smallest captions
};

// How much light, shade and lift cards, icons and knobs get: the user's Depth setting (see DepthLevel.h). Declared
// here, not there, so Theme.h (which most of the app reaches) does not pull the persistence functions in everywhere.
enum class DepthLevel { Flat, Soft, Rich };

// Data-driven surface treatment. Intensities are clamped to [0,1] by the loader.
struct Treatment {
    ThemeStyle style{ThemeStyle::Flat};
    float glow{0.0f};    // accent glow strength: selection halos, neon wire bloom, jack glow
    float shadow{0.6f};  // drop-shadow strength under cards
    float blur{0.0f};    // glass "frost" highlight strength (NOT live blur; see section 6)
    float texture{0.0f}; // brushed-metal striation / noise overlay opacity multiplier
    // The user's Depth setting (Settings > Appearance > Controls). Code-only: NOT parsed from theme JSON. ThemeManager
    // stamps the current level into every theme it holds, so getActiveTheme().treatment.depth is always right.
    DepthLevel depth{DepthLevel::Soft};
};

// A complete theme.
struct Theme {
    juce::String name{"Untitled"}; // human-facing display name (from JSON "name" or built-in)
    juce::String id{"untitled"};   // stable lookup id (slug; built-in or derived from filename)
    bool isUserTheme{false};       // true if loaded from the user themes folder
    bool isDark{true};             // true for dark themes, false for light themes
    Colors colors{};
    Metrics metrics{};
    Typography type{};
    Treatment treatment{};
};

} // namespace synth::theme
