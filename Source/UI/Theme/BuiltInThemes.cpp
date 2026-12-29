#include "BuiltInThemes.h"

namespace synth::theme {

Theme makeObsidian() {
    Theme t;
    t.name = "Obsidian Studio";
    t.id = "obsidian";
    t.isUserTheme = false;

    // Colors
    t.colors.bg0 = juce::Colour(0xff0B0D10);
    t.colors.bg1 = juce::Colour(0xff13161B);
    t.colors.surface = juce::Colour(0xff1B1F26);
    t.colors.surfaceHi = juce::Colour(0xff232833);
    t.colors.border = juce::Colour(0xff2A2F38);
    t.colors.popoverGround = juce::Colour(0xff303743);
    t.colors.popoverHover = juce::Colour(0xff3F4857);
    t.colors.popoverEdge = juce::Colour(0xff717B8B);
    t.colors.accent = juce::Colour(0xff00D1FF);
    t.colors.accent2 = juce::Colour(0xff00D1FF);
    t.colors.audioWire = juce::Colour(0xffE8EDF2);
    t.colors.midiWire = juce::Colour(0xffB48EF5);
    t.colors.modWire = juce::Colour(0xff00D1FF);
    t.colors.pitchWire = juce::Colour(0xffAAD4FF);
    t.colors.gateWire = juce::Colour(0xffFFA500);
    t.colors.polyBusWire = juce::Colour(0xff00E5FF);
    t.colors.cableCategory = {
        juce::Colour(0xffFFB454), // Sources
        juce::Colour(0xffC792EA), // Sequencing
        juce::Colour(0xff7FD962), // Envelopes & Control
        juce::Colour(0xff4FC1FF), // Filters
        juce::Colour(0xffFF7AB2), // Modulation FX
        juce::Colour(0xff56D4C0), // Time FX
        juce::Colour(0xffF07178), // Dynamics
        juce::Colour(0xffA0A8B4)  // Utility
    };
    t.colors.textPrimary = juce::Colour(0xffEAEEF3);
    t.colors.textMuted = juce::Colour(0xff8A93A0);
    t.colors.textDisabled = juce::Colour(0xff5C6470);
    t.colors.success = juce::Colour(0xff46C66B);
    t.colors.warning = juce::Colour(0xffE0A33D);
    t.colors.error = juce::Colour(0xffE5484D);
    t.colors.knobBody = juce::Colour(0xff13161B);
    t.colors.knobPointer = juce::Colour(0xffEAEEF3);
    t.colors.knobSkirt = juce::Colour(0xff0E1014);
    t.colors.knobCapHighlight = juce::Colour(0x2effffff);
    t.colors.hueAmber = juce::Colour(0xffF5C542);
    t.colors.hueAmberFill = t.colors.hueAmber;
    t.colors.hueGreen = juce::Colour(0xff4ADE80);
    t.colors.hueRose = juce::Colour(0xffFF6FA8);
    t.colors.hueViolet = juce::Colour(0xffB48EF5);
    t.colors.iconInk = juce::Colour(0xff0B0D10);
    t.colors.iconPaper = juce::Colour(0xffF4F6F8);
    t.colors.menuNotch = juce::Colour(0xffDCE0E4); // the mid ink agreed for the notch
    t.colors.changeOutline = juce::Colour(0xffBDF1FF);
    t.colors.meterFill = juce::Colour(0xff00D1FF);
    t.colors.meterMid = juce::Colour(0xffFFD43B);
    t.colors.meterHigh = juce::Colour(0xffFF922B);
    t.colors.meterClip = juce::Colour(0xffFF4D4F);
    t.colors.modRingPositive = juce::Colour(0xff00E5FF);
    t.colors.modRingNegative = juce::Colour(0xffFF6E00);
    t.colors.noteFill = juce::Colour(0xffB48EF5);       // same hue as midiWire
    t.colors.noteBorder = juce::Colour(0xff4A3B75);     // darker desaturated purple, not a plain .darker()
    t.colors.noteSelected = juce::Colour(0xff00D1FF);   // = accent
    t.colors.noteOutOfScale = juce::Colour(0xffFF6B57); // warm red/orange warning
    t.colors.pianoKeyWhite = juce::Colour(0xffEDEFF3);
    t.colors.pianoKeyBlack = juce::Colour(0xff15171C);
    t.colors.trackMuteOn = juce::Colour(0xffFFA033);
    t.colors.trackSoloOn = juce::Colour(0xffFFD23D);
    t.colors.trackArmOn = juce::Colour(0xffE5484D);

    // Metrics
    t.metrics.cornerRadius = 10.0f;
    t.metrics.windowRadius = 14.0f;
    t.metrics.pillRadius = 8.0f;
    t.metrics.padding = 14;
    t.metrics.spacingUnit = 6;
    t.metrics.knobTrackWidth = 4.0f;
    t.metrics.knobRingWidth = 3.5f;
    t.metrics.borderWidth = 1.0f;
    t.metrics.wireCoreWidth = 2.5f;
    t.metrics.wireCasingWidth = 5.0f;
    t.metrics.gridSize = 8;
    t.metrics.guideAlpha = 0.7f;
    t.metrics.guideLineWidth = 1.5f;
    t.metrics.cornerRadiusSmall = 4.0f;

    // Typography
    t.type.uiFamily = "Inter";
    t.type.monoFamily = "JetBrains Mono";
    t.type.h1 = 18.0f;
    t.type.h2 = 13.0f;
    t.type.label = 10.5f;
    t.type.value = 10.0f;
    t.type.micro = 8.5f;

    // Treatment
    t.treatment.style = ThemeStyle::Flat;
    t.treatment.glow = 0.0f;
    t.treatment.shadow = 0.65f;
    t.treatment.blur = 0.0f;
    t.treatment.texture = 0.0f;

    return t;
}

Theme makeNeon() {
    Theme t;
    t.name = "Neon Lab";
    t.id = "neon";
    t.isUserTheme = false;

    // Colors
    t.colors.bg0 = juce::Colour(0xff0A0612);
    t.colors.bg1 = juce::Colour(0xff120A22);
    t.colors.surface = juce::Colour(0x991E1238);
    t.colors.surfaceHi = juce::Colour(0xb3301C56);
    t.colors.border = juce::Colour(0xff34215C);
    t.colors.popoverGround = juce::Colour(0xff341F60);
    t.colors.popoverHover = juce::Colour(0xff472C80);
    t.colors.popoverEdge = juce::Colour(0xff8068B4);
    t.colors.accent = juce::Colour(0xffFF2BD6);
    t.colors.accent2 = juce::Colour(0xff22E0FF);
    t.colors.audioWire = juce::Colour(0xffFFFFFF);
    t.colors.midiWire = juce::Colour(0xffC77DFF);
    t.colors.modWire = juce::Colour(0xff22E0FF);
    t.colors.pitchWire = juce::Colour(0xffFF2BD6);
    t.colors.gateWire = juce::Colour(0xff46E0A0);
    t.colors.polyBusWire = juce::Colour(0xff22E0FF);
    t.colors.cableCategory = {
        juce::Colour(0xffFFD166), // Sources
        juce::Colour(0xffC77DFF), // Sequencing
        juce::Colour(0xff46E0A0), // Envelopes & Control
        juce::Colour(0xff22E0FF), // Filters
        juce::Colour(0xffFF2BD6), // Modulation FX
        juce::Colour(0xff7B61FF), // Time FX
        juce::Colour(0xffFF5C7A), // Dynamics
        juce::Colour(0xff9C8FC0)  // Utility
    };
    t.colors.textPrimary = juce::Colour(0xffF4ECFF);
    t.colors.textMuted = juce::Colour(0xff9C8FC0);
    t.colors.textDisabled = juce::Colour(0xff6A5C8C);
    t.colors.success = juce::Colour(0xff46E0A0);
    t.colors.warning = juce::Colour(0xffFFC65C);
    t.colors.error =
        juce::Colour(0xffFF5148); // 51 degrees of hue from the magenta accent: the usage pie at the limit reads as stop
    t.colors.knobBody = juce::Colour(0xff160D2A);
    t.colors.knobPointer = juce::Colour(0xffF4ECFF);
    t.colors.knobSkirt = juce::Colour(0xff0D0818);
    t.colors.knobCapHighlight = juce::Colour(0x38ffffff);
    t.colors.hueAmber = juce::Colour(0xffFFD166);
    t.colors.hueAmberFill = t.colors.hueAmber;
    t.colors.hueGreen = juce::Colour(0xff46E0A0);
    t.colors.hueRose = juce::Colour(0xffFF8C69);
    t.colors.hueViolet = juce::Colour(0xffC9A7FF);
    t.colors.iconInk = juce::Colour(0xff0A0612);
    t.colors.iconPaper = juce::Colour(0xffFBF7FF);
    t.colors.menuNotch = juce::Colour(0xffE4DEEC); // the mid ink agreed for the notch
    t.colors.changeOutline = juce::Colour(0xffFFA8EE);
    t.colors.meterFill = juce::Colour(0xff22E0FF);
    t.colors.meterMid = juce::Colour(0xffFFD166);
    t.colors.meterHigh = juce::Colour(0xffFF9F1C);
    t.colors.meterClip = juce::Colour(0xffFF3D5C);
    t.colors.modRingPositive = juce::Colour(0xff22E0FF);
    t.colors.modRingNegative = juce::Colour(0xffFF2BD6);
    // Neon's bg0/bg1/midiWire are all near-black purple / purple, so notes MUST NOT stay in that
    // family — an electric green/cyan hue is the only thing that reads instantly against every
    // other purple element on this theme.
    t.colors.noteFill = juce::Colour(0xff2BFFB0);
    t.colors.noteBorder = juce::Colour(0xff0F8F5E);
    t.colors.noteSelected = juce::Colour(0xffFF2BD6); // = accent
    t.colors.noteOutOfScale = juce::Colour(0xffFF6B3D);
    t.colors.pianoKeyWhite = juce::Colour(0xffF4ECFF);
    t.colors.pianoKeyBlack = juce::Colour(0xff1A0F30);
    t.colors.trackMuteOn = juce::Colour(0xffFFA23D); // hotter/more saturated than the dark themes
    t.colors.trackSoloOn = juce::Colour(0xffFFEA3D);
    t.colors.trackArmOn = juce::Colour(0xffFF3D5C);

    // Metrics
    t.metrics.cornerRadius = 14.0f;
    t.metrics.windowRadius = 18.0f;
    t.metrics.pillRadius = 10.0f;
    t.metrics.padding = 14;
    t.metrics.spacingUnit = 6;
    t.metrics.knobTrackWidth = 4.0f;
    t.metrics.knobRingWidth = 3.5f;
    t.metrics.borderWidth = 1.0f;
    t.metrics.wireCoreWidth = 3.0f;
    t.metrics.wireCasingWidth = 5.5f;
    t.metrics.gridSize = 8;
    t.metrics.guideAlpha = 0.7f;
    t.metrics.guideLineWidth = 1.5f;
    t.metrics.cornerRadiusSmall = 4.0f;

    // Typography. All built-in themes share Inter + JetBrains Mono: switching the embedded
    // typeface family at runtime corrupts text rendering globally (JUCE 8 + CoreText), so the
    // themes differ by colour/treatment/glow, not font. (The data model still supports per-theme
    // fonts for user JSON themes chosen at launch; see docs/layout/theming.md.)
    t.type.uiFamily = "Inter";
    t.type.monoFamily = "JetBrains Mono";
    t.type.h1 = 18.0f;
    t.type.h2 = 13.0f;
    t.type.label = 10.5f;
    t.type.value = 10.5f;
    t.type.micro = 8.5f;

    // Treatment
    t.treatment.style = ThemeStyle::Glass;
    t.treatment.glow = 0.85f;
    t.treatment.shadow = 0.5f;
    t.treatment.blur = 0.6f;
    t.treatment.texture = 0.0f;

    return t;
}

Theme makeWarm() {
    Theme t;
    t.name = "Warm Console";
    t.id = "warm";
    t.isUserTheme = false;

    // Colors
    t.colors.bg0 = juce::Colour(0xff161310);
    t.colors.bg1 = juce::Colour(0xff211C17);
    t.colors.surface = juce::Colour(0xff2C2620);
    t.colors.surfaceHi = juce::Colour(0xff3A332A);
    t.colors.border = juce::Colour(0xff3E352B);
    t.colors.popoverGround = juce::Colour(0xff453C31);
    t.colors.popoverHover = juce::Colour(0xff564B3D);
    t.colors.popoverEdge = juce::Colour(0xff908069);
    t.colors.accent = juce::Colour(0xffFF9E3D);
    t.colors.accent2 = juce::Colour(0xff9E5A1E);
    t.colors.audioWire = juce::Colour(0xffF2E8D5);
    t.colors.midiWire = juce::Colour(0xffCE93B8);
    t.colors.modWire = juce::Colour(0xffFFC65C);
    t.colors.pitchWire = juce::Colour(0xffFFB36B);
    t.colors.gateWire = juce::Colour(0xffE07A5F);
    t.colors.polyBusWire = juce::Colour(0xffFFC65C);
    t.colors.cableCategory = {
        juce::Colour(0xffF2A65A), // Sources
        juce::Colour(0xffC98FB0), // Sequencing
        juce::Colour(0xff9BBF6A), // Envelopes & Control
        juce::Colour(0xff6BB8C4), // Filters
        juce::Colour(0xffE07A5F), // Modulation FX
        juce::Colour(0xff7FBFA8), // Time FX
        juce::Colour(0xffD9636B), // Dynamics
        juce::Colour(0xffA89A85)  // Utility
    };
    t.colors.textPrimary = juce::Colour(0xffF2E8D5);
    t.colors.textMuted = juce::Colour(0xffA89A85);
    t.colors.textDisabled = juce::Colour(0xff7D715F);
    t.colors.success = juce::Colour(0xff9BBF6A);
    t.colors.warning = juce::Colour(0xffFF9E3D);
    t.colors.error = juce::Colour(0xffF05A68); // 36 degrees of hue from the orange accent (was a coral 17 away)
    t.colors.knobBody = juce::Colour(0xff1C140E);
    t.colors.knobPointer = juce::Colour(0xffF2E8D5);
    t.colors.knobSkirt = juce::Colour(0xff120D09);
    t.colors.knobCapHighlight = juce::Colour(0x24ffffff);
    t.colors.hueAmber = juce::Colour(0xffFFD27A);
    t.colors.hueAmberFill = t.colors.hueAmber;
    t.colors.hueGreen = juce::Colour(0xff9BBF6A);
    t.colors.hueRose = juce::Colour(0xffF28AB2);
    t.colors.hueViolet = juce::Colour(0xffC6A2E8);
    t.colors.iconInk = juce::Colour(0xff161310);
    t.colors.iconPaper = juce::Colour(0xffFBF3E4);
    t.colors.menuNotch = juce::Colour(0xffE8DECC); // the mid ink agreed for the notch
    t.colors.changeOutline = juce::Colour(0xffFFD9A8);
    t.colors.meterFill = juce::Colour(0xffFF9E3D);
    t.colors.meterMid = juce::Colour(0xffFFC65C);
    t.colors.meterHigh = juce::Colour(0xffE07A5F);
    t.colors.meterClip = juce::Colour(0xffD9636B);
    t.colors.modRingPositive = juce::Colour(0xffFFC65C);
    t.colors.modRingNegative = juce::Colour(0xffE07A5F);
    t.colors.noteFill = juce::Colour(0xffCE93B8); // same hue as midiWire
    t.colors.noteBorder = juce::Colour(0xff6B3A54);
    t.colors.noteSelected = juce::Colour(0xffFF9E3D);   // = accent
    t.colors.noteOutOfScale = juce::Colour(0xffD9636B); // earthier red than the dark/neon themes
    t.colors.pianoKeyWhite = juce::Colour(0xffF2E8D5);
    t.colors.pianoKeyBlack = juce::Colour(0xff231C15);
    t.colors.trackMuteOn = juce::Colour(0xffCC7A2E); // earthier amber
    t.colors.trackSoloOn = juce::Colour(0xffD9A83D);
    t.colors.trackArmOn = juce::Colour(0xffB3452E);

    // Metrics
    t.metrics.cornerRadius = 16.0f;
    t.metrics.windowRadius = 18.0f;
    t.metrics.pillRadius = 9.0f;
    t.metrics.padding = 14;
    t.metrics.spacingUnit = 6;
    t.metrics.knobTrackWidth = 4.5f;
    t.metrics.knobRingWidth = 3.5f;
    t.metrics.borderWidth = 1.0f;
    t.metrics.wireCoreWidth = 2.5f;
    t.metrics.wireCasingWidth = 5.0f;
    t.metrics.gridSize = 8;
    t.metrics.guideAlpha = 0.7f;
    t.metrics.guideLineWidth = 1.5f;
    t.metrics.cornerRadiusSmall = 4.0f;

    // Typography. NOTE: IBM Plex Sans/Mono (the original Warm pick) garbles when swapped in at
    // runtime — its large multi-script glyph tables get mis-indexed by JUCE 8's shaper after a
    // live typeface change (Inter & Manrope, with simpler Latin tables, switch cleanly). Warm's
    // identity is its amber palette + brushed-metal treatment, so we use the known-good
    // Inter/JetBrains Mono here. (Tracked as a follow-up: find a warm humanist font that
    // survives runtime switching.)
    t.type.uiFamily = "Inter";
    t.type.monoFamily = "JetBrains Mono";
    t.type.h1 = 18.0f;
    t.type.h2 = 13.0f;
    t.type.label = 10.5f;
    t.type.value = 10.5f;
    t.type.micro = 8.5f;

    // Treatment
    t.treatment.style = ThemeStyle::Textured;
    t.treatment.glow = 0.3f;
    t.treatment.shadow = 0.55f;
    t.treatment.blur = 0.0f;
    t.treatment.texture = 0.55f;

    return t;
}

Theme makeDaylight() {
    Theme t;
    t.name = "Daylight Studio";
    t.id = "daylight";
    t.isUserTheme = false;
    t.isDark = false;

    // Colors - Clean, modern light theme with indigo accent
    t.colors.bg0 = juce::Colour(0xffE9ECEF);       // page/window background
    t.colors.bg1 = juce::Colour(0xffF8F9FA);       // canvas background
    t.colors.surface = juce::Colour(0xffFFFFFF);   // module cards / panels
    t.colors.surfaceHi = juce::Colour(0xffF1F3F5); // raised surface
    t.colors.border = juce::Colour(0xffCED4DA);    // hairline borders
    t.colors.popoverGround = juce::Colour(0xffFFFFFF);
    t.colors.popoverHover = juce::Colour(0xffE9ECEF);
    t.colors.popoverEdge = juce::Colour(0xff868E96);
    t.colors.accent = juce::Colour(0xff4263EB);    // primary accent (indigo; white text on it reads 4.97:1)
    t.colors.accent2 = juce::Colour(0xff15AABF);   // secondary accent (cyan)
    t.colors.audioWire = juce::Colour(0xff212529); // audio signal wires (dark for contrast)
    // MIDI must read unmistakably PURPLE at 2px next to the indigo modWire — 0xff6D28D9 was tried
    // first and reads near-navy at wire width on a light canvas.
    t.colors.midiWire = juce::Colour(0xff9333EA);    // MIDI wires (royal purple, ~5:1 on bg1/surface)
    t.colors.midiMapped = juce::Colour(0xff9333EA);  // MIDI Learn badge; the default purple is ~2.6:1 on white
    t.colors.modWire = juce::Colour(0xff4C6EF5);     // modulation CV wires
    t.colors.pitchWire = juce::Colour(0xff15AABF);   // poly pitch wires
    t.colors.gateWire = juce::Colour(0xffFD7E14);    // poly gate wires
    t.colors.polyBusWire = juce::Colour(0xff3B5BD5); // poly bus wires
    t.colors.cableCategory = {
        juce::Colour(0xff956F23), // Sources
        juce::Colour(0xff4F8627), // Sequencing
        juce::Colour(0xff278657), // Envelopes & Control
        juce::Colour(0xff27749B), // Filters
        juce::Colour(0xff8E296D), // Modulation FX
        juce::Colour(0xff257E77), // Time FX
        juce::Colour(0xff9B2730), // Dynamics
        juce::Colour(0xff606B80)  // Utility
    };
    t.colors.textPrimary = juce::Colour(0xff212529);  // primary text (dark grey/black)
    t.colors.textMuted = juce::Colour(0xff6C757D);    // secondary text
    t.colors.textDisabled = juce::Colour(0xffADB5BD); // disabled text
    t.colors.success = juce::Colour(0xff2B8A3E);      // activity LED
    t.colors.warning = juce::Colour(0xffE67E22);      // warning
    t.colors.error = juce::Colour(0xffE03131);        // error
    t.colors.knobBody = juce::Colour(0xffDEE2E6);     // knob body
    t.colors.knobPointer = juce::Colour(0xff212529);  // knob pointer
    t.colors.knobSkirt = juce::Colour(0xffADB5BD);
    t.colors.knobCapHighlight = juce::Colour(0xb3ffffff);
    t.colors.hueAmber = juce::Colour(0xff946200);     // text-safe ochre: the glyph and caption colour on a pale chip
    t.colors.hueAmberFill = juce::Colour(0xffFFC21A); // a lit chip's fill: a clear amber, with dark ink on it
    t.colors.hueGreen = juce::Colour(0xff2B8A3E);
    t.colors.hueRose = juce::Colour(0xffC2255C);
    t.colors.hueViolet = juce::Colour(0xff7048E8);
    t.colors.iconInk = juce::Colour(0xffFFFFFF);
    t.colors.iconPaper = juce::Colour(0xffFFFFFF);
    t.colors.menuNotch = juce::Colour(0xff2E3338); // the mid ink agreed for the notch
    t.colors.changeOutline = juce::Colour(0xff26358C);
    t.colors.meterFill = juce::Colour(0xff4263EB); // meter fill (low zone)
    t.colors.meterMid = juce::Colour(0xffE8A33D);  // meter mid zone
    t.colors.meterHigh = juce::Colour(0xffFD7E14); // meter high zone
    t.colors.meterClip = juce::Colour(0xffE03131); // meter clip zone
    t.colors.modRingPositive = juce::Colour(0xff4C6EF5);
    t.colors.modRingNegative = juce::Colour(0xffFD7E14);
    t.colors.noteFill = juce::Colour(0xff9333EA); // same hue as midiWire
    t.colors.noteBorder = juce::Colour(0xff5B21B6);
    t.colors.noteSelected = juce::Colour(0xff4263EB);   // = accent
    t.colors.noteOutOfScale = juce::Colour(0xffE03131); // = error
    // Daylight is a LIGHT theme (bg0 0xffE9ECEF) — keep the "white" key slightly off-white so it
    // still reads as a key rather than vanishing into the page background.
    t.colors.pianoKeyWhite = juce::Colour(0xffFDFDFE);
    t.colors.pianoKeyBlack = juce::Colour(0xff2B2B2E);
    // Darker shades than the dark themes use, so each still holds contrast on a light background.
    t.colors.trackMuteOn = juce::Colour(0xffB5650A);
    t.colors.trackSoloOn = juce::Colour(0xffB8960C);
    t.colors.trackArmOn = juce::Colour(0xffC92A2A);

    // Metrics
    t.metrics.cornerRadius = 10.0f;
    t.metrics.windowRadius = 14.0f;
    t.metrics.pillRadius = 8.0f;
    t.metrics.padding = 14;
    t.metrics.spacingUnit = 6;
    t.metrics.knobTrackWidth = 4.0f;
    t.metrics.knobRingWidth = 3.5f;
    t.metrics.borderWidth = 1.0f;
    t.metrics.wireCoreWidth = 2.5f;
    t.metrics.wireCasingWidth = 5.0f;
    t.metrics.gridSize = 8;
    t.metrics.guideAlpha = 0.7f;
    t.metrics.guideLineWidth = 1.5f;
    t.metrics.cornerRadiusSmall = 4.0f;

    // Typography
    t.type.uiFamily = "Inter";
    t.type.monoFamily = "JetBrains Mono";
    t.type.h1 = 18.0f;
    t.type.h2 = 13.0f;
    t.type.label = 10.5f;
    t.type.value = 10.0f;
    t.type.micro = 8.5f;

    // Treatment
    t.treatment.style = ThemeStyle::Flat;
    t.treatment.glow = 0.0f;
    t.treatment.shadow = 0.25f; // subtle drop shadow
    t.treatment.blur = 0.0f;
    t.treatment.texture = 0.0f;

    return t;
}

std::vector<Theme> builtInThemes() { return {makeObsidian(), makeNeon(), makeWarm(), makeDaylight()}; }

} // namespace synth::theme
