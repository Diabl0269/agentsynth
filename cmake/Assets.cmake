# The Assets binary-data library (fonts, icons, MIDI Remote controller templates), split out of
# the root CMakeLists.txt purely to keep that file under the repo's 1,000-line file-size cap
# (scripts/check-file-sizes.sh). Paths are ${CMAKE_SOURCE_DIR}-absolute because juceaide runs from
# the calling list file's directory (cmake/), where a repo-relative path would not resolve. A new
# asset (e.g. a controller template, docs/control/midi-remote-ui.md#contribute-a-template) goes here.
juce_add_binary_data(Assets SOURCES
    ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-Regular.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-Medium.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-SemiBold.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-Bold.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/JetBrainsMono-Regular.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/JetBrainsMono-Medium.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/Manrope-Regular.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/Manrope-Medium.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/Manrope-SemiBold.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/Manrope-Bold.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/SpaceMono-Regular.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/SpaceMono-Bold.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/IBMPlexSans-Regular.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/IBMPlexSans-Medium.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/IBMPlexSans-SemiBold.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/IBMPlexMono-Regular.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/IBMPlexMono-Medium.ttf
    # Brand mark drawn on the Welcome card (256 px covers 2x at 96 pt). BinaryData symbol: agentsynthlogo256_png.
    ${CMAKE_SOURCE_DIR}/assets/brand/agentsynth-logo-256.png
    # The AI panel title bar's cat mark, cut out of its dark square so it sits on the panel itself (32 px at 1x, 64 at
    # 2x, 128 and 256 for larger scales). BinaryData symbols: agentsynthlogotransparent32_png, ...64_png, ...128_png,
    # ...256_png.
    ${CMAKE_SOURCE_DIR}/assets/brand/agentsynth-logo-transparent-32.png
    ${CMAKE_SOURCE_DIR}/assets/brand/agentsynth-logo-transparent-64.png
    ${CMAKE_SOURCE_DIR}/assets/brand/agentsynth-logo-transparent-128.png
    ${CMAKE_SOURCE_DIR}/assets/brand/agentsynth-logo-transparent-256.png
    # Icons (23 SVGs, hyphen-named; BinaryData symbols: e.g. transport_play_svg)
    ${CMAKE_SOURCE_DIR}/assets/icons/transport-play.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/transport-stop.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/action-undo.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/action-redo.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/action-new.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/action-save.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/action-load.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/action-settings.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/action-auto-arrange.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/action-feedback.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/toggle-ai.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/toggle-matrix.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/toggle-library.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/theme-toggle.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/module-bypass.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/module-mute.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/module-delete.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-sources.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-sequencing.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-envelopes.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-filters.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-modulation-fx.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-time-fx.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-dynamics.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-utility.svg
    # Waveform glyphs (Phase 4 — 4 SVGs, BinaryData symbols: waveformsine_svg etc.)
    ${CMAKE_SOURCE_DIR}/assets/icons/waveform-sine.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/waveform-saw.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/waveform-square.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/waveform-triangle.svg
    # Minimap toggle (issue #159).
    ${CMAKE_SOURCE_DIR}/assets/icons/toggle-minimap.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/module-dual-io.svg
    # Timeline edit-tool strip (Cubase-style tools; see EditTool.h) — 6 SVGs, BinaryData
    # symbols: toolselect_svg, toolsplit_svg, toolglue_svg, toolerase_svg, toolmute_svg,
    # tooldraw_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/tool-select.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/tool-split.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/tool-glue.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/tool-erase.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/tool-mute.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/tool-draw.svg
    # Track-header kind glyphs + follow-playhead toggle — 4 SVGs, BinaryData symbols:
    # trackmidi_svg, trackaudio_svg, trackautomation_svg, followplayhead_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/track-midi.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/track-audio.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/track-automation.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/follow-playhead.svg
    # I/O category icon (speaker glyph) — Audio Input/Output library rows and the Audio Output
    # card's identity treatment; both previously fell back to CatUtility.
    ${CMAKE_SOURCE_DIR}/assets/icons/cat-io.svg
    # FRO12 (P9-6, docs/mixer/panel.md): detach-to-window icon, shared by DetachablePanelHost for
    # both the Timeline and Mixer panels. BinaryData symbol: actiondetachwindow_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/action-detach-window.svg
    # The Range edit tool (EditTool::Range), appended after the other tool glyphs. BinaryData
    # symbol: toolrange_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/tool-range.svg
    # The mixer header's "plays into this channel" badge (arrow into a bracket). BinaryData symbol:
    # mixersources_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/mixer-sources.svg
    # The toolbar's Hide/Show panel glyph (a window with its bottom panel filled). BinaryData
    # symbol: togglepanel_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/toggle-panel.svg
    # The mixer insert list's split row (a line forking into two). BinaryData symbol: mixersplit_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/mixer-split.svg
    # The detached panel's dock-back button (an arrow into a window). BinaryData symbol: actiondockback_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/action-dock-back.svg
    # The Timeline and Mixer toolbar buttons' multi-role glyphs. BinaryData symbols: toolbaraddtrack_svg,
    # toolbarsnap_svg, mixerinserts_svg, mixersends_svg, mixereq_svg, mixerresetmeters_svg, mixeraddbus_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-add-track.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-snap.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/mixer-inserts.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/mixer-sends.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/mixer-eq.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/mixer-reset-meters.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/mixer-add-bus.svg
    # The top bar's Search button (a magnifier). BinaryData symbol: toolbarsearch_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-search.svg
    # The Timeline bar's clip sizing control, one glyph per mode. BinaryData symbols: toolbarsizingtrim_svg,
    # toolbarsizingcarry_svg, toolbarsizingstretch_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-sizing-trim.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-sizing-carry.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-sizing-stretch.svg
    # The curve editors' Snap mode picker, one glyph per mode. BinaryData symbols: toolbarsnapboth_svg,
    # toolbarsnaptime_svg, toolbarsnaplevel_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-snap-both.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-snap-time.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/toolbar-snap-level.svg
    # The audio clip editor's Keep only this (a crop mark). BinaryData symbol: clipkeeponly_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/clip-keep-only.svg
    # Its Reverse (a triangle pointing back to the start) and Normalize (a level raised to a line). BinaryData symbols:
    # clipreverse_svg, clipnormalize_svg.
    ${CMAKE_SOURCE_DIR}/assets/icons/clip-reverse.svg
    ${CMAKE_SOURCE_DIR}/assets/icons/clip-normalize.svg
    # FRO134/FRO143 (docs/control/midi-remote-ui.md#templates-and-importexport): controller
    # templates (generic + vendor), enumerated via BinaryData::namedResourceList by id, not name.
    ${CMAKE_SOURCE_DIR}/assets/midi-remote-templates/template-8-knobs.json
    ${CMAKE_SOURCE_DIR}/assets/midi-remote-templates/template-8-faders-8-buttons.json
    ${CMAKE_SOURCE_DIR}/assets/midi-remote-templates/template-transport-strip.json
    ${CMAKE_SOURCE_DIR}/assets/midi-remote-templates/template-keyboard-8-knobs.json
    ${CMAKE_SOURCE_DIR}/assets/midi-remote-templates/template-korg-nanokontrol2.json
    ${CMAKE_SOURCE_DIR}/assets/midi-remote-templates/template-arturia-minilab-3.json
    ${CMAKE_SOURCE_DIR}/assets/midi-remote-templates/template-novation-launch-control-xl-3.json
    ${CMAKE_SOURCE_DIR}/assets/midi-remote-templates/template-arturia-beatstep.json
    # The library's Ready-made cards (docs/macros/custom-module-design.md), found by their extension.
    ${CMAKE_SOURCE_DIR}/assets/ready-made-cards/wobble-filter.agsnip
)
