# Docs map

One topic per doc, split at section boundaries. Every doc below is the mechanism and history behind a rule; the rules themselves live in the per-directory `CLAUDE.md` files, mapped by area in the root [`CLAUDE.md`](../CLAUDE.md). When you change behaviour, update the doc as part of the change, and keep this map current (a new doc gets a line here).

## Architecture & engine

- [`docs/architecture/architecture.md`](architecture/architecture.md) — hub: project structure, signal flow, quality standards, and the index into the topic docs below
- [`docs/architecture/audio-engine.md`](architecture/audio-engine.md) — AudioEngine, TransportService (bounce/export, stem export, metronome, input monitoring, mixer solo gate)
- [`docs/architecture/timeline.md`](architecture/timeline.md) — TimelineDoc, TimelineSnapshot, AutomationKernel/Applier/Recorder, UI reflection
- [`docs/architecture/project-bundle.md`](architecture/project-bundle.md) — ProjectBundle (.agsproj): open/save, bundle-relative module file refs, recent projects, dirty state, autosave, welcome screen
- [`docs/architecture/module-base.md`](architecture/module-base.md) — ModuleBase (logical-port API, bypass/mute contract, output level stage) + supporting components (LayoutUtil, ModuleComponent, AppUndoManager, LookAndFeel)
- [`docs/architecture/graph-queries.md`](architecture/graph-queries.md) — per-edit passes ask the graph through lookups built once (ConnectionIndex, NodeUuidCache, MixerGraphView), and what still grows with the project
- [`docs/architecture/channel-listening.md`](architecture/channel-listening.md) — reading the live spectrum of any channels and finding where two clash: the tap point, the background worker, lifetime, the clash rule
- [`docs/architecture/graph-editor.md`](architecture/graph-editor.md) — GraphEditor: per-concern translation units and the three collaborator classes
- [`docs/architecture/app-wiring.md`](architecture/app-wiring.md) — who owns the live TimelineDoc and every hook that keeps it in step; audio recording, latency alignment, AudioClipStreamer, asset management, Collect & Archive
- [`docs/architecture/plugin-layer.md`](architecture/plugin-layer.md) — VST3/AU host modes, ownership, state format; hosting third-party plugins inside our own graph
## Modules

- [`docs/modules/modules.md`](modules/modules.md) — hub: per-module specs (Oscillator, Filter, VCA, ADSR, LFO, Sequencer, Poly MIDI, Voice Mixer, Math, Hosted Plugin …)
- [`docs/modules/sequencer-design.md`](modules/sequencer-design.md) — the sequencers' pattern as module state, playback, legacy adoption and the shared scale engine (card, pattern tools and chord picker still to come)
- [`docs/modules/drum-sequencer.md`](modules/drum-sequencer.md) — the Drum Sequencer: eight patterns stored as clips, the Density and Variation rule, playback, saved state, its card, why the AI does not offer it
- [`docs/modules/sampler-instruments.md`](modules/sampler-instruments.md) — the Sampler's Instrument mode: regions, velocity layers, round robin, release sounds, the SFZ subset, dropped-file placement, saved sources, sound packs
- [`docs/modules/sampler-granular.md`](modules/sampler-granular.md) — the Sampler's Granular mode: the grain cloud, grain shapes, pitch and stereo spread, scan and MIDI chords
- [`docs/modules/pitch-in-key.md`](modules/pitch-in-key.md): the Song key switch on the Oscillator, Wavetable and Sampler: what lands on the key, its parameters and its pill
- [`docs/modules/sampler-unison.md`](modules/sampler-unison.md): the Sampler's Unison, Detune, Blend, Width and Glide, and how each mode copies its sound
- [`docs/modules/drum-kit.md`](modules/drum-kit.md) — the Drum Kit's pads: the 32-slot pad table, per-pad knobs and group links, file pads, saved state and migration, the pads area on the card
- [`docs/modules/pluck-mallet.md`](modules/pluck-mallet.md) — the Pluck (extended Karplus-Strong string) and Mallet (modal struck bar) instruments: parameters, algorithms, formulas
- [`docs/modules/fx-modules.md`](modules/fx-modules.md) — FX specs and the shared Dual I/O / Output Level stages (Distortion, Delay, Reverb, Chorus, Phaser, Compressor, Multiband Compressor, Flanger, Limiter, Gate, Bitcrusher, Parametric EQ, Pitch Shifter, Ring Modulator)
- [`docs/modules/modulation.md`](modules/modulation.md) — routing model, logical-port API, poly-bus wires, attenuverters, visual signal flow
- [`docs/modules/mod-dot-menu.md`](modules/mod-dot-menu.md) — the panel a knob's mod dot opens: source rows, Add source, Pick on canvas, keys
- [`docs/modules/snapshots.md`](modules/snapshots.md) — module snapshots: several settings of one module on a map, the ring that blends them, who owns a knob (hand, lane, blend), notes with a snapshot of their own, one map for a whole macro, resting values, storage
- [`docs/modules/modulation-cv-laws.md`](modules/modulation-cv-laws.md) — what CV moves a knob from one value to another: the default normalised law and each module's own
- [`docs/modules/poly-channel-layout.md`](modules/poly-channel-layout.md) — the raw channel table for every poly-capable module
- [`docs/modules/wavetable.md`](modules/wavetable.md) — the Wavetable oscillator: tables, warp, mip pyramid, interpolation, file import
- [`docs/modules/oscillator-voice.md`](modules/oscillator-voice.md) — Oscillator Phase/Rand note restart, Blend, Width and the skewed Detune knob
- [`docs/modules/lfo.md`](modules/lfo.md) — the LFO: built-in shapes, the user-drawn Custom waveform, tempo sync, CV inputs
- [`docs/modules/filter-drive.md`](modules/filter-drive.md) — the Filter's Drive knob: one gain and soft-clip stage ahead of every ladder type and Custom, the gain table, Drive 1 untouched, Notch without Drive
- [`docs/modules/custom-filter.md`](modules/custom-filter.md) — the Filter's Custom type: drawn shapes, morph blend, minimum-phase kernel design, partitioned convolution, saved state
- [`docs/modules/development-guide.md`](modules/development-guide.md) — step-by-step guide to adding a module

## Layout, canvas & theming

- [`docs/layout/layout.md`](layout/layout.md) — hub: the soft grid, anti-overlap search, auto-arrange, the `LayoutUtil` API, drag affordance and alignment guides, edge scroll and the rule that every drag follows the view
- [`docs/layout/chrome.md`](layout/chrome.md) — toolbar, status bar, minimum window size, panel collapse and persistence, the welcome overlay, the Cmd-hold shortcut hint overlay, the mod-matrix panel
- [`docs/layout/module-card.md`](layout/module-card.md) — a card's own geometry: width buckets, body layout, header buttons, deleting a module (reconnect-the-chain heal, FRO23), custom titles, the Audio Output identity treatment, the Wavetable card
- [`docs/layout/polarity-mark.md`](layout/polarity-mark.md) — the bipolar mark: a Bi Macros controller's (or LFO's) knob tick, centre fill, XY zero line, jack `±`, names and fade
- [`docs/layout/macro-controller-settings.md`](layout/macro-controller-settings.md) — Edit controller... and E on a Macros controller: the small panel with its name, polarity, look and curve, on the card and on a folded macro
- [`docs/layout/card-width-steps.md`](layout/card-width-steps.md) — a card's width step (1, 1.5, 2, 2.5 columns) stored in its layout, the Edit Layout edge handle, and the rule that fits it to the controls
- [`docs/layout/module-card-layout.md`](layout/module-card-layout.md) — design (not built): data-driven card layouts for built-in modules, `CardLayout` v2, per-module defaults, knob/fader/switch widgets, the Edit Layout editor, the future custom module
- [`docs/layout/lane-options.md`](layout/lane-options.md) — the lane grid's per-lane options: `smallKnobs` (small knobs stacked in the whole band) and `underColumns` (a cell under the columns)
- [`docs/layout/filter-picture.md`](layout/filter-picture.md) — the Filter card's response picture on top: the icon row above it, hiding to that row, the Custom type's extra controls
- [`docs/layout/edit-layout-drop-target.md`](layout/edit-layout-drop-target.md) — what Edit Layout shows while a control is dragged (the dashed slot, the dimmed groups, the chip) and how a group keeps its title when it empties
- [`docs/layout/note-range-picker.md`](layout/note-range-picker.md) — the shared note range picker (four-octave strip, draggable edges and band, scale snapping, three Tab stops) used by the piano roll's Generate panel and the sequencer's Randomize popover
- [`docs/layout/card-popovers.md`](layout/card-popovers.md) — every popover (`launchPopover`, `PopoverSlot`): open, toggle on its button, Esc, fade in and out, app shortcuts such as Cmd+Z, and the guards that keep every popover on that one path
- [`docs/layout/lane-chips.md`](layout/lane-chips.md) — the lane chip row under a stepped editor (the sequencer step grid's lanes), how the shown lanes are saved, its keyboard and accessibility
- [`docs/layout/module-library.md`](layout/module-library.md) — the library sidebar: rows, search, collapsible sections, scrolling, the help popover, the Shortcuts tab that mirrors it
- [`docs/layout/sound-browser.md`](layout/sound-browser.md) — the sound index (background header-only scan of packs and your folders, name guessing, cache, search) and the Sounds view in the left sidebar, including dragging a sound onto the canvas, a Sampler or a track, and the Shapes place (saved and factory curves dragged onto shape windows and cards)
- [`docs/modules/sound-pack-downloads.md`](modules/sound-pack-downloads.md) — optional sound pack downloads and the bundled starter pack: the hosted list, the installer's steps and failure rules, Settings > Sound packs (rows, credits), the Sampler offer, the core sounds' level trims
- [`docs/layout/settings-preferences.md`](layout/settings-preferences.md) — Settings > Preferences: the category drop-down, the scrolling viewport, search across categories, and how to add a row; Settings > Audio in folding sections (device, named and paired inputs, remembered interfaces)
- [`docs/layout/preset-positions.md`](layout/preset-positions.md) — where factory presets place their modules
- [`docs/layout/selection.md`](layout/selection.md) — multi-select, `SelectionModel`, group drag as one rigid body, the drag-flag reset sites
- [`docs/layout/snippets-clipboard.md`](layout/snippets-clipboard.md) — snippets, copy/paste/duplicate, and the validate-strictly/apply-faithfully trust boundary
- [`docs/layout/macro-cards.md`](layout/macro-cards.md) — macro containers on the canvas: collapse, the hull and its chip, the shared menu, undo and persistence
- [`docs/layout/cables.md`](layout/cables.md) — a cable is not a graph edge: enumeration, hit-testing, hover, the menu, and colour resolution
- [`docs/layout/smart-connections.md`](layout/smart-connections.md) — cables suggested while dragging, side-by-side insert in series (Ctrl optional), double-click a port to disconnect
- [`docs/layout/minimap.md`](layout/minimap.md) — the graph overview overlay
- [`docs/layout/search-field.md`](layout/search-field.md) — the one search box (`SearchPillField`): the 26 px pill, magnifier, key cap while empty and wide enough, clear button, focus ring, motion, how to add one and the guard that no raw search `TextEditor` ships
- [`docs/layout/command-palette.md`](layout/command-palette.md) — the Cmd+K search bar: what it finds, how it ranks, "+" for the Add list, on/off rows, the plugin window button, dragging and focus
- [`docs/layout/rendering.md`](layout/rendering.md) — repaint discipline: the zoom-frozen card cache, the one canvas invalidation seam, gated timers
- [`docs/layout/side-pane.md`](layout/side-pane.md) — the reusable left side pane of a bottom-panel tab: `SidePane`, its toggle button, per-tab persisted width and open state, the 160/110 ms tween and the Cmd+Shift+B shortcut
- [`docs/layout/note-length-menu.md`](layout/note-length-menu.md) — the shared note-length menu (S / T / D and chips) every rate box opens, its box, popup, keys, motion and the triplet and dotted name lists
- [`docs/layout/fine-drag.md`](layout/fine-drag.md) — Shift while dragging any slider, knob, fader, number field or amount bar moves it at a tenth; the one shared helper (`FineDrag`, `FineDragSlider`), where Shift already meant something, and the guard
- [`docs/layout/animation.md`](layout/animation.md) — `AnimationDriver`, `PanelSlide`, what moves, and the time-bounded animation rule with its two exceptions
- [`docs/layout/animation-tips-and-levels.md`](layout/animation-tips-and-levels.md) — how a long tooltip wraps into short even lines, and the slide + fade of a Cmd+K level change
- [`docs/layout/menu-choose-fade.md`](layout/menu-choose-fade.md) — how a menu or drop-down fades out once when a row is chosen
- [`docs/layout/macro-fold-motion.md`](layout/macro-fold-motion.md) — a macro folding and unfolding: module flights, the border, crossing cables that slide, pushed neighbours that glide, nested macros
- [`docs/layout/glyph-morph.md`](layout/glyph-morph.md) — the mod curve chips and glyphs morph through one store keyed by the curve, follow a drag, and the curve editor's bend handles travel or fade
- [`docs/layout/undo-glide.md`](layout/undo-glide.md) — what glides on Cmd+Z / Cmd+Shift+Z, `KeyedTween`/`RestoreWatch`, the `UndoGlideSurfaces` checklist, and the drag-surface and popup-user registries
- [`docs/layout/undo-history.md`](layout/undo-history.md) — the Undo History panel (Opt+Cmd+Z): every step by name, newest on top, a click jumps there in one restore, later steps dimmed and still redoable
- [`docs/layout/insert-motion.md`](layout/insert-motion.md) — the dragged module's ghost sliding to a gap, a cable splitting around an inserted module and joining over a deleted one, and outlines that follow the card's corners
- [`docs/layout/duplicate-motion.md`](layout/duplicate-motion.md) — a duplicated track's row, mixer strip and canvas macro coming out of the original (and back on undo): the from-source plan variant, timings, Reduce Motion
- [`docs/layout/draw-count-glide.md`](layout/draw-count-glide.md) — a Draw preview easing between cycle counts (shape window pen, timeline lane Draw box): `DrawCountGlide`, gating, guard
- [`docs/layout/shape-formula.md`](layout/shape-formula.md) — shapes you draw or type: the maths a formula may use, how a drawing gets its formula, the "Draw or type" box and its big editor, and where it opens
- [`docs/layout/visualizers.md`](layout/visualizers.md) — in-card signal displays and editors (frequency response, EQ curve, scope, threshold meter, wavetable, curve editor)
- [`docs/layout/theming.md`](layout/theming.md) — the token reference (colours, metrics, typography, treatment), the font limitation, reload, themed widgets
- [`docs/layout/theme-authoring.md`](layout/theme-authoring.md) — the `*.gtheme.json` schema, a worked example, and what each treatment parameter does
- [`docs/layout/icons.md`](layout/icons.md) — the SVG icon enum, the token-to-tint map, the null-fallback contract, adding an icon
- [`docs/layout/colour-overrides.md`](layout/colour-overrides.md) — piano-roll note colours, mixer meter colour stops, and the shared colour picker popup

## Macros & mixer

- [`docs/macros/macros.md`](macros/macros.md) — hub: what a macro is, the macro model, ports as proxy nodes on a flat graph, AI authorability, deliberate limits
- [`docs/macros/ports.md`](macros/ports.md) — Macro I/O port mechanics: node types, port set/ordering, poly/stereo shape, how a port is drawn, cable rendering across the boundary, bypass/mute
- [`docs/macros/auto-ports.md`](macros/auto-ports.md) — the auto-port preference, auto-creating ports when grouping, a modulation cable through an attenuverter, ungroup and direct deletion of a port, ports on a cable drag
- [`docs/macros/configure-io.md`](macros/configure-io.md) — the Configure I/O dialog: adding/renaming/reordering/deleting a port, changing its shape, per-port colour, keyboard handling
- [`docs/macros/menu-and-membership.md`](macros/menu-and-membership.md) — the macro menu's entry points, adding to/removing from a macro, incremental port splicing, Cmd-drag across a hull border (join, leave, transfer; the drag-without-Cmd preference), dropping a library module into a macro, dropping a macro into another, the collapse button
- [`docs/macros/custom-module-design.md`](macros/custom-module-design.md) — a folded macro with a designed face, saved to the library, buildable by the AI
- [`docs/mixer/mixer.md`](mixer/mixer.md) — hub: what a channel is, node types, channels follow audio not tracks, solo as a render-time gate, mono/stereo, bypass/mute, inserts, building a channel, AI authorability
- [`docs/mixer/output-pairs.md`](mixer/output-pairs.md) — the strip's Output chip: a channel on interface outputs 3/4, 5/6, ... straight past Master, the fallback to Main, app only
- [`docs/mixer/channel-link.md`](mixer/channel-link.md) — linking strips so faders, mute and solo move together: the view-doc model, the one-undo-step follow, the G key, the link chip
- [`docs/mixer/fader.md`](mixer/fader.md) — the mixer fader's own Cubase-like taper (FRO150): UI-only position mapping vs. the linear-dB parameter, Shift fine-drag, Cmd-click/double-click reset
- [`docs/mixer/value-fields.md`](mixer/value-fields.md) — the boxed pan, level, peak and loudness numbers of a strip and Master: one `MixerValueField`, the readout line, the pan group
- [`docs/mixer/meters.md`](mixer/meters.md) — the per-reader peak latch, dB scale and taper, ballistics, colour zones, user-editable meter colours, the clip readout, the track header chip
- [`docs/mixer/loudness.md`](mixer/loudness.md) — Master's LUFS readouts (last 3 s, whole song), the BS.1770-4 meter behind them, when the whole-song number restarts, the exported file's loudness
- [`docs/mixer/panel.md`](mixer/panel.md) — what the mixer panel shows, placement and detachable windows, unbinding before a graph change, keyboard navigation and accessibility
- [`docs/mixer/eq-thumbnail.md`](mixer/eq-thumbnail.md) — a strip's EQ response curve and the bypass button beside it
- [`docs/mixer/plugin-off-badge.md`](mixer/plugin-off-badge.md) — the badge on a track header and mixer column when a plugin was switched off after a crash
- [`docs/mixer/strip-focus.md`](mixer/strip-focus.md) — a click focuses a mixer column, the outline follows the keyboard, Cmd+D duplicates the focused strip
- [`docs/mixer/top-bar-keys.md`](mixer/top-bar-keys.md) — Cmd+Up puts a key ring on the mixer top bar (toolbar, zones filter and chips, pan law): stops, keys, screen-reader value
- [`docs/mixer/edit-on-canvas.md`](mixer/edit-on-canvas.md) — the Edit on canvas button on every mixer column header: always shown, selects the channel and brings it into view
- [`docs/mixer/row-selection.md`](mixer/row-selection.md) — Shift+Up/Down selects neighbouring insert or send rows; moving, removing and switching them as one
- [`docs/mixer/row-motion.md`](mixer/row-motion.md) — how an added or removed insert or send row opens or closes, and what lands at once
- [`docs/mixer/sends-and-buses.md`](mixer/sends-and-buses.md) — a bus is a Channel Strip, a send is an output leg, channel layout, parameter vs. state, pre/post and mute/bypass, the per-leg audible-solo mask, the send/bus UI, stems
- [`docs/mixer/stem-export.md`](mixer/stem-export.md) — one render pass per strip, stem naming, buses are stems too, what sums back to the mix
- [`docs/mixer/track-presets.md`](mixer/track-presets.md) — what a track preset is, saving and setting a default, creating a track from a preset, what a saved preset carries, loading a preset

## Timeline

- [`docs/timeline/timeline.md`](timeline/timeline.md) — hub: the panel shell, its regions, the bottom dock, panel height and the show/hide slide
- [`docs/timeline/view.md`](timeline/view.md) — `TimelineViewState`: beat↔pixel mapping, snap divisions, the lanes grid, wheel/pinch/keyboard zoom and scroll
- [`docs/timeline/punch.md`](timeline/punch.md) — punch in and out: the range, its flags and commands, what a take replaces
- [`docs/timeline/ruler.md`](timeline/ruler.md) — the ruler strip: tick density, the two gesture zones, the loop brace, markers
- [`docs/timeline/tracks.md`](timeline/tracks.md) — track header rows: binding and channel chips, M/S/R, focus, drag-to-reorder, the row context menu
- [`docs/timeline/take-comping.md`](timeline/take-comping.md) — take lanes under audio tracks: their clips edit like a track's, the Range tool picks what plays, recording into lanes, keys, save format
- [`docs/timeline/track-folders.md`](timeline/track-folders.md) — folder rows that group tracks: the model, mute/solo folding, repair on reorder and load, keys
- [`docs/timeline/add-track.md`](timeline/add-track.md) — the `"Add Track"` menu and every flow it starts (MIDI, Audio, Instrument, plugins, presets, markers), and Duplicate Track
- [`docs/timeline/playhead.md`](timeline/playhead.md) — the playhead overlay, its two timers, latency compensation, follow-playhead
- [`docs/timeline/transport.md`](timeline/transport.md) — the transport bar, the recording gate, transport actions, metronome and count-in
- [`docs/timeline/tempo-lane.md`](timeline/tempo-lane.md) — the pinned tempo lane under the ruler: its button, the fold motion, editing jumps and ramps as points
- [`docs/timeline/song-key.md`](timeline/song-key.md) — the song key: the transport bar Key field, the key picker, Detect from notes, saving and undo
- [`docs/timeline/edit-tools.md`](timeline/edit-tools.md) — the Cubase-style tool strip shared by the clip lanes and the piano roll
- [`docs/timeline/render-to-audio.md`](timeline/render-to-audio.md) — render a range or clips to a new audio track: which tracks, what is heard, the files, the one undo step
- [`docs/timeline/freeze.md`](timeline/freeze.md) — freeze a heavy track to audio and unfreeze it: what is rendered, which tracks can freeze, the chain switched off, the lock, the save format
- [`docs/timeline/clips.md`](timeline/clips.md) — clip lanes: selection, drag/trim, edge auto-scroll, authoring and audio import
- [`docs/timeline/clip-fades.md`](timeline/clip-fades.md) — an audio clip's fade handles, fade curves and volume line
- [`docs/timeline/linked-clips.md`](timeline/linked-clips.md) — linked clips: Duplicate linked, Make unique, what a link shares and which edits end it
- [`docs/timeline/sections.md`](timeline/sections.md) — sections in the timeline model: placements that hold the same music, the sync rule, time edits, file format, AI context line
- [`docs/timeline/remove-last-modulator.md`](timeline/remove-last-modulator.md) — Remove LFO / Keep module / Remember my choice when a removal would delete the LFO, and its reset
- [`docs/layout/mod-ring-fade.md`](layout/mod-ring-fade.md) — a knob's modulation ring fading in and out
- [`docs/layout/note-glow.md`](layout/note-glow.md) — a painted keyboard's lit keys fading out
- [`docs/layout/depth-fade.md`](layout/depth-fade.md) — the window cross-fade when the Depth level changes
- [`docs/timeline/automation-points.md`](timeline/automation-points.md) — selecting, moving (mouse, key taps and holds), duplicating and stretching an automation lane's points
- [`docs/timeline/automation.md`](timeline/automation.md) — automation lanes folded out under their tracks, the Unassigned section, the curve editor
- [`docs/timeline/modulators.md`](timeline/modulators.md) — the modulator rows under an automation lane and their amount lanes
- [`docs/timeline/lane-motion.md`](timeline/lane-motion.md) — lane blocks and modulator rows growing in, shrinking away and gliding on undo and redo
- [`docs/timeline/patch-section.md`](timeline/patch-section.md) — the Patch section: a heading per voice for lanes no track plays, the shared mark, and where lanes move on a group edit
- [`docs/timeline/hand-on-a-lane.md`](timeline/hand-on-a-lane.md) — turning a knob whose lane plays: the hand wins, the lane shows it, then glides back
- [`docs/timeline/modulator-row-identity.md`](timeline/modulator-row-identity.md) — a modulator row replaced in place (Change source, Change parameter, their undo) keeps its row, slot and height
- [`docs/timeline/lane-controls.md`](timeline/lane-controls.md) — the control chips on a lane header and mod row: the catalogue, the shown set per lane kind, the "+" row and Edit controls
- [`docs/timeline/piano-roll.md`](timeline/piano-roll.md) — the per-clip MIDI note editor
- [`docs/timeline/controller-lanes.md`](timeline/controller-lanes.md) — mod wheel, expression and other CC curves drawn under a clip's notes: editing, data, playback
- [`docs/timeline/drum-machine.md`](timeline/drum-machine.md) — the step-grid editor for a Drum Kit track's clips: cell mapping, accent, per-drum mute/solo, steps per bar, swing and humanise, the five lanes and grid marks, the Ideas panel
- [`docs/timeline/scale-assist.md`](timeline/scale-assist.md) — the Scale Assist panel, the scale engine, pitch-row collapse, random generation
- [`docs/timeline/focus.md`](timeline/focus.md) — which surface Cmd+C/V/D/X/R and Cmd+Shift+A act on

## MIDI, shortcuts & remote control

- [`docs/control/midi-input.md`](control/midi-input.md) · [`docs/control/shortcuts.md`](control/shortcuts.md) · [`docs/control/shortcuts-key-scope.md`](control/shortcuts-key-scope.md) · [`docs/control/shortcuts-mac-peer-keys.md`](control/shortcuts-mac-peer-keys.md) · [`docs/control/shortcuts-eq.md`](control/shortcuts-eq.md) · [`docs/control/shortcuts-shape-editor.md`](control/shortcuts-shape-editor.md) · [`docs/control/shortcuts-layout-editor.md`](control/shortcuts-layout-editor.md) · [`docs/control/shortcuts-ai-panel.md`](control/shortcuts-ai-panel.md) · [`docs/control/recolour-focused-item.md`](control/recolour-focused-item.md) — external MIDI routing, keyboard shortcuts (incl. the Cmd-hold hints and where each key acts)
- [`docs/control/keyboard-rules.md`](control/keyboard-rules.md): one rule set for arrows, Option+arrows, Tab, delete keys and warning dialogs, with an audit of where the app differs
- [`docs/control/focus-regions.md`](control/focus-regions.md) — Tab between the app's areas: the region registry, nesting, outlines, and the keys inside each area
- [`docs/control/hardware-midi-out.md`](control/hardware-midi-out.md) — the Hardware module: notes to an external synth, no hanging notes, the synth's own keys, ports and the shared sender thread
- [`docs/control/midi-clock.md`](control/midi-clock.md) — MIDI clock out: 24-PPQN clock, Start/Continue/Stop and Song Position to the hardware outputs switched on in Settings > Audio, the generator, the sender thread
- [`docs/control/midi-remote.md`](control/midi-remote.md) · [`docs/control/midi-remote-ui.md`](control/midi-remote-ui.md) — Controllers: external controller profiles, drawn surfaces, right-click MIDI Learn on every control, message-thread apply with gestures, scope-by-target-type persistence; the panel and coverage table
- [`docs/control/midi-remote-mpe.md`](control/midi-remote-mpe.md) — Controllers v2 design (not built): MPE zone detection, member channels kept out of mappings, per-note bend/pressure/timbre into Poly MIDI
- [`docs/control/midi-remote-mcu-hui.md`](control/midi-remote-mcu-hui.md) — Controllers v2 design (not built): Mackie Control / HUI protocol surfaces, sourced protocol tables, a source-routing sink, the motor-fader/LCD renderer
- [`docs/control/midi-remote-launch-control-xl3.md`](control/midi-remote-launch-control-xl3.md) — Controllers: the Launch Control XL 3 runs the mixer by itself, sharing its port with the user's own assignments; the job table its lights, screen and the panel read
- [`docs/control/midi-remote-osc.md`](control/midi-remote-osc.md) — Controllers v2 design (not built): OSC as a second source, with address keys, learn by address, feedback to host:port and the network trust boundary
- [`docs/control/midi-remote-device-handshake.md`](control/midi-remote-device-handshake.md) — FRO339: a profile's optional open/close handshake bytes (e.g. the Launch Control XL 3's DAW-mode SysEx), `ControllerHandshakeCoordinator`, and its lifecycle wiring
- [`docs/control/point-editing.md`](control/point-editing.md) — the one key and mouse map every point editor follows (curve editor, automation lanes; the morph map is the exception), Ctrl+T insert, and a checklist for a new one
- [`docs/control/plugin-card-layout.md`](control/plugin-card-layout.md) — hosted plugin cards showing a chosen set of parameters as knobs: `CardLayout`, instance/type/automatic precedence, `HostedParameterAttachment`, the knob picker with presets; and what carries over to editing any module's layout

## AI

- [`docs/ai/ai.md`](ai/ai.md) — overview: the two providers and what the assistant may author
- [`docs/ai/usage-guide.md`](ai/usage-guide.md) — user-facing guide: prompting, one message and one card for patch and timeline changes, troubleshooting
- [`docs/ai/engine.md`](ai/engine.md) — AIIntegrationService/AIStateMapper architecture, request flow, the AI patch undo contract
- [`docs/ai/patch-format.md`](ai/patch-format.md) — the JSON patch dialect: nodes/connections/params, `state`/`uuid`/`displayName`, reserved keys and forward compatibility
- [`docs/ai/card-header.md`](ai/card-header.md) — a custom module's card header from the chat: the `macroHeader` flag and answer, its gate and Apply
- [`docs/ai/quick-controls.md`](ai/quick-controls.md) — knobs for a sound the project has: the `sounds` list, the `quickControls` answer and its gate, the card, Apply
- [`docs/ai/patch-safety.md`](ai/patch-safety.md) — `validatePatch`, the non-authorable module set, constrained decoding/retry/repair, worked examples, the harnesses
- [`docs/ai/edit-while-thinking.md`](ai/edit-while-thinking.md) — an edit made while a request is out: the note, the Recalculate offer and its price
- [`docs/ai/patch-preview.md`](ai/patch-preview.md) — the edit-plan card's patch preview and `PatchDiff`'s snapshot-based diff
- [`docs/ai/plan-placement.md`](ai/plan-placement.md) — where a plan's new part goes (New track, Replace, Merge) and plans that apply by themselves
- [`docs/ai/plan-preset.md`](ai/plan-preset.md) — Save as preset on the edit-plan card: the patch part only, checked untrusted, written without applying
- [`docs/ai/timeline-safety.md`](ai/timeline-safety.md) — `validateTimeline`, the two-door model, the checks, and the agentic security model
- [`docs/ai/timeline-ops.md`](ai/timeline-ops.md) — the `timelineOps` envelope, `placeMidiClip`, trust posture, the chat seam
- [`docs/ai/arrangement-context.md`](ai/arrangement-context.md) — the read-only arrangement summary sent to the model
- [`docs/ai/request-context.md`](ai/request-context.md) — what the patch part of a request shows: tracks collapsed to one line unless named or selected, and replace-as-merge
- [`docs/ai/chat-component.md`](ai/chat-component.md) — AIChatComponent: bubbles, timeout, logging rules, the model-discovery and auth-token ordering contracts
- [`docs/ai/chat-export.md`](ai/chat-export.md) — Exporting a chat: what the file holds and what it leaves out
- [`docs/ai/chat-pins.md`](ai/chat-pins.md) — what the user adds to the AI chat: pinned chips, their ids and lifetime, the keep-after-send setting, Ask Synthy about this
- [`docs/ai/providers.md`](ai/providers.md) — the provider registry, which provider a launch gets, hosted-mode disclosure
- [`docs/ai/ollama-provider.md`](ai/ollama-provider.md) — OllamaProvider: fail-fast, the worker-thread contract, request cancellation
- [`docs/ai/remote-provider.md`](ai/remote-provider.md) — RemoteProvider: wire contract, error-kind mapping, capability requests and one plan over two transports
- [`docs/ai/gain-staging.md`](ai/gain-staging.md) — the pass after an AI build that lowers any new channel's fader whose peak is over -3 dBFS
- [`docs/ai/song-steps.md`](ai/song-steps.md) — hosted whole songs: the free plan, the streamed build, the plan and build cards, the 404 fallback
- [`docs/ai/song-change.md`](ai/song-change.md) — changing a song while it builds: the open field, the offer and its states, the swap, Escape and leaving
- [`docs/ai/structured-output.md`](ai/structured-output.md) — schema generation, the vendored envelope codegen, grammar-compiler pitfalls
- [`docs/ai/accounts.md`](ai/accounts.md) — sign-in surface, rotation-before-use, device id and trial, the title bar usage widget
- [`docs/ai/knowledge.md`](ai/knowledge.md) — Knowledge: the short notes sent with each request (`tasteProfile`), reach and source, the card, the per-song switch, storage and undo
- [`docs/ai/history.md`](ai/history.md) — server-side and local conversation history, retention, the history panel
- [`docs/ai/mcp-server.md`](ai/mcp-server.md) — the opt-in local agent server (MCP): connecting Claude Code, the four patch tools, the loopback/Origin/token gate
- [`docs/ai/command-line.md`](ai/command-line.md) — `agent-synth`, the command line client of that server: commands, exit codes, getting it on PATH on each system
- [`docs/ai/feedback.md`](ai/feedback.md) — patch thumbs and their sync, general feedback, opt-in prompt collection

## Development: testing, CI & distribution

- [`docs/development/testing.md`](development/testing.md) — running the suite, the build flags, adding tests for a new module, waiting for async work (`waitUntil`, the fixed-wait guard), snapshot references
- [`docs/development/test-layers.md`](development/test-layers.md) — what each suite in the test binary covers, grouped by layer
- [`docs/development/test-mode.md`](development/test-mode.md) — `--automation <port>`: drive a dev build by script (click, drag, keys, state, PNGs) without the real mouse, in parallel
- [`docs/development/readme-visuals.md`](development/readme-visuals.md) — regenerate the README hero loop and screenshot gallery with `Tools/ui-verify/examples/readme_visuals.py`
- [`docs/development/test-patterns.md`](development/test-patterns.md) — the conventions every test follows: the real mouse path, headless seams, settings isolation, sanitizers
- [`docs/development/usage-statistics.md`](development/usage-statistics.md) — the opt-in anonymous daily usage summary: what it holds, where the id and queue live per OS, the send and opt-out rules, how the vendored contract is refreshed
- [`docs/development/accessibility.md`](development/accessibility.md) — the accessibility rule for every control (keyboard path, focus ring, screen-reader name, tooltip), which focus-ring helper to use, and the coverage test's strict ratchet baseline
- [`docs/development/gain-staging.md`](development/gain-staging.md) — the `ModuleGainAudit` sweep: only gain controls may add gain; anything above +6 dB is allow-listed with a reason
- [`docs/development/ai-harnesses.md`](development/ai-harnesses.md) — `AIPatchHarness` and `AIEvalHarness`: measurement, not tests, and the corpus the offline replay suite is built from
- [`docs/development/local-cloud-dev.md`](development/local-cloud-dev.md) — exercising Pro-gated flows against a locally-run backend
- [`docs/development/local-ci.md`](development/local-ci.md) — `scripts/ci-local.sh`, the git hooks, the clang-format pin, worktree dependency reuse, running suites in parallel, dev-signing
- [`docs/development/ci-pipeline.md`](development/ci-pipeline.md) — `ci.yml`'s triggers and jobs, the six required status checks, docs-only PR coverage, the apt-mirror failover
- [`docs/development/ci-caching.md`](development/ci-caching.md) — the ccache and FetchContent caches, the six rules that keep them working, and the health check that gates them
- [`docs/development/juce-patches.md`](development/juce-patches.md) — the patch applied to the FetchContent'd JUCE (VST3 parameter context menu hook), how it is applied idempotently, cached and refreshed
- [`docs/development/ascii-literal-guard.md`](development/ascii-literal-guard.md) — no non-ASCII bytes in a `Source/` string literal, and the JUCE decoding contract behind it
- [`docs/development/file-size-guard.md`](development/file-size-guard.md) — the 1000-line cap, its strict ratchet baseline, and how to split an over-cap file
- [`docs/development/function-size-guard.md`](development/function-size-guard.md) — the 200-line-per-function cap, how a function's size is measured, and its ratchet baseline
- [`docs/development/header-comment-guard.md`](development/header-comment-guard.md) — comment *placement* in headers: why it tracks excess (comments minus code) rather than a raw count, the exact threshold, and the ratchet baseline
- [`docs/development/comment-provenance-guard.md`](development/comment-provenance-guard.md) — no ticket ids or dates in `Source/`/`Tests/` comments: the exact pattern, the rewrite rule, the `Regression test for <ID>:` exception, and the per-file ratchet baseline
- [`docs/development/docs-guard.md`](development/docs-guard.md) — `scripts/check-docs.sh`'s nine checks (naming, links, `docs/...` mentions, `§`-section refs, README map completeness, bare `#anchor` mentions, bare basenames, reversed `§N of docs/...` refs, bare `§N` markers), the naming ratchet, and where it runs
- [`docs/development/pr-title-convention.md`](development/pr-title-convention.md) — PR title format (`type(scope)!: subject`) and why it is checked on the title, not a commit message
- [`docs/development/distribution.md`](development/distribution.md) — version identity, the build-time "What's New" data, and the signing state of a shipped build
- [`docs/development/third-party-licences.md`](development/third-party-licences.md) — the licence text of the shipped third-party code (Signalsmith Stretch and Linear)
- [`docs/development/auto-update.md`](development/auto-update.md) — Sparkle (macOS) and WinSparkle (Windows), EdDSA key generation, and the manual verification recipes
- [`docs/development/releases.md`](development/releases.md) — the post-merge artifact build, appcast publishing, release asset upload reliability, and promoting a build to stable

## Other

- Feature planning artifacts (timeline concept & task tracker) live in a private repo, kept out of this public repo on purpose.
