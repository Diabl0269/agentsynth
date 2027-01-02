# Theming

Agent Synth ships four built-in themes and a JSON theming system for user-authored ones. This doc is
the token reference and the mechanism; writing a theme file is
[theme-authoring](theme-authoring.md), the SVG icon set is [icons](icons.md), and the sparse user
colour overrides layered on top of the tokens are [colour-overrides](colour-overrides.md) and
[cables](cables.md#user-overrides).

**Built-in themes** are compiled into the app and cannot be deleted or modified:

| Theme | Style | Personality |
|---|---|---|
| **Obsidian Studio** | Flat | Dark, restrained — sharp edges, subtle shadows |
| **Neon Lab** | Glass | Translucent surfaces, neon glow, glassmorphism |
| **Warm Console** | Textured | Amber tones, brushed-metal striation overlay |
| **Daylight Studio** | Flat | Light, clean — indigo accent, subtle drop shadow (`id: "daylight"`, `isDark: false`) |

`synth::theme::builtInThemes()` (`Source/UI/Theme/BuiltInThemes.cpp`) returns them in that order.

**User themes** live in the user themes folder as `*.gtheme.json` files, loaded at launch and
whenever **Reload Themes** is pressed in the Appearance tab.

`Settings -> Appearance` switches theme: clicking any row applies it instantly, and the selection
persists across launches.

## Colours

Tokens are semantic names for every colour, metric and font the UI uses. Values are strings in
`"#AARRGGBB"` (alpha-first hex) format, for example `"#FF00D1FF"` for fully-opaque cyan.
`"#RRGGBB"` (implied full alpha) and `"#RGB"` (3-digit shorthand, each digit doubled, full alpha)
are also accepted.

| Token | Default (Obsidian) | Meaning |
|---|---|---|
| `bg0` | `#FF0B0D10` | Deepest background — window and panel fill |
| `bg1` | `#FF13161B` | Canvas / graph editor background |
| `surface` | `#FF1B1F26` | Module card / panel fill |
| `surfaceHi` | `#FF232833` | Raised surface — card top gradient stop, header band |
| `border` | `#FF2A2F38` | Hairline borders |
| `popoverGround` | `#FF303743` | The ground of a popover (what opens from a knob, a jack or a button on a card): lighter than the card in the dark themes, white in Daylight (Neon `#341F60`, Warm `#453C31`, Daylight `#FFFFFF`). Drawn opaque |
| `popoverHover` | `#FF3F4857` | A hovered or raised row on that ground (Neon `#472C80`, Warm `#564B3D`, Daylight `#E9ECEF`) |
| `popoverEdge` | `#FF717B8B` | The popover's line, a neutral 3:1 or more on a card (Neon `#8068B4`, Warm `#908069`, Daylight `#868E96`); the accent stays for what is picked. A theme file without these three gets them worked out from its own `surface` and `textPrimary` (`derivePopoverColours`) |
| `accent` | `#FF00D1FF` | Primary accent — selection glow, value arc, active states |
| `accent2` | `#FF00D1FF` | Secondary accent (Neon: magenta against cyan) |
| `audioWire` | `#FFE8EDF2` | Audio signal connection wires |
| `midiWire` | `#FFB48EF5` | MIDI note/event wires |
| `modWire` | `#FF00D1FF` | Modulation CV wires (DirectCV / attenuverter chains) |
| `pitchWire` | `#FFAAD4FF` | Poly pitch fan wires (port role Pitch) |
| `gateWire` | `#FFFFA500` | Poly gate fan wires (port role Gate) |
| `polyBusWire` | `#FF00E5FF` | Collapsed poly ModCV bus wires (`RoutingKind::PolyBus`) |
| `textPrimary` | `#FFEAEEF3` | Primary UI text |
| `textMuted` | `#FF8A93A0` | Secondary / label text |
| `textDisabled` | `#FF5C6470` | Disabled / bypassed text |
| `success` | `#FF46C66B` | Activity LED / OK indicator |
| `warning` | `#FFE0A33D` | Warning / mute-pending state |
| `error` | `#FFE5484D` | Error / muted state |
| `knobBody` | `#FF13161B` | Knob body gradient inner stop |
| `knobPointer` | `#FFEAEEF3` | Knob pointer line |
| `knobSkirt` | `#FF0E1014` | Chunky control style: the fader slot (Daylight `#FFADB5BD`) |
| `knobCapHighlight` | `#2EFFFFFF` | Chunky control style: the sheen on the fader cap (alpha varies per theme, `#B3FFFFFF` on Daylight) |
| `hueAmber` | `#FFF5C542` | Knob family colour for Sources when "Colour controls by module family" is on (Daylight `#FF946200`) |
| `hueGreen` | `#FF4ADE80` | Knob family colour for Sequencing and Envelopes |
| `hueRose` | `#FFFF6FA8` | Knob family colour for Modulation FX, Time FX and Dynamics |
| `hueAmberFill` | `#FFF5C542` | Solid fill of a lit Edit-group toolbar chip (Daylight `#FFFFC21A`: `hueAmber` is darkened for text and reads olive as a fill; the glyph ink on it is the best-contrast theme ink) |
| `hueViolet` | `#FFB48EF5` | Violet family hue for toolbar icons; knobs do not use it |
| `iconInk` | `#FF0B0D10` | Dark glyph ink for icons on a light fill |
| `iconPaper` | `#FFF4F6F8` | Light glyph paper for icons on a dark fill |
| `changeOutline` | `#FFBDF1FF` | The outline that fades around drum-machine cells a pattern change touched (undo, redo, an idea, an AI edit): a tint of the accent, kept apart from the accent so it never reads as the focus ring (built-in: `#BDF1FF` Obsidian, `#FFA8EE` Neon, `#FFD9A8` Warm, `#26358C` Daylight; 3:1 or more on the canvas and the cell surface). A theme file without it takes its `accent` mixed 60% toward `textPrimary` |
| `menuNotch` | `#FFDCE0E4` | The side-menu notch (the corner triangle of the Sizing chip, Snap picker and Draw pen) in every state. Its legs lie on the chip's edge, so it is set against the toolbar: 4.5:1 or more against both bar colours (built-in: `#DCE0E4` Obsidian, `#E4DEEC` Neon, `#E8DECC` Warm, `#2E3338` Daylight). A theme file without it takes its `textPrimary` mixed 10% toward `bg0` |
| `meterFill` | `#FF00D1FF` | Meter LOW zone fill, below -18 dBFS — kept under this name for back-compat with themes saved before the zone model. Consumers: `synth::ui::MixerMeter` and `ChannelChipComponent` |
| `meterMid` | `#FFFFD43B` | Meter MID zone fill, -18 to -6 dBFS (`Source/UI/Mixer/MeterColourStops.h`) |
| `meterHigh` | `#FFFF922B` | Meter HIGH zone fill, -6 to 0 dBFS |
| `meterClip` | `#FFFF4D4F` | Meter CLIP zone fill, above 0 dBFS — also the fill and border the clip readout (`MixerMeterReadout`) fades to when clipped |
| `modRingPositive` | `#FF00E5FF` | Modulation ring, positive modulation |
| `modRingNegative` | `#FFFF6E00` | Modulation ring, negative modulation |
| `toolActive` | `#FF00D1FF` | Lit chips and the piano roll's held key (the edit-tool strip uses the theme's button-on colour, the accent) |
| `midiMapped` | `#FFB48EF5` | MIDI Learn "mapped" badge on a control with an assignment ([`midi-remote-ui.md`](../control/midi-remote-ui.md#the-learn-interaction)); Daylight overrides it to `#FF9333EA` (the default is ~2.6:1 on white) |
| `noteFill` | `#FFB48EF5` | Piano-roll note body, unselected — see [colour-overrides](colour-overrides.md#note-colours) |
| `noteBorder` | `#FF4A3B75` | Piano-roll note outline, unselected — deliberately a distinct literal, not a `.darker()` derivation of `noteFill` |
| `noteSelected` | `#FF00D1FF` | Piano-roll note border/highlight when selected |
| `noteOutOfScale` | `#FFFF6B57` | Piano-roll note fill when Scale Assist flags it outside the active scale — a warning colour, winning over any per-pitch-class override or `noteFill` |
| `pianoKeyWhite` | `#FFEDEFF3` | Piano-roll keys column — white-key fill |
| `pianoKeyBlack` | `#FF15171C` | Piano-roll keys column — black-key fill |
| `trackMuteOn` | `#FFFFA033` | Timeline track header — `M` button, active state |
| `trackSoloOn` | `#FFFFD23D` | Timeline track header — `S` button, active state |
| `trackArmOn` | `#FFE5484D` | Timeline track header — `R` (arm/record) button, active state |
| `eqKindBell` | `#FF00D1FF` | Parametric EQ band kind: bell (dot ring and chip). The six `eqKind*` tokens are fixed across themes |
| `eqKindShelf` | `#FFF5B94A` | Parametric EQ band kind: low and high shelf |
| `eqKindCut` | `#FFA78BFA` | Parametric EQ band kind: low and high cut |
| `eqKindNotch` | `#FFFF6B9A` | Parametric EQ band kind: notch |
| `eqKindTilt` | `#FF3DDC97` | Parametric EQ band kind: tilt |
| `eqKindBandPass` | `#FF7BE495` | Parametric EQ band kind: band pass |

**Required minimum:** `bg0`, `surface`, `accent`, `textPrimary`, `audioWire`, `modWire`. Every other
colour token is optional and falls back to the Obsidian defaults above. `ThemeLoader::parseTheme`
treats each as an independent optional key (`parseColourKey(..., required=false,
defaults.<token>)`), so a theme JSON written before a token existed keeps loading unchanged and
simply renders that surface in Obsidian's colours until the theme author opts in.

**Why `toolActive`, `accent2` and `noteSelected` repeat `accent`'s literal rather than deriving from
it.** No token in this table dynamically re-reads another token's *live* value at construction, so
each is a static default; a theme that changes `accent` and wants them to follow must set them too.

### cableCategory

A nested object under `colors`, used when cable colouring is set to **By source module** (see
[cables](cables.md#colour-resolution)). Wholly optional, and optional per key — an absent entry
keeps the Obsidian default, so a theme can recolour just the categories it cares about.

| Key | Obsidian default | Modules |
|---|---|---|
| `sources` | `#FFFFB454` | Oscillator, Noise, LFO, Hardware |
| `sequencing` | `#FFC792EA` | Sequencer, Poly Sequencer, MidiKeyboard, Poly MIDI, External MIDI |
| `envelopes` | `#FF7FD962` | ADSR, VCA |
| `filters` | `#FF4FC1FF` | Filter |
| `modfx` | `#FFFF7AB2` | Chorus, Phaser, Flanger, Distortion, Bitcrusher, Ring Modulator |
| `timefx` | `#FF56D4C0` | Delay, Reverb |
| `dynamics` | `#FFF07178` | Compressor, Limiter |
| `utility` | `#FFA0A8B4` | Voice Mixer, Attenuverter |

```json
"colors": {
  "cableCategory": { "filters": "#FF4FC1FF", "timefx": "#FF56D4C0" }
}
```

**These key names are stable identifiers.** They also appear in the user's settings file as part of
a cable-colour override key. They are defined once in `kCableCategoryIds` (`Theme.h`) and read from
there by both `ThemeLoader` and `CableColour.h`, so the two cannot drift. Never rename a shipped id;
change the display label instead.

## Metrics

User-overridable metrics, all optional:

| Token | Default | Meaning |
|---|---|---|
| `cornerRadius` | `10.0` | Module card / panel corner radius (px) |
| `windowRadius` | `14.0` | Top-level window corner radius (cosmetic; a native title bar is in use) |
| `pillRadius` | `8.0` | Button / pill corner radius (px) |
| `padding` | `14` | Card body internal padding (px) |
| `spacingUnit` | `6` | Base grid spacing unit (px) |
| `knobTrackWidth` | `4.0` | Rotary track and value arc stroke width (px) |
| `knobRingWidth` | `3.5` | Outer modulation ring stroke width (px) |
| `borderWidth` | `1.0` | Hairline border stroke width (px) |
| `wireCoreWidth` | `2.5` | Connection wire core stroke width (px) |
| `wireCasingWidth` | `5.0` | Connection wire dark underlay stroke width (px) |

**The rest of `Metrics` is code-only.** These fields govern structural chrome and visual-effect
constants and are **not parsed from user JSON** — `ThemeLoader` silently ignores them, as
unknown-key forward compatibility. Their values come from the C++ struct defaults in
`Source/UI/Theme/Theme.h` only. This is the one authoritative table; the consuming docs link here
rather than repeating it.

| Token | Default | Meaning |
|---|---|---|
| `gridSize` | `8` | Snap quantum, and the alignment-guide activation radius (px) |
| `guideAlpha` | `0.7` | Alignment guide line opacity (0.0-1.0) |
| `guideLineWidth` | `1.5` | Alignment guide stroke width (px) |
| `cornerRadiusSmall` | `4.0` | Pill / small element corner radius (px) |
| `toolbarHeight` | `44` | Toolbar strip height (px) — fits a button's 30 x 24 icon chip 4 px from the top and its 10.5 px caption 2 px below ([toolbar buttons](chrome.md#toolbar-buttons)) |
| `statusBarHeight` | `24` | Status bar strip height (px) |
| `controlPadding` | `4` | Inset around toolbar buttons (px) |
| `minWindowWidth` | `480` | Narrow-mode breakpoint, and the minimum window width (px) |
| `minWindowHeight` | `400` | Minimum window height reference (px) |
| `sidebarCollapsedWidth` | `0` | Library panel width when hidden (px) |
| `librarySidebarWidth` | `200` | Library panel width when visible (px) |
| `aiPanelWidth` | `300` | AI panel width when visible (px) |
| `iconSize` | `16` | Icon render size in library and status-bar contexts (px) |
| `timelinePanelHeight` | `220` | Timeline panel **default** height and minimum drag height (px) — the live height is the user's, persisted under the `timelinePanelHeight` setting key (see [timeline](../timeline/timeline.md#panel-height)) |
| `timelineTrackHeaderWidth` | `240` | Timeline track-header column width (px) — wide enough that the M/S/R/Monitor toggle row and the fold arrow still leave a name like "AI Pad A" whole, so tracks named alike (an A/B pair) stay distinguishable |
| `timelineTransportBarHeight` | `35` | Timeline transport-bar strip height (px) — the bar's 24 px [chips](chrome.md#neutral-chips) sit in its middle |
| `timelineRulerHeight` | `35` | Timeline ruler strip height, top of the lanes region (px) — the strip carries TWO tiled rows, the bar/beat numbers (17 px) and the marker band (13 px); at 24 the marker flag was squeezed to 9 px |
| `timelineSectionStripHeight` | `24` | The Sections strip above the timeline ruler (px); 0 when the strip is hidden. Code-only, not in the theme JSON ([sections](../timeline/sections.md)) |
| `timelineTrackRowHeight` | `56` | The row height BOTH the track-header column and the clip-lane area lay their rows out at — the single source keeping header rows and clip rows aligned. `TimelineTrackHeaderComponent::kRowHeight` is only the headless literal fallback and is kept equal to this default. |
| `timelineAutomationLaneRowHeight` | `40` | One automation lane row folded out under its track (px), scaled by the vertical zoom like `timelineTrackRowHeight` ([automation](../timeline/automation.md#lane-rows)) |

The chrome these govern is [chrome](chrome.md); the alignment-guide constants are
[layout](layout.md#alignment-guides).

## Typography

All optional:

| Token | Default | Meaning |
|---|---|---|
| `uiFamily` | `"Inter"` | Sans-serif family name for UI labels and text |
| `monoFamily` | `"JetBrains Mono"` | Monospace family for value readouts |
| `h1` | `18.0` | Large heading / window title font size (pt) |
| `h2` | `13.0` | Card title font size (drawn in the module's own case) |
| `label` | `10.5` | Knob name / port label / section heading font size |
| `value` | `10.0` | Mono value readout font size |
| `micro` | `8.5` | Smallest caption font size |

Six font families are embedded (SIL OFL): **Inter**, **Manrope**, **IBM Plex Sans** for UI, and
**JetBrains Mono**, **Space Mono**, **IBM Plex Mono** for mono. A user theme may request any of them
by name; any other name falls back to the JUCE system sans-serif.

**Themes never swap font families.** All four built-in themes deliberately use Inter plus JetBrains
Mono. Swapping the embedded typeface *family* at runtime — picking a theme whose font differs from
the currently-loaded one — corrupts text rendering globally on JUCE 8 with macOS CoreText:
already-rendered glyph runs get mis-indexed against the new typeface. Themes therefore differ by
**colour, treatment and glow**, not font.

A user theme may still set a different `uiFamily` / `monoFamily`; that font renders correctly when
the theme is the one **active at app launch**, but live-switching *to* a different-font theme
garbles text until the app is relaunched. Keep `uiFamily` / `monoFamily` at the defaults unless the
theme is meant to ship as a launch default.

**Typeface pre-creation is what keeps a same-font switch clean.** `AppLookAndFeel`'s constructor
pre-creates embedded typefaces for all six families and populates the per-instance `typefaceCache`
before any text is rendered. Creating an embedded typeface for the first time via
`juce::Typeface::createSystemTypefaceFor` *after* the app has already rendered with another font is
what triggers the corruption; pre-loading means `getTypefaceForFont` only ever returns cached
instances, so a live theme switch never triggers a runtime typeface creation.

## Treatment

All optional. The `treatment` object controls the surface rendering style of module cards and wires;
each parameter's visual effect is described in
[theme-authoring](theme-authoring.md#treatment-parameters).

| Token | Default | Type | Meaning |
|---|---|---|---|
| `style` | `"flat"` | string | Surface style: `"flat"`, `"glass"` or `"textured"` |
| `glow` | `0.0` | float `[0,1]` | Accent glow strength — neon wire bloom, selection halo (a selected card's halo is one pixel and stays inside the card's bounds, whose body is only 2 px in: a wider one is cut off straight at the bounds; no Glass top highlight line is drawn on any card (it measured +29/255 over the rows below). Guard: `CardDepthTest.ASelectedCardPaintsNothingOnTheOuterPixelOfItsBoundsAndNoHighlightLine`) |
| `shadow` | `0.6` | float `[0,1]` | Drop-shadow strength under cards |
| `blur` | `0.0` | float `[0,1]` | Glass frost highlight strength (NOT a live blur) |
| `texture` | `0.0` | float `[0,1]` | Brushed-metal striation overlay opacity |

`Treatment` also carries `depth`, the user's Depth setting. It is **code-only**: the theme loader never reads it from a
theme file, and a `depth` key in a theme's JSON is ignored.

### Depth levels

A look setting, **Settings > Appearance > Controls > Depth**, with three levels: **Flat**, **Soft** (the default, today's
look) and **Rich**. It says how much light, shade and lift cards, icons and knobs get. `DepthLevel`
(`Source/UI/Theme/DepthLevel.h`) is the model: persisted ids `flat`, `soft`, `rich` under the settings key `depthLevel`;
a missing or unknown id loads as Soft.

`ThemeManager` owns the choice (`getDepthLevel()`, `setDepthLevel()`). It stamps the level into `treatment.depth` of every
theme it holds, and again into every theme registered, replaced or reloaded later (built-ins, `addUserTheme`, the themes
folder), so `getActiveTheme().treatment.depth` is always the current choice; `initialise()` loads it before registering
themes. `setDepthLevel` does nothing when the level is unchanged; otherwise it stamps, saves and broadcasts once.
`AppLookAndFeel::getDepthLevel()` reads it from the applied theme. A switch of theme keeps the level.

**Cards follow the level.** Module cards, macro cards and mixer columns read `treatment.depth` through one painter,
`CardDepth` (`Source/UI/Theme/CardDepth.{h,cpp}`); the module card's chrome is still drawn by
`AppLookAndFeel::drawModulePanel`, inside the card's zoom-frozen cache, so there is no second drawing path. One light, from
above, and every colour comes from the theme's tokens (the shade is black on a dark theme and `textPrimary` on a light one;
the light on a knob or fader cap is `textPrimary` on a dark theme and white on a light one).

| Level | Module card | Macro card, mixer column |
| --- | --- | --- |
| Flat | A plain fill and the border: no drop shadow, no gradient, no glass sheen, no brushed texture, a plain header | As today (they had no light or shade to drop) |
| Soft | Exactly today's card (pinned pixel for pixel by `CardDepthTest.SoftIsTodaysCardPixelForPixelInEveryTheme`) | As today |
| Rich | Soft plus a deeper inner shade along the bottom, a 1px accent seam under the header (low alpha; none on a light theme), and a drop shadow 1.8 times as strong. No light line runs along the top (it read as a stray white stroke on the card, and a rim on one edge only made the left jacks read closer to the edge than the right ones, `JackInsetSweep`); `CardDepthTest.RichAddsNoLightLineAlongTheTopOrSides` and `CardHeaderChipSweepTest` hold it | Soft plus the inner shade |

Daylight Rich is clean and neutral: the shade is a cool grey, there is no accent seam and nothing orange. A card's drop
shadow is clipped to its component bounds as before, so the stronger Rich shadow shows mostly as a deeper band under the
card; macro cards and mixer columns have no room for one.

**Icon tiles follow the level.** The top bar's chips, the framed icon buttons (card headers, transport) and a lit
accent toggle, and the toast's severity disc read `treatment.depth` through one painter, `IconTileDepth`
(`Source/UI/Theme/IconTileDepth.{h,cpp}`): it adds the Rich layers around each surface's own fill and is a no-op below
Rich, so Soft stays byte-identical. The light comes from `CardDepth`'s tones. The alert box's 64 px icon has its own looks (the third table below), because
Flat drops its disc altogether.

| Level | Top bar chip, framed icon button | Severity disc (toast) |
| --- | --- | --- |
| Flat | A plain fill, no ring, highlight, shadow or glow (Soft's chip is already a flat fill, so the two match) | One plain translucent disc: no radial light, no rim, no shadow under the glyph |
| Soft | Exactly today's chip (pinned pixel for pixel by `IconTileDepthTest` / `ToolbarButtonTest.SoftChipIsTodaysChipPixelForPixelInEveryTheme`) | Exactly today's lit disc |
| Rich | Soft's tile (same fill, silhouette, size and glyph) plus layers only: a faint radial light from the top left (10% of the hue on a dark theme, 16% white on a light one), a 1px hue ring (30%) and a small drop shadow (no highlight along the top edge in any state: it read as a stray white line); an active (lit) tool also gets a faint glow of its hue (16%) and an inset shade along its bottom (22% of the shade tone) (guards `ToolbarButtonTest.ARichChipHasNoTopHighlightUnlitOrLit`, `IconTileDepthTest.TheTilePainterDrawsNoTopHighlightInAnyThemeOrState`). All in `IconTileDepth.cpp` as named constants | Soft plus the ring and a drop shadow |

**Rich keeps every shape (bug kind `look-level-reshapes`).** Rich is Soft plus light and shade: never a different silhouette, size, hue or glyph position. `DepthSameShape.h` holds the guard: each surface is rendered at Soft and Rich in every built-in theme, Soft's footprint must stay painted and Rich may add at most 6 px (shadow, glow) beyond it, the glyph's bounding box must be identical, and the mean pixel delta over the body (outside a 3 px rim band and the alert's border ring) must stay under 8 of 255 per channel. The alert icon also passes the visible-silhouette check (`visibleSilhouettesMatch`): the box of the pixels that stand off the ground by 12, 32 and 64 of 255 (drop shadows left out) is the same at Soft and Rich within 1 px, so Rich cannot add a shape Soft does not show. A box check cannot tell a faint round from a bold one, so the warning also has `TheWarningShowsOnlyItsTriangleAtSoftAndRichInEveryTheme`: nothing stands off the ground (12 of 255, shadows left out) outside the triangle at Soft or Rich, and the old round warning fails it at both levels in every theme. A new Depth-aware painter registers in `IconTileDepthTest.EveryDepthAwareTilePainterIsRegisteredInTheSameShapeGuard` and adds its surface to a same-shape test. Cards and knobs are not tile surfaces and keep their own Rich tables.

**The alert icon follows the level.** `AppLookAndFeel::drawAlertBox` paints the 64 px icon through
`synth::ui::paintAlertIcon` (`Layout/AlertIconPainter.{h,cpp}`) with the applied theme, so it reads `treatment.depth` at
paint time: an alert opened after a switch uses the new level, and an open one fades through the same 200 ms depth fade.
The toast's 22 px disc keeps the table above. Every number is a named constant in `AlertIconPainter.h`.

| Level | Alert icon (64 px, in the warning colour for a warning, the accent for info and question) |
| --- | --- |
| Flat | A bare glyph, no disc, rim or shadow: the filled rounded triangle with "!" (warning) or the filled circle with "i" / "?", the mark cut out in the surface. 1.4 x the glyph a Soft disc holds (52% of 64 = 33.3 px, so 46.6 px), centred on the same point |
| Soft | A warning: Flat's bare triangle (46.6 px, same place) with the small soft shadow (28% black, 2 px down); never a disc round it. Info and question: the toast's lit disc (pinned pixel for pixel against `paintSeverityDisc` by `AlertIconDepthTest.SoftIsTheToastDiscOrTheBareShadowedTrianglePixelForPixel`) |
| Rich | Soft's icon plus light and shade only. A warning keeps Soft's triangle outline exactly and adds a deeper shadow (42%), a top light (30% white fading out by the middle) to a darker foot (16% black) and a fine light line just inside its top edges (70% white fading out by 45% of the height), all clipped to the triangle. Info and question keep Soft's disc and glyph (the 38% to 10% wash, the glyph at 52%, 33.3 px) plus the shared tile layers: a drop shadow, and a 1 px hue ring. The same hue in every theme, Daylight included (no neutral variant) |

The icon colour is still `alertIconColour` (3:1 on the surface), so the glyph and its mark read at every level;
`TheMarkReadsAgainstTheGlyphAtEveryLevelInEveryTheme` and the theme sweep's alert test (every theme at every level) check
it. `AnAlertOpenedAtEachLevelPaintsItsOwnIcon` fails if `drawAlertBox` stops passing the theme.

The glyph keeps its contrast on every layer: `TheGlyphReadsOnItsChipAtEveryLevelInEveryTheme` checks the chip margin as
painted against the glyph colour at 3:1 in every theme and level. `EveryIconTilePainterUsesTheSharedTilePainter` fails
for a new tile painter that skips the shared one. Level changes ride the same 200 ms depth cross-fade as cards; the
tiles add no motion of their own (a chip's hover and press ease is the existing one).

**Knobs and faders follow the level.** Every knob style that has a cap and the fader's cap read `treatment.depth`
through one set of numbers, `ControlDepth` (`Source/UI/Theme/ControlDepth.{h,cpp}`): `capIsFlat`, `capShadowAlpha`,
`capShadowReach` and the rim painters. So a fader cap and a knob cap match at every level: the same share of shadow, the
same reach, the same rim light. One light, from the top left; the rim is `CardDepth`'s rim tone (`textPrimary` on a dark
theme, white on a light one). The level is read in the paint, so a knob repaints no more than it did, and a level change
is the same 200 ms cross-fade as cards ([depth fade](depth-fade.md)); the controls add no motion of their own.

| Level | Knob cap (Classic, Chunky, Analog) and fader cap |
| --- | --- |
| Flat | A flat cap: a plain fill (`surfaceHi` for Classic and the fader; Chunky's cream, Analog's grey), its border, no contact shadow, no gradient, no bevel, no gloss or shine |
| Soft | Exactly today's cap (pinned pixel for pixel by `ControlDepthTest.SoftKnobsAreTodaysKnobsPixelForPixelInEveryThemeAndStyle` and `SoftFaderIsTodaysFaderPixelForPixelInEveryThemeStyleAndSize`) |
| Rich | Soft plus a 1.2px rim light on the cap's top left edge (gone by the middle of the cap) and a contact shadow 1.5 times as strong and 1.6 times as far (offset and blur) |

Neon (a glowing arc and a number) and Ring (LEDs round a flat dark disc, and the Ring fader's pointer dot) have no cap to
light and look the same at every level. The value arc, its glow and the pointer are not touched by the level, so their
contrast is Soft's (`PointerAndValueArcKeepTheirContrastAtEveryLevelInEveryTheme`).
`EveryKnobStyleAndTheFaderGoThroughTheSharedCapLight` fails for a new knob style that skips `ControlDepth` and for a
disc shadow drawn without the shared reach. A look-and-feel knob or fader painter that has a cap goes through it.

**No hover movement.** A card never moves under the pointer at any level. Rich once raised a hovered card by 1.5px
with a transform (`CardHoverLift`); a transform also shifts the card's hit area, so a pointer on its bottom edge flickered
between hovered and not, and the helper is gone. A moving cue is not replaced by a painted one: a hover repaint would
invalidate the card's cached picture for no gain. `CardDepthTest.NoCardMovesOnHoverAtAnyLevel` fails if a card source
brings back a hover transform, and `AHoveredModuleCardKeepsItsTransformAndBoundsAtEveryLevel` hovers a real card at each
level. Mixer columns tile edge to edge and never moved.

A change of level repaints every card through the same look-and-feel change a theme switch sends (which invalidates each
card's cached picture) and cross-fades the window: `MainComponent` pictures itself before the re-skin and fades the
picture out over the result (200 ms, 80 ms under Reduce Motion, none with Animations Off; [depth fade](depth-fade.md)).
The Theme sweep guard below renders every built-in theme at
every level, cards included; `CardDepthTests.cpp` adds the per-level pixel checks and a title contrast check at 4.5:1 over
the seam and shade.

## Contrast

`textPrimary` on `bg0` must meet **WCAG 2.x Level AA**, a contrast ratio of at least 4.5. The
built-in themes all target 7 or above (AAA).

```
lin(c) = c <= 0.03928 ? c/12.92 : ((c+0.055)/1.055)^2.4   // c is a channel in [0,1]
L = 0.2126*lin(R) + 0.7152*lin(G) + 0.0722*lin(B)
ratio = (max(L1,L2) + 0.05) / (min(L1,L2) + 0.05)
```

`Tests/UI/Theme/ThemeTests.cpp` enforces `ratio >= 4.5` for every built-in automatically.

### Buttons

The shared styles are in `Source/UI/Theme/ButtonStyles.h` (`synth::theme`); apply one again after a theme change.

| Style | Use it for |
|---|---|
| Plain `juce::TextButton` | The default, including a card's primary action (filled with the accent). |
| `applyOutlinedStyle` | A second action beside a primary one. |
| `applyChipStyle` | A small choice or suggestion that sits in content and must read as a button: a follow-up suggestion, the reply quote. 12 px text, `surfaceHi` fill, accent while lit. |

**The 3:1 control edge.** The 1 px edge of every button, chip, combo box and mixer strip comes from
`theme::controlEdge(colours, fill)` (`UI/Theme/ControlEdge.h`), never from the raw `border` token, which stays the
hairline of panels and dividers. The edge reaches 3:1 (WCAG 1.4.11) against `bg0`, `bg1`, `surface`, `surfaceHi` and
the selected strip's wash (translucent colours drawn over `bg0`), and against the control's own fill where one colour
can do both. A lit fill that already stands out from all of those is its own edge; one stepped in under the focus ring
is not. Pass a backdrop the list lacks: `applyChipStyle(button, colours, {backdrop})`. `ControlEdgeContrast*`
(`PanelEdgeContrastTests.cpp`) sweeps the shared styles and every button, combo and strip of the window.

### Suggested controls

A control the app suggests using next (the piano roll's [Fix clip](../timeline/clips.md#fix-clip) buttons) is painted
through `Layout/Suggested.h`, never at the call site. A chip takes `ChipState::suggested` (0 to 1): an accent tint over
its surface (24%, 38% hovered), text and glyph mixed towards the accent (`suggestedInk`), and a 6 px dot at the top
right corner (`paintSuggestedDot`), so the state never rests on colour alone. A chip that is also on keeps its full
accent fill and its dot takes the text colour. In a menu, `addSuggestedMenuRow` gives a row the dot and a count. The
light fades in over 250 ms and out over 220 ms, and never blinks.

## Destructive rows

A menu or popover row that deletes or removes something is red with a bin glyph, takes a red wash on hover and has a line above it (two such rows in a row share the line). One helper draws it, `UI/Layout/DestructiveRow.h`: add popup menu rows with `addDestructiveItem` (the app's `drawPopupMenuItem` recognises the marker colour), and a popover that paints its own rows (the EQ band type menu, "Delete port") takes `destructiveInk`, `destructiveHoverFill` and `paintBinGlyph`. The ink is the theme's `error` moved until it reads 4.5:1 on the ground and on the hover. Rows that only take something out of a group or list ("Remove from Macro", "Remove from favourites", "Hide the lanes") stay plain. `DestructiveRow.*` in `MenuCornerTests.cpp` holds the contrast and fails for a Delete or Remove row added without the helper.

## Colour-code kinds

Every type label in the app is colour-coded: one hue per kind, so a row's kind reads at a glance without reading the
word. The rule holds for any new kind label (a chip, a tag, a badge naming a type): give it a slot in the table
below, never the muted text colour. The row tags of the + Add lists and Cmd+K are the first user. A tag is 11 px bold in
a 17 px box (the 24 px row is unchanged), its outline and text in the kind's hue over a faint wash of the same hue
(`kTagWashAlpha`, 12 %). The hues are the eight `cableCategory` tokens of the active theme (deepened a step on a light
theme), so each theme tunes them; `New` uses `textPrimary`. A tag that is not in the table falls back to `textMuted`,
and a test fails for any tag the code can set that does.

| Tag | Hue slot (`cableCategory`) |
| --- | --- |
| Module | Filters |
| Snippet | Filters |
| Track | Envelopes |
| Preset | Modulation FX |
| Track preset | Modulation FX |
| Bus preset | Modulation FX |
| Marker | Sources |
| Action | Sequencing |
| Project | Utility |
| Template | Utility |
| View | Utility |
| Setting | Utility |
| New | text (`textPrimary`) |

Kinds that mean nearly the same share a hue: Module and Snippet (a snippet is modules), the three preset tags, and View,
Setting and Project (the app's own); no other two kinds share a hue. The table lives in `Source/UI/Layout/TagHue.cpp`; `Tests/UI/Layout/TagHueTests.cpp` holds it to
this table and checks 4.5:1 contrast of every tag on the row and on the highlighted row in all four themes.

## Where files live, and how reload works

| Location | Description |
|---|---|
| `themes/obsidian.gtheme.json` | Reference/example JSON, shipped in-repo for docs and round-trip tests. NOT loaded at runtime. |
| `assets/fonts/*.ttf` | Embedded font files (SIL OFL). Only the app target links them; tests use JUCE default fonts. |
| The user themes folder | `*.gtheme.json` files placed here are loaded at startup and on Reload Themes — paths in [theme-authoring](theme-authoring.md#find-the-user-themes-folder) |

**At startup** the built-in themes are registered first (obsidian, neon, warm, daylight), then user
themes are loaded from the folder. If two user themes share the same `id`, the second file overwrites
the first in the list.

**On reload**, pressing Reload Themes clears previously-loaded user themes, preserves the built-ins,
and re-scans the folder. If the active theme was a user theme that has since been deleted, the
manager falls back to Obsidian and broadcasts a change.

**Persistence**: the active theme `id` is stored under the key `"themeId"` in the shared
`ApplicationProperties` — the same settings file used for audio device and AI preferences. No second
file is created.

**A theme change triggers exactly one re-skin pass**: `applyTheme()` remaps all JUCE ColourIds,
`sendLookAndFeelChangeMessage()` propagates `lookAndFeelChanged()` to all child components, then a
single `repaint()` is requested. Because module cards are buffered through
`synth::ui::ZoomFrozenCachedImage` (see [rendering](rendering.md)), only their cached images are
invalidated and re-rendered once. No animation loop or per-tick repaint is added.

## Themed widgets

**One shared component per control.** Every control in the app (knob, fader, button, icon button,
toggle, chip, combo, tab, fold arrow, colour swatch, menu) is drawn by ONE shared implementation:
an `AppLookAndFeel` override, an `IconLibrary` icon, or a shared widget class under
`Source/UI/Layout/`. A surface never paints its own copy of a control, so changing a control's look
in one place changes it everywhere. Each shared control also has a card in the AgentSynth Design
System (the design reference kept in step with this code); a look change updates both together. A
new control kind gets a shared implementation and a design-system card first, then its call sites.
Hand-drawn copies that predate this rule are being folded onto the shared ones.

**Tick toggles** (`AppLookAndFeel::paintTickToggle`, the confirm window's "Remember my choice" box) draw their box as a mark
on the window surface: the outline (off) and the fill (on) are pushed to 3:1 against it with `readableOn`, against the alert's
own `backgroundColourId` inside an alert and `windowBackgroundFor(theme)` elsewhere, so a theme's hairline `border` colour
never leaves the box invisible on a dark surface. The outline stroke lies inside the box, so its outer edge is the box's left edge
(`kTickToggleBoxInset`, `TickToggleMetrics.h`, is how far in from the component the box starts).

**Alert windows are themed.** `AppLookAndFeel::applyTheme` maps `AlertWindow::backgroundColourId` to `windowBackgroundFor(theme)` (the surface over the opaque page colour, so Neon's translucent surface never shows the canvas through the text; Neon adds a faint sheen band a little below the top edge for the glass look),
`textColourId` to `textPrimary` and `outlineColourId` to `border`; V4's stock dark surface would hide the themed text
of a window's custom components (the confirm window's checkbox) on every light theme.
`AppLookAndFeel::drawAlertBox` (`AppLookAndFeelAlertBox.cpp`) draws the icon in place of JUCE's oversized translucent
shape that stuck out past the corner: a 64 px icon (the size macOS and Logic give theirs), painted by
`synth::ui::paintAlertIcon` (`Layout/AlertIconPainter.h`), which follows the Depth level (see [Depth
levels](#depth-levels)); a warning is a bare triangle at every level. For info and question at Soft it is the lit disc of `synth::ui::paintSeverityDisc` (`Layout/ActionGlyphs.h`), the same
painter a toast uses at 22 px. The disc is the icon
colour lit from the top left (38% to 10%) with a 1 px rim at 45%; a rounded glyph fills 52% of it with a small soft
shadow (a triangle with "!" for a warning, a circle with "i" for info, "?" for a question, "x" for a toast error; the
mark inside is drawn in the surface colour so it reads as a hole), and the warning triangle sits 1.3/24 higher so it
looks centred. The icon column is one token pair in `AlertIconBounds.h`: the text starts at `kAlertTextLeft` (109 px)
and `makeRoomForAlertIcon` (called from `createAlertWindow`) widens the window by `kAlertColumnGrowth` and, for a short
text, lowers the buttons until the disc clears them. `synth::ui::alertIconBounds` places the disc 18 px before the
text, its centre on the middle of the title line and first message line as the alert's `TextLayout` measures them (a title with no message: the gap under the title), never outside
the box. `synth::ui::alertIconColour` colours it: the theme's `warning` for a warning (the token a warning toast uses),
`accent` for info and question, pushed toward black or white by `readableOn` until it reads at 3:1 on the alert surface
(Daylight's orange comes out darker). The theme sweep checks the size, the position, the clearance from the buttons,
the colour and the contrast in every theme.

**Which icon an alert takes.** A question whose answer can lose work (a button that discards, deletes, removes or
replaces something) is a `WarningIcon`; a choice with nothing to lose (Collect & Archive, the MIDI export range, "Load
Patch", whose Replace arm asks the unsaved-changes warning first) is a `QuestionIcon`. The MIDI Remote panel's prompts
take theirs from `MidiRemotePanelComponent::promptIconFor` (only auto-detect's "Next" is a question).
`AlertIconChoice` (`Tests/UI/Theme/AlertIconChoiceTests.cpp`) reads `Source/` and fails a question alert with a
Discard, Delete or Remove button, or with a button label it cannot read.

**Windows are opaque and themed.** `synth::theme::windowBackgroundFor(theme)` is the one window background: `bg0` made
opaque with `surface` laid over it, so a translucent surface (Neon's glass) never lets the desktop or JUCE's light grey
show through. `PopupMotion::launchDialog` sets it on every dialog unless the caller chose a colour (JUCE's default
light grey showed through the shape window's grow and shrink), `DetachedPanelWindow` on every detached panel, and
content that fills its whole window (the shape window's `ShapeListEditor`) paints it and is opaque. Each one updates
on a theme switch (`lookAndFeelChanged`). `ShapeWindowThemeTests` checks every built-in theme.

**Theme sweep guard.** `Tests/UI/Theme/ThemeSweep/` renders every dialog, the detached panel window, the alert box,
every module card and the main shell in each built-in theme at each Depth level (`sweepThemes()`; a theme at Flat or Rich
is named `<id>@flat` / `<id>@rich` in findings and PNGs, and is not compared with Daylight, being Daylight) and checks that the probe pixels in their background areas
are opaque, are not one of JUCE's default window colours and differ between Daylight and the other themes (so a
hard-coded colour shows), and that every visible, enabled Label, TextButton, ToggleButton and ComboBox draws its text
at 4.5:1 or better over the background rendered behind it (disabled controls are exempt). Cards need nothing from you:
the sweep walks every key of the module factory, so a new module type joins at once. A dialog or window is found by
scanning `Source` for `PopupMotion::launchDialog(` and `DocumentWindow(`: a new call site fails
`ThemeSweep.EveryDialogCallSiteIsRegistered` until it gets a line in `ThemeSweepSurfaces.cpp` (an opener that builds the
same content with the same options as the call site, or an exemption with a reason). Findings that are known and
ticketed sit in `kKnownGaps` in `ThemeSweepTests.cpp`; the list is shrink-only: a new finding fails, and so does an
entry that no longer fails ("fixed - remove it from kKnownGaps"). With `AGENTSYNTH_WRITE_THEME_PNG` set the sweep (and
`ShapeWindowThemeTests`) also writes one PNG per surface and theme to `build-ci-local/theme-sweep/` under the working
directory. The popovers have their own sweep, `ThemeSweepPopoverTests.cpp`: `ThemeSweepPopovers.EveryPopoverContentIsListed` fails when a content class named in `PopoverRegistry.h` is neither rendered nor exempt with a reason (the exempt list is shrink-only), and the pen's shape flyout is rendered in every theme to check an opaque panel in the popover's ground and 4.5:1 for each row's name and shortcut. It also holds the popover's ground and line against the card ([card-popovers](card-popovers.md#how-it-stands-out-from-the-card)). A glyph a control paints in `paint()` is not text, so the text check cannot see it:
`ThemeSweepGlyphTests.cpp` renders such controls (today the timeline's clip sizing button, in each of its modes) in every
built-in theme and requires each mode's icon to differ at one fixed size and its menu-mark notch to stay in the chip's corner.
A new control that shows its state only as a painted glyph joins that file.
`ThemeSweepToolbarIconTests.cpp` builds the theme on the root first and constructs each icon host (the mixer toolbar,
the clip sizing button, a plain toolbar button, the mixer icon button) afterwards, since the other sweeps build
widgets already attached and cannot see a glyph baked under the default look and feel; the glyph must carry the
theme's colour in every theme.
`ThemeSweepConfirmBoxTests.cpp` renders the confirm dialog's tick box (built by `buildConfirmChoiceWindow`) in every sweep
theme, unticked and ticked, and measures from the pixels that the box's outline (off) and fill (on) read on the alert
surface at 3:1, its label at 4.5:1, and that its left edge is the message text's left edge.
The popup menu's section titles (`addSectionHeader`) use `PopupMenu::headerTextColourId`, set to the theme's muted
text; `MenuCornerTests` requires 4.5:1 against the menu surface in every theme. The sweep renders no open menu, so a
new menu colour id needs its own check there.

**Focus ring and active-tab icons.** `FocusRingConsistencyTests.cpp` runs in every built-in theme: the ring paints at
`focusRingThickness`, the fader's ring matches it, the active dock tab's ring has its gap band, and the swap and detach icons
on the active tab (an `IconButton` inside a toggled-on `TextButton`) read at 4.5:1 against the tab's accent fill
(`glyphColourFor` picks white or black through `readableTextOn` when the themed glyph colour does not).

**Colour fallbacks go through `themeOf`.** A control with no `AppLookAndFeel` above it (a headless
test, a component not yet parented) reads its colours with `synth::theme::themeOf(component)`, which
returns the active theme or a default-constructed `Theme`. Never write the colour as a literal in a
`lf ? theme colour : juce::Colour(0x...)` fallback: that leaves the control on the dark theme's cyan or
white in a light or custom theme. `scripts/check-ui-caps.sh` rejects the default accent and text
literals outside `Source/UI/Theme/`; a fixed product colour (not a fallback) opts out with a trailing
`// not-fallback: <reason>`.

The shared icon button, chip, fold arrow, key toggle, colour swatch and text link, then the stock-widget overrides
implemented in `AppLookAndFeel`:

- **IconButton** — `synth::ui::IconButton` (`Source/UI/Layout/IconButton.h`) is the one icon-only
  button: transport, play/stop in the status bar, the mixer-zones eye, the macro-port delete X, the
  help popup's pin and close, and the lane/modulator "..." menus all use it. It is a `juce::Button`
  holding a `synth::theme::Glyph`, with five styles: `Framed` (surface fill and border), `Bare`
  (nothing until hovered, then a faint wash), `Round` (circular accent wash), `Danger` (error wash
  and glyph on hover) and `Pill` (the text button's pill, solid when on, for a toggle among text toggles,
  painted by `paintGlyphPill`, as the icon-only Play clip is). `AppLookAndFeel::drawIconButton` paints the first four with ONE colour ladder,
  the same one `drawDrawableButton` uses for its icons: disabled `textDisabled`, on
  `setOnColour(...)` or `accent`, hover/press `textPrimary` (`error` for `Danger`), rest `textMuted`;
  `IconButton::glyphColour()` exposes it. `setGlyphWhenOn` swaps the glyph with the toggle state
  (play to stop, eye hidden to open, pin to pinned). The glyphs are paths in
  `Source/UI/Theme/IconGlyphs.cpp`, not `IconLibrary` SVGs, so they render in the headless test build
  where the embedded SVGs are null; use `IconLibrary` for any icon that needs an SVG and `IconGlyphs`
  for these drawn ones. The button never sets its own title, tooltip or description, and outside any
  `AppLookAndFeel` it paints with a default `Theme`. It lives in `Core` (not `AppUI`) because
  `StatusBarComponent` uses it.
- **Button states** — every button the shared drawing paints eases between its states instead of snapping:
  text buttons (`drawButtonBackground` / `drawButtonText`), `DrawableButton`s (`drawDrawableButton`), `IconButton`s
  (`drawIconButton`, all four styles) and toggle buttons (the tick box and the footer pill). The states are
  rest, hover, press, toggled-on and disabled; hover, press and toggled-on ease everywhere, disabled on text
  buttons only (`Amounts::off`); elsewhere it is instant. The ease
  is `synth::ui::ButtonStateEase` (`Source/UI/Layout/ButtonStateEase.h`): the look-and-feel calls
  `ButtonStateEase::update(button, hot, down)` from its draw function and blends each colour with
  `ButtonStateEase::blend(amounts, colourFor)`, where `colourFor(on, hot, down)` is the colour that state settles
  to, so the settled look is exactly the old one. The ease lives on the button (a component property), so a
  button's owner writes no code for it and a new button type that uses the shared drawing gets it for free; a
  button with its own `paintButton` (a chip, a swatch) calls the same two functions to join in. 110 ms in
  (`easeOutCubic`), 90 ms out (`easeInCubic`), retargeting from the current amounts so a reversal never jumps;
  80 ms under Reduce Motion (colours only, nothing moves); Animations: Off and any button that is not on screen
  (headless tests, pixel goldens) land on the final state at once, so a draw with no VBlank reads the final
  look. Frames run only while a tween runs and repaint only that button. A `DrawableButton`'s icon image is a
  child the owner tints itself (`setImages`), so it still swaps instantly with the state. Two more states ease
  the same way, set as button properties: mixed (`kMixedProperty`) and ringed (`kRingProperty`): a 2 px edge in
  `buttonOnColourId` and the label in it, the middle left empty, for a state the button does not hold itself (the
  ringed M of a track muted by its folder, [muted looks](../timeline/tracks.md#muted-looks)). The solid on fill
  draws over the ring, so a ringed M that is also pressed fills in.
- **On/off switch** — `synth::ui::SwitchGlide` (`Source/UI/Layout/SwitchGlide.h`) is the one hand-painted switch (a
  pill with a round knob; the Cmd+K rows and every switch-styled toggle use it). A `juce::ToggleButton` marked
  `AppLookAndFeel::kSwitchToggleProperty` (the Preferences rows and the Appearance family toggle) is drawn by
  `paintSwitchToggle` through the static `SwitchGlide::paintAt`, eased by its button state, with the label after the
  pill, a focus ring round the pill and 3:1 contrast against the window (`ThemeSweepSwitchToggleTests`). The owner holds one, calls `retarget(on, animate)` when its state
  changes and `paint(g, pill, colours)` from its own paint, with the colours passed in. The knob slides and the fill
  fades with the same timing as button states (110 ms in, 90 ms out, 80 ms under Reduce Motion, none under
  Animations: Off); `animate` false (a first bind, another entry on a recycled row) or an owner off screen lands at
  once. No second switch is painted by hand (`ModMatrixPickerSwitchGlideTests` scans Source for one).
- **Toolbar button** — `synth::ui::ToolbarButton` (`Source/UI/Chrome/ToolbarButton/`) is the top
  bar's button: a group-coloured chip, a multi-role glyph and a caption, painted by
  `AppLookAndFeel::drawToolbarButton` (free function `paintToolbarButton` outside any
  `AppLookAndFeel`). See [toolbar buttons](chrome.md#toolbar-buttons).
- **Side-pane toggle** — `SidePaneToggleButton` is a [neutral](chrome.md#neutral-chips) `ToolbarButton` whose glyph is
  `Glyph::SidePane` (a window with a divider after its left strip) while the pane is closed and
  `Glyph::SidePaneOpen` (the strip filled) while it is open. It keeps its tooltip, title, description and its binding
  to the pane.
- **Chip** — `AppLookAndFeel::drawChip(g, bounds, ChipState)` (free function `synth::theme::paintChip`,
  which a control outside any `AppLookAndFeel` calls with a default `Theme`) paints the chip surface and
  nothing else: `surface` fill (`surfaceHi` when `raised`, `toolActive` when `active`), brighter on hover
  (0.12) and press (0.25), or darker when the fill is light so a white chip still shows them, a 1 px `border` outline (`warning` at 0.7 alpha when `warning`), the
  `cornerRadiusSmall` radius. It returns the fill so a caller can pick a contrasting label colour. The
  track channel chip, the routing pane's combo buttons and the piano-roll header chips draw their
  background with it and add their own content (meter and name, value and chevron, glyph or word). The
  chevron of a chip combo and of `drawComboBox` is the one `paintComboChevron`.
- **Fold arrow** — `AppLookAndFeel::drawDisclosureChevron(g, area, openness, highlighted)` (free function
  `synth::theme::paintDisclosureChevron`, which a call site outside any `AppLookAndFeel` calls with a
  default `Theme`) is the one arrow every fold uses: the module library's section and format headers, the
  help popup's sections, the settings and preferences section headers, the macro card and the open macro's
  collapse button, and the track header's automation fold arrow. It is a filled triangle path filling
  `area` (an 8 px square, 6 px for a library format sub-header), so it never depends on a font's arrow
  coverage. `openness` 0 is closed (points right), 1 is open (points down) and values between are the
  triangle turned through the quarter turn, so a call that animates its fold passes the animation
  progress and the arrow turns with it. The colour is `textMuted` at rest and `textPrimary` while
  highlighted; a call site never picks its own, except the macro hull's collapse button, which draws on
  the macro's own colour and uses a fixed contrast colour. The `FoldAllButton` strip button is a text
  link, not an arrow, and the combo chevron above is a different control.
- **Key toggle** — `AppLookAndFeel::drawKeyToggle(g, toggle, isBlackKey, highlighted, down)` paints a
  `juce::ToggleButton` as a piano key (the scale assist panel's custom-scale pitches): `pianoKeyWhite` or
  `pianoKeyBlack` fill, `accent` while on, a `textPrimary` wash at 0.10 (hover) or 0.20 (press), a `border`
  outline, the note name in the contrasting colour, and the accent focus ring. Outside any
  `AppLookAndFeel` the same code runs with a default `Theme`.
- **ColourSwatchButton** — `synth::ui::ColourSwatchButton` (`Source/UI/Layout/ColourSwatchButton.h`) is a
  `juce::Button` filled with its public `colour`, painted by `AppLookAndFeel::drawColourSwatch`: a
  `border` outline, a brighter fill and a `textPrimary` ring on hover, a darker fill on press, the accent
  focus ring. A right-click calls `onRightClick` (never `onClick`) when it is set. The favourites shelf in
  the colour picker, the timeline track header's colour swatch and the macro port dialog's port colour
  swatch are all this class; the last two add their own mouse and arrow-key handlers on top. It sets no
  title, tooltip or description. It lives in `Core` next to `IconButton`.
- **TextLinkButton** — `synth::ui::TextLinkButton` (`Source/UI/Layout/TextLinkButton.h`) is the one text
  link ("Show all", "Show on canvas"), painted by `AppLookAndFeel::drawTextLink`: `accent` text, brighter
  and underlined while hovered (never underlined at rest), dimmed while disabled. The justification is a
  constructor argument (the mixer's "Show all" is right-aligned, the routing pane's links left-aligned),
  and the underline follows it. Text on a left or right edge sits `kTextLinkPadX` (4 px) in from it; the focus ring
  is the measured text grown by `kTextLinkPadX`, the control's full height (so it hugs the text however wide the link is,
  and is flush with the bounds of a link sized to its ideal width, which the routing pane's links are; the control must be tall enough
  to keep the text clear of the ring),
  and `getIdealWidth()` (text + both pads) is the width to give a link that must not truncate. The text is its accessible title; description, tooltip and focus policy
  stay with the call site. It lives in `Core` next to `IconButton`.
  **Roles (`TextLinkRole`, third constructor argument).** A button that is a word or two names what it is for. `Link` is
  the look above and is only for what opens a web page (View licence, What we collect). `Secondary` is the quiet card
  pill: the chip fill (`surfaceHi`, the chip's 12 percent hover and 25 percent press shift, darker on a light theme), a
  1 px border that steps to `textDisabled` on hover, `textPrimary` 11 px text, radius `cornerRadiusSmall`, up to 20 px
  high and as wide as its control, which callers size to `getIdealWidth` (text plus `kTextLinkPillPadX`, 8 px, each side), centred in
  the control's height so a row shorter than a pill keeps its row; the shape never depends on the text. `Primary` is the one filled accent pill of a card
  (Get Pro, Continue with synths): `accent` fill across the whole width, 28 px high, 13 px bold `iconInk` text, radius
  `pillRadius`, its fill stepped in from the focus ring. Pills ease hover and press through `ButtonStateEase` (110 ms in,
  90 ms out; 80 ms under Reduce Motion) and dim to 40 percent with no reaction when disabled. A new button
  declares its role; `TextLinkRoleGuardTests` fails a `TextLinkButton` with none outside its short list of true links,
  and any `juce::HyperlinkButton` (bug kind plain-text-button).
- **SnapToggleButton** — `synth::ui::SnapToggleButton` (`Source/UI/Chrome/ToolbarButton/ToolbarButton.h`) is the one button that
  switches snapping, on the timeline transport bar, the curve window and both Snap switches of the shape editor: a
  `ToolbarButton` with the Snap icon on an Edit-group chip, named "Snap". Each surface sets its own layout, caption,
  tooltip (starting "Snap to grid" or its own name) and toggle behaviour; `SnapToggleButtonTests` fails on any other
  button built with the text "Snap". It lives in `Core` next to `ToolbarButton`.
- **ComboBox** — `drawComboBox` (pressed/disabled states, drawn chevron arrow, and the shared focus ring from
  `FocusRing.h` when it holds keyboard focus; the routing pane's `RoutingComboButton` paints the same ring),
  `drawComboBoxTextWhenNothingSelected` (muted placeholder text).
- **PopupMenu** — `drawPopupMenuItem` (separator hairline, highlight fill, drawn tick checkmark,
  submenu chevron, disabled dim). It also paints a 14x14 waveform glyph left of the item text for
  waveform combos; `drawComboBox` renders the selected waveform glyph in the closed combo, and
  `positionComboBoxText` shifts the label right when the selected item carries a glyph.
  `drawPopupMenuBackground` draws the rounded surface and border (the same background serves
  ComboBox dropdowns). JUCE's menu window fills itself white and turns opaque whenever
  `PopupMenu::backgroundColourId` is fully opaque, which showed square white corners behind the
  rounded shape; the theme therefore sets that colour to the surface at alpha 0.99, so the
  window is non-opaque and the corners stay transparent in all four themes. (Platforms without
  semi-transparent windows still get an opaque window; JUCE decides that.)
- **Rotary sliders (the knob)** — `drawRotarySlider` (`AppLookAndFeelSliders.cpp`) keeps the disabled/dimmed
  transparency layer and the focus ring and hands the drawing to `paintKnob` (`AppLookAndFeelKnobStyles.cpp`,
  `KnobPainter.h`, with Chunky and Analog in `AppLookAndFeelKnobStylesChunky.cpp` /
  `AppLookAndFeelKnobStylesAnalog.cpp` and the shared geometry in `KnobPainterInternal.h`), one painter
  per `KnobStyle`, in picker order: **Classic** (the default: a deep body lit from the top left with a soft
  drop shadow and a bevel rim, a glowing tip at the end of the value arc and a small tick at 12 o'clock),
  **Chunky** (persisted id `hardware`: a ten-lobed flower skirt in the value colour that turns with the
  value, a cream cap with a gloss highlight and a fat dark pointer), **Analog** (a realistic machined
  knob: knurled black skirt, brushed-metal cap and a white line over a printed eleven-tick scale; no value
  arc and no value colour, so it ignores "Colour controls by module family"; the scale's numbers -- 0, 5,
  10, or -5, 0, +5 when bipolar -- print only on knobs at least `kAnalogNumbersMinSize` (55 px) wide, so
  never at card size), **Neon** (no body: a thick glowing arc, a bright tip and the value as a percentage
  in the middle) and **Ring** (fifteen LEDs round a small dark body, lighting one by one as the value
  rises, the leading one part lit). Neon and Ring light up gradually: arc, tip, number and LED glow are
  dim at the origin and full at the end. The glow does not depend on the theme, so Obsidian and Daylight
  (glow 0) still glow; a theme whose glow is above `kNeonMinGlow` brightens Neon further
  (`neonGlowStrength`, `KnobPainter.h`, which the Neon fader's bloom also uses: `max(treatment.glow,
  kNeonMinGlow)` scaled by `0.3 + 0.7 * value`). Classic and Chunky keep a theme-driven arc glow.
  Classic, Chunky and Analog caps, and the fader cap, follow the Depth level through `ControlDepth` (see
  [Depth levels](#depth-levels)); Neon and Ring have no cap and do not.
  Saved settings from removed styles load as their successors: `polished` as Analog, `soft` as Chunky;
  any other unknown id as Classic. **Bipolar knobs**: a rotary slider whose range is symmetric round zero
  (pan, pitch, octave, fine tune; not detune, which is 0 to 100) is drawn bipolar: `knobOriginFor`
  (`AppLookAndFeelSliders.cpp`) passes the slider's proportion of zero as `paintKnob`'s `origin01`, and
  every style draws its value arc (or Ring its LEDs) from 12 o'clock out to the value's side, nothing
  at zero, with the light growing with the distance from the centre; Ring keeps its top LED as a pale
  zero mark and Neon's number is signed. Every style shares one geometry (arc radius
  `size/2 - knobTrackWidth`, body radius `0.26 * size`, the 270 degree
  sweep) so the modulation ring and its anchors never move. The value colour is `accent`, or, when
  "Colour controls by module family" is on and the knob sits in a module card, `familyHue(colors, category)`:
  `ModuleComponent` sets the `knobFamily` component property (its `ModuleCategory` as an int) on itself and
  `AppLookAndFeel::knobValueColour` walks the parent chain for it. The choice is `KnobAppearance`
  (`KnobStyle.h`), stored under the settings keys `knobStyle`, `faderStyle` and `knobColourByFamily`, picked in
  Settings > Appearance > Controls (`KnobStylePicker`: a Knobs row whose previews call the same `paintKnob` and a Faders row painted by `fader::paint`), and pushed
  into the shared `AppLookAndFeel` by `MainComponent` at startup and on every settings write (a change
  re-skins the whole tree, as a card's knobs are painted into its cached image). Faders take their own
  style (`KnobAppearance::faderStyle`, picked apart from the knob style; a saved setting with no `faderStyle` loads it as the saved knob style): `drawLinearSlider` passes `KnobAppearance::faderStyle` and
  `knobValueColour(slider)` into `fader::paint`, so a card fader takes its module's family hue and the
  mixer and controller surfaces keep `accent` (see the Linear sliders entry below).
- **Linear sliders (the fader)** — `drawLinearSlider` (`AppLookAndFeelFader.cpp`, geometry in
  `AppLookAndFeelFader.h`) draws every `LinearVertical` / `LinearHorizontal` slider (the Bar styles
  route the same way) as a fader: a recessed slot (`bg0`, 1 px `border`, 2 px longer than the travel
  at each end), an `accent` fill from the bottom (left) to the cap centre, and a pill cap with a
  `surfaceHi` to `knobBody` gradient, 1 px outline (`textDisabled` at rest: `border` is too close to
  the fill on dark themes), a cheap offset drop shadow (35% black
  scaled by `treatment.shadow`) and a 1.5 px `knobPointer` centre line, the exact value position. The size
  follows the slider's real bounds: **large** (slot 6, cap 30x14) for a vertical slider at least 64 px
  wide and 40 px tall (the mixer strip), **small** (slot 4, cap 18x7) for any other vertical one (the
  56 px controller-surface cell), **medium** (slot 4, cap 10x18) for a horizontal one, the cap
  shrinking when the bounds are shorter. `getSliderThumbRadius` insets the travel by half the cap plus
  2 px so the cap is never clipped, and `MixerFaderSlider`'s drag maths reads the same inset through
  `getSliderLayout`. The five styles each have a fader draw path (`fader::State::style`, the fill
  colour in `fader::State::valueColour`; Classic is the look described here): Analog adds a soft
  inner shadow, eleven tick dots beside the slot lit up to the value, and a fill brightening from 60%
  to full at the cap; Chunky a `knobSkirt` slot and a cap with a `knobCapHighlight` sheen and two
  grip lines; Neon a bloom round the fill (same glow rule as the knob) and a flat `knobBody` cap with a centre
  line in the fader's colour; Ring 2 px lines for slot and fill and a round `knobPointer` dot for the
  cap. Travel, slot length, cap
  rectangle and `getSliderThumbRadius` are identical in every style, so hit-testing never moves.
  States: hover outlines the cap in `textMuted`, a pressed mouse in `accent`,
  keyboard focus adds the shared focus ring (`focusRingThickness`, 1.5x the border weight, 2.5x on a light theme) `kFocusRingGap` (3 px) outside the cap, disabled dims everything to 45% with a
  `textDisabled` fill. No colour token is specific to it, so every theme gets a matching fader. There
  is no readout bubble, tick marks or "automated" marker: the mixer has its own dB readout label and
  controller-surface faders are display-only.
- **ScrollBar** — `getDefaultScrollbarWidth()` returns 6 px; `drawScrollbar` (slim track and thumb
  with hover and press states); `drawScrollbarButton` (triangle arrows, for Windows and Linux
  parity).
- **TabbedButtonBar** — `drawTabbedButtonBarBackground` (bg0 fill plus a hairline at the
  content-facing edge per orientation); `drawTabButton` (active tab: rounded top corners plus an
  accent indicator; hover: surface tint; inactive: border hairline). `tabOutlineColourId` is mapped
  in `applyTheme()`.
- **ListBox** — `backgroundColourId`, `textColourId` and `outlineColourId` mapped in `applyTheme()`.
- **TooltipWindow** — a single `juce::TooltipWindow` is owned by `MainComponent` (member
  `tooltipWindow{ this }`). The tooltip `ColourIds` and the `drawTooltip` override live in
  `AppLookAndFeel`; this instance is what causes them to take effect. Feature code calls
  `setTooltip()` on individual controls. **No second `TooltipWindow` should be created anywhere
  else**, apart from the pop-up menu switch rows' own ([Menu switch rows](#menu-switch-rows)).

**MidiKeyboardComponent is themed by the card, not by `applyTheme()`.** `juce_audio_utils` is not
linked into `Core` — it would bloat the headless test binary — so `AppLookAndFeel::applyTheme()`
cannot map `MidiKeyboardComponent` ColourIds. The on-screen keyboard is themed instead by
`ModuleComponent::applyKeyboardThemeColours()`, at card construction and again from
`lookAndFeelChanged()` on every theme switch, using the same `bg1` / `surfaceHi` / `border` /
`accent` / `textPrimary` tokens the piano-roll key column uses.

The assistant panel's chat bubbles and debug console still pick their colours from hardcoded
literals rather than tokens, so they do not re-skin with the rest of the app.

### AI chat panel colours

The assistant panel (`Source/UI/Assistant/`) draws nothing from a literal colour. `ChatPalette.h` resolves every chat
role from the theme's tokens (`makeChatPalette`, or `chatPaletteFor(component)` from the component's look and feel;
outside the app's look and feel it falls back to the default Obsidian tokens):

| Role | Token |
|---|---|
| Upgrade to Pro button | fill `hueViolet`, text `iconPaper` (white or black when that does not reach 4.5:1) |
| Cancel button | fill `error`, text as above |
| Debug console | background `bg0`, text `success` nudged to 4.5:1 |
| Bubbles | user `accent`, assistant `surfaceHi`, faded by the existing alpha gradient |
| "YOU" caption, Pro plan badge | `accent` nudged to 4.5:1 on the panel surfaces |
| AI caption, timestamps, waiting line, placeholder, status lines | `textMuted` nudged to 4.5:1 on the panel surfaces |
| Panel fill | `bg0` |

No new token was needed. The panel and each bubble re-apply the colours in `lookAndFeelChanged()`, so a theme switch
re-skins them without a rebuild. the `ChatPalette` tests (in `AIChatComponentTests.cpp`) check every text role against `bg0`, `bg1` and `surface` of each
built-in theme (Daylight included) and that the panel's buttons follow a theme switch.

### Per-module control style

A module card, or every card of a module type, can
take its own knob style and fader style (card menu > **Control Style...**, `ControlStylePanel`). A
control resolves per kind, knob and fader independently: the node's own `controlStyle` property
(`ControlStyleNodeOverride`, undoable, saved with the project), else the type's entry in the
`controlStyleByType` user setting (`{"<factory type name>": {"knob": id, "fader": id}}`), else the app-wide choice
above; **Follow** in the panel clears a level. `ModuleComponent` publishes the first two as the component
properties `knobStyleOverride` and `faderStyleOverride` (an int `KnobStyle`, absent when neither sets one)
and `AppLookAndFeel::knobStyleFor` / `faderStyleFor` walk the parent chain for them, as `knobValueColour`
does for the family. `refreshControlStyle` (`ControlStyleCards.h`) runs when a card is built, in every
`updateComponents` pass (so undo and redo restore it) and when `MainComponent` sees the setting text change.
Controls with no card above them (the mixer strips, the controller surfaces) keep the app-wide style.

## Lists in a viewport

A list sizes its rows to the viewport's visible width, and that width depends on whether the vertical scrollbar shows,
which depends on the height the list is about to take. `synth::ui::layoutAtVisibleWidth(viewport, layoutAt)`
(`Source/UI/Layout/ViewportWidth.h`) runs the layout again until the width it used is the one on screen, so rows never
sit under the bar or stop short of it. Every viewport list goes through it; a test fails for one that reads
`getMaximumVisibleWidth()` itself.

## Menu switch rows

`synth::ui::addMenuSwitchRow` (`Source/UI/Layout/MenuSwitchRow.h`) is the pop-up menu row with a trailing on/off
switch. The track Input menu and the mixer Output menu use it, so both look and behave the same.

- The switch is `SwitchGlide`; the name fades from muted to full with it. The row has one width in both states, so
  the menu never resizes.
- A click on the switch flips it and the menu stays open. A click on the rest of the row picks it, when it can be
  picked (an off input cannot).
- Up and Down reach every row, off ones included; Space flips; Return picks; Esc closes the menu.
- The row reads the real state (`MenuSwitch::read`, ten times a second) and never flips on its own, so a refused
  microphone permission or an unplugged interface shows as it is. With the device gone the switch is dimmed and does
  nothing.
- The menu is its own desktop window, so it shows the switches' tooltips through its own `AppTooltipWindow`. Up,
  Down and Space hide the tip until the pointer moves again, so it never covers the row the keys went to.
- `showSwitch = false` makes an action row (the Input menu's "Turn on all its inputs"): the menu stays open while
  the switches change things, so the row turns muted, with `blockedTip` as its reason, once it is not pickable.
- A screen reader hears the name and state ("In 3, off", "In 1, on, selected"), with press and toggle actions.
- The row is a `CustomComponent` that JUCE does not trigger itself, or a click on the switch would close the menu.
  One key listener on the menu window therefore moves the highlight across the whole menu.

## Implementation notes

**`Theme.h`** (`Source/UI/Theme/Theme.h`) has **no JUCE GUI dependencies** beyond `juce::Colour` and
`juce::String`, pulled in via `juce_graphics`, which makes it fully headless-testable without
linking the UI modules. It also defines the `ThemeStyle` enum (`Flat`, `Glass`, `Textured`) used by
`Treatment::style`.

**`ThemeLoader`** (`Source/UI/Theme/ThemeLoader.h`) exposes these public helpers beyond the main
`parseTheme` / `themeToJson` pair:

| Method | Description |
|---|---|
| `parseHexColour(const juce::String&)` | Parses `"#RGB"` / `"#RRGGBB"` / `"#AARRGGBB"` into `std::optional<juce::Colour>`; `nullopt` on malformed input |
| `parseStyle(const juce::String&)` | Maps `"flat"` / `"glass"` / `"textured"` (case-insensitive) into `std::optional<ThemeStyle>` |
| `styleToString(ThemeStyle)` | The reverse: a canonical lowercase string for serialization |
| `getLastError()` | The reason from the most recent `parseTheme` failure on the calling thread, empty on success — used by callers to emit the single "Skipped ..." log line |

**Knob sweep arc constants.** `AppLookAndFeel` declares two `static constexpr float` constants
defining the 270-degree rotary sweep shared by knob drawing (`drawRotarySlider`) and modulation ring
drawing (`drawModulationRing`):

```cpp
static constexpr float kRotaryStart = -juce::MathConstants<float>::pi * 0.75f; // about -135 degrees
static constexpr float kRotaryEnd   =  juce::MathConstants<float>::pi * 0.75f; // about +135 degrees
```

**Both helpers read these constants directly** instead of using the `rotaryStartAngle` /
`rotaryEndAngle` arguments JUCE passes, so the ring and the knob arc are always co-aligned
regardless of what the `Slider` component was configured with.
