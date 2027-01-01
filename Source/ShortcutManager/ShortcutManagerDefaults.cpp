// ShortcutManagerDefaults.cpp
//
// The factory default key for every action, one function per category. resetToDefaults()
// (ShortcutManager.cpp) clears the map and runs all four in category order.

#include "ShortcutManager.h"
#include "ShortcutManager/SnapNoteValueActions.h"

namespace {
// A real Ctrl+Shift+K on the Mac; off the Mac Cmd is Ctrl, where Cmd+Shift+K is taken, so the chord adds Alt.
juce::KeyPress knowledgeDefaultBinding(bool isMac) {
    const auto mods = isMac ? juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier
                            : juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier |
                                  juce::ModifierKeys::altModifier;
    return juce::KeyPress('k', mods, 0);
}
} // namespace

void ShortcutManager::addGeneralDefaultBindings() {
    const bool isMac = defaultsPlatform == DefaultsPlatform::Mac;
    // ---- General ----
    bindings["openSettings"] = juce::KeyPress(',', juce::ModifierKeys::commandModifier, 0);
    bindings["savePreset"] = juce::KeyPress('s', juce::ModifierKeys::commandModifier, 0);
    // Cmd+Shift+S is the platform-standard Save As, so it belongs to saveProjectAs; saveSnippet
    // moved to Cmd+Opt+S (see addGraphDefaultBindings). Two command actions can never share a
    // chord, since MainComponent::keyPressed dispatches the FIRST bound action that has a
    // command, and the loser would be permanently dead. The only other 's' bindings are
    // savePreset (Cmd+S), saveSnippet (Cmd+Opt+S) and pianoRollToggleScaleFilter (bare Alt+S).
    bindings["saveProjectAs"] =
        juce::KeyPress('s', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Cmd+Shift+E, the same chord Logic/Ableton use for bounce/export. Free on both counts: no
    // other binding in this table uses 'e' with any modifier set, and no keyPressed() override
    // hardcodes a bare 'e' either.
    bindings["exportAudio"] =
        juce::KeyPress('e', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Cmd+Shift+P: 'p' appears nowhere else in this table under any modifier set -- the bare
    // 'p' is the timeline's loop-selection surface key, which carries no modifiers and is matched
    // with exact modifier equality, so it can never steal the chord, and no component keyPressed()
    // override hardcodes Cmd+Shift+P either. It forms a Cmd+Shift "export" pair with Export Audio
    // (Cmd+Shift+E); 'P' reads as "Patch".
    bindings["exportPatchOnly"] =
        juce::KeyPress('p', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    bindings["importMidi"] = juce::KeyPress();
    bindings["openProject"] = juce::KeyPress('o', juce::ModifierKeys::commandModifier, 0);
    bindings["newPatch"] = juce::KeyPress('n', juce::ModifierKeys::commandModifier, 0);
    bindings["undo"] = juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0);
    bindings["redo"] = juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Cmd+M on the Mac. Off the Mac Cmd IS Ctrl, and Ctrl+M belongs to Toggle Metronome (below), so
    // the matrix takes Ctrl+Alt+M there.
    bindings["toggleModMatrix"] = isMac ? juce::KeyPress('m', juce::ModifierKeys::commandModifier, 0)
                                        : juce::KeyPress('m', otherPlatformModMatrixModifiers(), 0);
    // Cmd+K is the command palette, the chord most apps give their "search everything" bar; the minimap toggle
    // sits beside it on Opt+Cmd+K (nothing else binds K with Opt).
    bindings["openCommandPalette"] = juce::KeyPress('k', juce::ModifierKeys::commandModifier, 0);
    bindings["toggleMinimap"] =
        juce::KeyPress('k', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
    // The platform-standard Select All owns the bare Cmd+A chord (every DAW reads it that
    // way), so the AI panel moves off it. On macOS it takes a REAL Ctrl+A — Ctrl is a distinct
    // physical modifier there, so the chord is free. On Windows/Linux JUCE's commandModifier
    // IS the Ctrl key, so Ctrl+A and Cmd+A would be the SAME chord (and would trip
    // EveryDefaultBindingIsUnique in Linux CI); those platforms take Cmd+Shift+A instead. One
    // of the very few per-platform defaults in this table — rebindable like everything else.
    bindings["toggleAiPanel"] =
        isMac ? juce::KeyPress('a', juce::ModifierKeys::ctrlModifier, 0)
              : juce::KeyPress('a', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    bindings["toggleKnowledge"] = knowledgeDefaultBinding(isMac);
    bindings["toggleLibrary"] = juce::KeyPress('b', juce::ModifierKeys::commandModifier, 0);
    // Cmd+Alt+B: the Sounds view's own toggle, paired with Cmd+B (Modules) on the same letter. Alt+letter alone
    // types characters into the search field, Cmd+Shift+B is the side pane and L is taken by Auto-arrange and Loop,
    // so the Cmd+Alt chord is the free pairing on every platform (Cmd is Ctrl off the Mac).
    bindings["toggleSoundBrowser"] =
        juce::KeyPress('b', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
    // 'j' with plain Cmd is unused by any other binding (the bare J is the timeline's snap toggle, a
    // different modifier set) — the ONE bottom-dock open/close toggle. It was Cmd+T until the key was
    // released for the Mac's new-tab convention (see migrateBottomPanelToggleKeys() and
    // migrateBottomPanelCmdJ() in ShortcutManagerMigrations.cpp).
    bindings["toggleBottomPanel"] = juce::KeyPress('j', juce::ModifierKeys::commandModifier, 0);
    // Cmd+1/2/3 -- "show the tab at this place of the dock's tab order" (never closes the dock): the key follows the
    // position, not the view, so dragging a tab to a new place re-keys it (BottomDockComponent::tabAtKeyPosition).
    // Cmd+0 focuses the view in the main area. Free chords: no other binding here uses a bare Cmd+digit.
    // The per-view actions (toggleTimelinePanel ... showCanvas) stay rebindable and are unbound by default.
    const char* const showDockTabIds[] = {"showDockTab1", "showDockTab2", "showDockTab3"};
    for (int i = 0; i < 3; ++i)
        bindings[showDockTabIds[i]] = juce::KeyPress('1' + i, juce::ModifierKeys::commandModifier, 0);
    bindings["focusMainView"] = juce::KeyPress('0', juce::ModifierKeys::commandModifier, 0);
    bindings["toggleTimelinePanel"] = juce::KeyPress();
    bindings["toggleMixerPanel"] = juce::KeyPress();
    // The platform-standard Select All chord (Cubase, and every text field, read Cmd+A this
    // way); it routes per focused editor. The AI panel moved to Cmd+Shift+A to free it (above).
    bindings["selectAllModules"] = juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0);
    // The platform-standard trio. Safe to claim app-wide because JUCE's TextEditor consumes
    // Cmd+C/Cmd+V itself while it has focus, so these only reach the canvas when no text field
    // is being edited — see MainComponent::keyPressed, which is the sole dispatch point.
    bindings["copySelection"] = juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0);
    bindings["pasteSelection"] = juce::KeyPress('v', juce::ModifierKeys::commandModifier, 0);
    // Option+Cmd+V: the same paste, and where it would run past its section's end the section grows to hold the clip
    // (a plain Cmd+V trims the clip). Option is the "let it grow" key on every clip gesture.
    bindings["pasteGrowSection"] =
        juce::KeyPress('v', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
    bindings["duplicateSelection"] = juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0);
    // Cmd+X completes that trio — the platform-standard cut, free here on both counts: no other
    // binding in this table claims 'x' with any modifier set, and no component keyPressed()
    // override hardcodes a bare 'x' either (the panel-local letters are Q/L/P, the roll's is Q,
    // and the lane area's is P). Same TextEditor-consumes-it-first safety as Cmd+C/V above.
    bindings["cutSelection"] = juce::KeyPress('x', juce::ModifierKeys::commandModifier, 0);
    // Cmd+R for Repeat, Cubase/Logic's own binding for the same verb. Also free on both
    // counts — nothing in this table uses 'r', and no keyPressed() override matches an 'r'
    // (checked against the panel's Q/L/P, the roll's Q and the lane area's P).
    // Off the Mac Cmd IS Ctrl and Ctrl+R belongs to Record (below), so Repeat takes Ctrl+Shift+R there.
    bindings["repeatSelection"] = isMac ? juce::KeyPress('r', juce::ModifierKeys::commandModifier, 0)
                                        : juce::KeyPress('r', otherPlatformRepeatModifiers(), 0);
    // Bare spacebar, no modifiers — the platform DAW convention for play/stop. Safe to
    // claim app-wide for the same reason Cmd+C/V is: a focused juce::TextEditor consumes the
    // spacebar itself (types a space character) before it ever reaches MainComponent::
    // keyPressed, the sole dispatch point — see docs/control/shortcuts.md.
    bindings["togglePlayback"] = juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::noModifiers, 0);
    // Cmd+= / Cmd+- : the platform zoom pair (every browser, every editor). Free on both counts
    // — '=' and '-' appear nowhere else in this table, and no component keyPressed() override
    // matches either character. Cmd+Shift is the VERTICAL axis, mirroring the wheel bindings the
    // timeline panel and the piano roll already ship (Cmd+wheel = horizontal, Cmd+Shift+wheel =
    // vertical), so the keyboard and the wheel teach the same modifier.
    //
    // Deliberately Cmd (not the Ctrl the snap block below uses): zoom is General — it routes to
    // whichever surface has focus, including the graph canvas — and a General action should use
    // the platform's own accelerator.
    bindings["zoomInHorizontal"] = juce::KeyPress('=', juce::ModifierKeys::commandModifier, 0);
    bindings["zoomOutHorizontal"] = juce::KeyPress('-', juce::ModifierKeys::commandModifier, 0);
    bindings["zoomInVertical"] =
        juce::KeyPress('=', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    bindings["zoomOutVertical"] =
        juce::KeyPress('-', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);

    addFocusDefaultBindings();
    // Cmd+T opens the Add Track menu on the Mac. The physical Control+T is the point editors' "insert a point" key
    // (curve editor and automation lanes), so the app-level chord is the Cmd one. Off the Mac Cmd IS Ctrl, so the
    // key stays on Ctrl+Alt+T, where installs that already saved it hold it.
    bindings["openAddTrackMenu"] =
        isMac ? juce::KeyPress('t', juce::ModifierKeys::commandModifier, 0)
              : juce::KeyPress('t', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0);
    // Cmd+Shift+F opens the Send feedback window. Free: Cmd+F is Focus Library Search and bare F is Follow Playhead;
    // Cmd+Ctrl+F was the first ask but is macOS's Enter Full Screen.
    bindings["openFeedback"] =
        juce::KeyPress('f', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    bindings["focusLibrary"] =
        juce::KeyPress('l', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Bare Cmd+F — free on both counts (no other binding uses 'f' with Cmd, and no
    // component keyPressed() override hardcodes it; the only existing 'f' binding is bare,
    // unmodified 'f' for timelineFollowPlayheadToggle, a different chord entirely). Cmd+F reads
    // as "find" the way it does in almost every app, which is exactly what this does.
    bindings["focusLibrarySearch"] = juce::KeyPress('f', juce::ModifierKeys::commandModifier, 0);
    // The platform-standard "show the context menu" chord; nothing else binds F10.
    bindings["openContextMenu"] = juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0);
    // The keyboard route to every "Colour..." menu item: Alt+C. Free (no other binding is Alt with 'c'); the mixer's
    // bare C is a different chord and only acts inside the mixer.
    bindings["recolourFocusedItem"] = juce::KeyPress('c', juce::ModifierKeys::altModifier, 0);
    // Plays or stops the Sounds view's preview. Plain Space stays the song's play key everywhere. Shift, because on
    // the Mac Ctrl+Space is the system's input-source switch and never reaches the app.
    bindings["soundPreviewToggle"] = juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier, 0);

    // The transport family ships UNBOUND (bar Record and Metronome, below) -- an explicit invalid juce::KeyPress(), not
    // an absent map entry. saveToProperties() below indexes `bindings` with `.at()` for every
    // id in `actionIds`, so a genuinely absent entry throws (std::map::at) the moment anyone
    // ever persists; a present-but-invalid KeyPress is indistinguishable from "absent" to
    // every reader (getBinding()'s own not-found fallback is this exact same default-
    // constructed KeyPress) while keeping the map's invariant that every action id has an
    // entry.
    bindings["transportPlay"] = juce::KeyPress();
    bindings["transportStop"] = juce::KeyPress();
    // Loop is the one transport verb on a bare letter (like Space for Play/Stop): a General command, so L works
    // from every focus region; a focused text field takes the letter first.
    bindings["transportToggleLoop"] = juce::KeyPress('l', juce::ModifierKeys::noModifiers, 0);
    // Record and Metronome are the two exceptions: a literal Ctrl+R / Ctrl+M on every platform (Option
    // types characters in text fields on the Mac, and Alt+letter is menu-mnemonic territory on
    // Windows). On the Mac Ctrl is a distinct physical key, so Cmd+R Repeat and Cmd+M Toggle Mod Matrix
    // are untouched. Off the Mac Ctrl is also Cmd, so those two moved (see their bindings above).
    bindings["transportRecord"] = juce::KeyPress('r', juce::ModifierKeys::ctrlModifier, 0);
    bindings["transportToggleMetronome"] = juce::KeyPress('m', juce::ModifierKeys::ctrlModifier, 0);
    bindings["transportReturnToStart"] = juce::KeyPress();
    // Shift+Cmd+K: Cmd+K is the command palette and Opt+Cmd+K the minimap.
    bindings["setSongKey"] =
        juce::KeyPress('k', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    bindings["transportNudgeBackBeat"] = juce::KeyPress();
    bindings["transportNudgeForwardBeat"] = juce::KeyPress();
    bindings["transportNudgeBackBar"] = juce::KeyPress();
    bindings["transportNudgeForwardBar"] = juce::KeyPress();
    bindings["transportJumpToLoopStart"] = juce::KeyPress();
    bindings["transportJumpToLoopEnd"] = juce::KeyPress();
    bindings["transportJumpToNextMarker"] = juce::KeyPress();
    bindings["transportJumpToPreviousMarker"] = juce::KeyPress();
    bindings["transportEditTempoAtPlayhead"] = juce::KeyPress();
    bindings["transportToggleTempoLane"] = juce::KeyPress();
    bindings["transportTapTempo"] = juce::KeyPress();
    bindings["transportCycleTimeDisplay"] = juce::KeyPress();
    // Selection stepping -- unbound like the transport family, reachable from MIDI Remote.
    bindings["selectNextModule"] = juce::KeyPress();
    bindings["selectPreviousModule"] = juce::KeyPress();
    bindings["selectNextTrack"] = juce::KeyPress();
    // The triplet and dotted Set Grid values are unbound so no existing chord changes.
    for (const auto& action : snapNoteValueActions())
        bindings[action.actionId] = juce::KeyPress();
    bindings["selectPreviousTrack"] = juce::KeyPress();

    bindings["toggleMidiRemotePanel"] = juce::KeyPress();
    bindings["showCanvas"] = juce::KeyPress();
    // Opt+Cmd+1..3 swap the tab at that place of the tab order into the main area, the same digit as its Cmd+digit
    // show key. Free: no other binding is Alt+Cmd+digit. The per-view swap actions are unbound by default.
    const auto commandAlt = juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier;
    const char* const swapDockTabIds[] = {"swapDockTab1ToMain", "swapDockTab2ToMain", "swapDockTab3ToMain"};
    for (int i = 0; i < 3; ++i)
        bindings[swapDockTabIds[i]] = juce::KeyPress('1' + i, commandAlt, 0);
    for (const char* id :
         {"swapTimelineToMain", "swapMixerToMain", "swapMidiRemoteToMain", "swapCanvasToMain", "detachMainView"})
        bindings[id] = juce::KeyPress();
    // Cmd+Shift+B -- show or hide the active bottom-panel tab's side pane. Plain Cmd+B is the library
    // sidebar; the Shift chord is free on every platform.
    bindings["toggleSidePane"] =
        juce::KeyPress('b', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
}

// The focus-region keys: the Tab cycle and the direct-focus chords (General).
void ShortcutManager::addFocusDefaultBindings() {
    // Project templates: File menu and Cmd+K; the key is the user's to give.
    bindings["newFromTemplate"] = juce::KeyPress();
    bindings["saveProjectAsTemplate"] = juce::KeyPress();
    // Tab/Shift+Tab cycle keyboard focus between the app's currently OPEN focus regions
    // (Library, Canvas, Timeline, AI Panel, Mod Matrix — see Source/UI/Layout/FocusRegion.h; a closed
    // region is skipped, never opened, by the cycle itself). Bare Tab is free to claim: this
    // codebase has never customized it (no KeyPress::tabKey/FocusTraverser/setExplicitFocusOrder
    // usage anywhere) — the only behaviour is JUCE's own generic
    // ComponentPeer::handleKeyPress fallback (a sibling-order focus jump with no notion of these
    // regions, triggered only when nothing else claims the key), which registering Tab here
    // deliberately supersedes with a well-defined region cycle.
    bindings["focusNextRegion"] = juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::noModifiers, 0);
    bindings["focusPrevRegion"] = juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
    // Direct-focus shortcuts OPEN a closed target region before focusing it (unlike Tab-cycling
    // above, which only ever visits what's already open). Cmd+Shift+M is deliberately NOT used
    // for Library: Cmd+M already owns "Toggle Mod Matrix", and 'm' went to "locateMaster"
    // (Graph, below) instead. Free on both
    // counts against the rest of this table: no other binding uses 't' or 'l' with Cmd+Shift
    // (toggleBottomPanel is bare Cmd+J; autoArrange is bare Cmd+L, a different category
    // entirely), and no component keyPressed() override hardcodes either chord.
    bindings["focusTimeline"] =
        juce::KeyPress('t', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Cmd+Shift+Up (Ctrl+Shift+Up off the Mac) climbs to the transport bar from any view: Up is "towards the top bar"
    // everywhere (Cmd+Up is the mixer's own top bar), and no table row or keyPressed override uses the chord.
    bindings["focusTransportBar"] = juce::KeyPress(
        juce::KeyPress::upKey, juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
}

void ShortcutManager::addGraphDefaultBindings() {
    // ---- Graph ----
    bindings["autoArrange"] = juce::KeyPress('l', juce::ModifierKeys::commandModifier, 0);
    // Cmd+Opt+S: Cmd+Shift+S is Save Project As. Modifier equality is exact, so Cmd+Alt+S can
    // never match the piano roll's bare Alt+S.
    bindings["saveSnippet"] =
        juce::KeyPress('s', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
    // Cmd+G / Cmd+Shift+G — the Cubase/Ableton convention for group/ungroup, and free on both
    // counts: 'g' appears nowhere else in this table, and no component keyPressed() override
    // matches it either.
    bindings["groupSelection"] = juce::KeyPress('g', juce::ModifierKeys::commandModifier, 0);
    bindings["ungroupSelection"] =
        juce::KeyPress('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    bindings["collapseMacro"] =
        juce::KeyPress('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
    // Fold and Pack Macros: a REAL Cmd+Ctrl+G on macOS. On Windows/Linux Cmd IS Ctrl, so that chord would be
    // Group's Ctrl+G; those platforms take Ctrl+Alt+Shift+G instead (free: Cmd+Alt+G and Cmd+Shift+G have no Ctrl).
    bindings["foldAndPackMacros"] =
        defaultsPlatform == DefaultsPlatform::Mac
            ? juce::KeyPress('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::ctrlModifier, 0)
            : juce::KeyPress('g',
                             juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier |
                                 juce::ModifierKeys::shiftModifier,
                             0);
    // Cmd+Shift+M — the chord "focusTimeline"/"focusLibrary"'s own comment above earmarked
    // ("'m' is reserved for a future Mixer-focus shortcut") once a mixer existed. Master/Audio
    // Output locate is exactly that need in its canvas-only, pre-mixer-panel form (is the
    // eventual destination), so it claims the chord now rather than leaving it idle; free on
    // both counts, same as when it was reserved — no other binding in this table uses 'm' with
    // Cmd+Shift (bare Cmd+M is toggleModMatrix, a different chord entirely; bare unmodified 'm'
    // is timelineMuteFocusedTrack, Timeline category), and no component keyPressed() override
    // hardcodes it either.
    bindings["locateMaster"] =
        juce::KeyPress('m', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Rename and Replace on the selected module card. F2 is the cross-platform rename key (on a Mac laptop it
    // needs Fn unless "Use F1, F2, etc. keys as standard function keys" is on; rebindable). Cmd+R is Repeat on the
    // Mac and Ctrl+R is Record everywhere, so Replace takes Cmd+Alt+R (Ctrl+Alt+R off the Mac), free on both counts.
    bindings["renameSelectedModule"] = juce::KeyPress(juce::KeyPress::F2Key, juce::ModifierKeys::noModifiers, 0);
    // Option+R is the second Rename key, one chord for whatever name has focus (a track header, a mixer column, a
    // card). Bare Alt+R is free: Replace is Cmd+Alt+R, and the timeline's R (arm) carries no modifier.
    bindings["renameSelectedModuleAlt"] = juce::KeyPress('r', juce::ModifierKeys::altModifier, 0);
    bindings["replaceSelectedModule"] =
        juce::KeyPress('r', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
    // The canvas's card keys, exactly the defaults CanvasCardKeyboard falls back to with no manager.
    // No other Graph action uses an arrow or Return; the timeline's and the piano roll's bare arrows
    // are other categories, and those surfaces never hold focus together with the canvas.
    const auto none = juce::ModifierKeys::noModifiers;
    const auto alt = juce::ModifierKeys::altModifier;
    bindings["canvasSelectCardLeft"] = juce::KeyPress(juce::KeyPress::leftKey, none, 0);
    bindings["canvasSelectCardRight"] = juce::KeyPress(juce::KeyPress::rightKey, none, 0);
    bindings["canvasSelectCardUp"] = juce::KeyPress(juce::KeyPress::upKey, none, 0);
    bindings["canvasSelectCardDown"] = juce::KeyPress(juce::KeyPress::downKey, none, 0);
    bindings["canvasMoveCardLeft"] = juce::KeyPress(juce::KeyPress::leftKey, alt, 0);
    bindings["canvasMoveCardRight"] = juce::KeyPress(juce::KeyPress::rightKey, alt, 0);
    bindings["canvasMoveCardUp"] = juce::KeyPress(juce::KeyPress::upKey, alt, 0);
    bindings["canvasMoveCardDown"] = juce::KeyPress(juce::KeyPress::downKey, alt, 0);
    bindings["canvasEnterCard"] = juce::KeyPress(juce::KeyPress::returnKey, none, 0);
    // Bare E, the mixer's own "open this EQ" key; the two sit in different focus areas.
    bindings["cardOpenEditor"] = juce::KeyPress('e', none, 0);
    // Bare U flips the focused Macros controller's polarity (a Uni / Bi switch); only read while a control holds focus.
    bindings["cardTogglePolarity"] = juce::KeyPress('u', none, 0);
    // Shift+U flips the Y axis of a focused XY pad, whose X axis is U's.
    bindings["cardTogglePolarityY"] = juce::KeyPress('u', juce::ModifierKeys::shiftModifier, 0);
}

void ShortcutManager::addClipLevelDefaultBindings() {
    // An audio clip's fades and gain: the handle moves the way the arrow points (Shift+Alt for the fade in, Ctrl+Alt
    // for the fade out), Up/Down with the same chord bends that fade's curve, Shift+Up/Down sets the gain. The same
    // chords belong to other categories (drum machine, piano roll). Off the Mac Cmd IS Ctrl, and Cmd+Alt+Left/Right
    // stays free (the removed tab-step keys), so the fade out takes Ctrl+Alt+Shift there.
    const juce::ModifierKeys shiftAlt{juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier};
    const juce::ModifierKeys ctrlAlt{defaultsPlatform == DefaultsPlatform::Mac
                                         ? juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier
                                         : juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier |
                                               juce::ModifierKeys::shiftModifier};
    bindings["timelineClipFadeInShorter"] = juce::KeyPress(juce::KeyPress::leftKey, shiftAlt, 0);
    bindings["timelineClipFadeInLonger"] = juce::KeyPress(juce::KeyPress::rightKey, shiftAlt, 0);
    bindings["timelineClipFadeOutLonger"] = juce::KeyPress(juce::KeyPress::leftKey, ctrlAlt, 0);
    bindings["timelineClipFadeOutShorter"] = juce::KeyPress(juce::KeyPress::rightKey, ctrlAlt, 0);
    bindings["timelineClipGainUp"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineClipGainDown"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineClipFadeInCurveUp"] = juce::KeyPress(juce::KeyPress::upKey, shiftAlt, 0);
    bindings["timelineClipFadeInCurveDown"] = juce::KeyPress(juce::KeyPress::downKey, shiftAlt, 0);
    bindings["timelineClipFadeOutCurveUp"] = juce::KeyPress(juce::KeyPress::upKey, ctrlAlt, 0);
    bindings["timelineClipFadeOutCurveDown"] = juce::KeyPress(juce::KeyPress::downKey, ctrlAlt, 0);
    // Cmd+Up / Down (Ctrl off the Mac): an audio clip's pitch a semitone up or down. The Alt arrow chords belong to the
    // track moves and the fades.
    bindings["timelineClipPitchUp"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0);
    bindings["timelineClipPitchDown"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0);
    // Shift+Opt+R / N: an audio clip's two process verbs (Reverse, Normalize), free everywhere in the app.
    bindings["timelineClipReverse"] =
        juce::KeyPress('r', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
    bindings["timelineClipNormalize"] =
        juce::KeyPress('n', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
    // Normalize to a typed level: no key until the user gives it one.
    bindings["timelineClipNormalizeTo"] = juce::KeyPress();
    // Shift+Opt+K: the audio clip editor's Keep only this.
    bindings["timelineClipKeepSelection"] =
        juce::KeyPress('k', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
}

namespace {
// Opt+X (Alt+X off the Mac): Cubase's Split at Cursor key. Cmd+T, Logic's, is Add..., Cmd+E is taken and no other
// binding uses 'x' with Alt alone.
void addSplitAtPlayheadBinding(std::map<juce::String, juce::KeyPress>& bindings) {
    bindings["timelineSplitAtPlayhead"] = juce::KeyPress('x', juce::ModifierKeys::altModifier, 0);
}

// Ctrl+Alt+Shift+M opens the metronome's options, beside the Ctrl+M toggle (Ctrl+Shift+M is Go to Output off the Mac).
void addMetronomeOptionsBinding(std::map<juce::String, juce::KeyPress>& bindings) {
    bindings["transportMetronomeOptions"] = juce::KeyPress(
        'm', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
}

// Punch In/Out beside the Ctrl+R / Ctrl+M transport chords on Ctrl+P; the range-setting rows stay unbound.
void addPunchBindings(std::map<juce::String, juce::KeyPress>& bindings) {
    bindings["transportTogglePunch"] = juce::KeyPress('p', juce::ModifierKeys::ctrlModifier, 0);
    bindings["transportPunchToLoop"] = juce::KeyPress();
    bindings["transportPunchToSelection"] = juce::KeyPress();
    bindings["transportClearPunch"] = juce::KeyPress();
}

// Zoom to fit (docs/timeline/view.md#keyboard-zoom-and-grid-commands): Z the selection (Logic's and Ableton's key),
// Shift+Z the whole song, Alt+Z the loop, Alt+Shift+Z back to the zoom before the last fit. No other binding uses 'z'
// without Cmd (Undo, Redo and Show Undo History hold it with Cmd).
void addZoomFitBindings(std::map<juce::String, juce::KeyPress>& bindings) {
    const auto shift = juce::ModifierKeys::shiftModifier;
    const auto alt = juce::ModifierKeys::altModifier;
    // Option+Cmd+Z is the Undo History panel (General), on Undo's and Redo's key: Logic opens its Undo History with
    // Option+Z, which here is Zoom to Loop. Filed here with the other 'z' keys.
    bindings["toggleUndoHistory"] = juce::KeyPress('z', juce::ModifierKeys::commandModifier | alt, 0);
    bindings["timelineZoomToSelection"] = juce::KeyPress('z', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineZoomToSong"] = juce::KeyPress('z', shift, 0);
    bindings["timelineZoomToLoop"] = juce::KeyPress('z', alt, 0);
    bindings["timelineZoomPrevious"] = juce::KeyPress('z', alt | shift, 0);
}

// Take lanes under an audio track (docs/timeline/take-comping.md): Ctrl+L shows or hides them (the
// Takes button in the track header does the same; off the Mac Cmd is Ctrl, where Ctrl+L is Auto Arrange, so the chord
// adds Alt), Cmd+Alt+Up / Down moves between the track's lanes, Cmd+Alt+Return swipes the bar under the playhead from
// the active lane into the composite, Shift+Alt+T adds an empty lane under the focused one, Cmd+Alt+Shift+K keeps the
// composite and plain T solos the focused lane's take (Ableton's audition key); Cmd+Alt+M (Ctrl+Alt+O off the Mac)
// opens Make a sound for the focused track or clip. Plain Up / Down / Left / Right / Enter work inside a lane as well.
void addTakeLaneBindings(std::map<juce::String, juce::KeyPress>& bindings, bool isMac) {
    addMetronomeOptionsBinding(bindings);
    addPunchBindings(bindings);
    addZoomFitBindings(bindings);
    addSplitAtPlayheadBinding(bindings); // filed here: a timeline binding group that is not part of the main function
    const auto takeChord = juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier;
    bindings["timelineToggleTakeLanes"] =
        isMac ? juce::KeyPress('l', juce::ModifierKeys::ctrlModifier, 0)
              : juce::KeyPress('l', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0);
    bindings["timelineTakeLaneUp"] = juce::KeyPress(juce::KeyPress::upKey, takeChord, 0);
    bindings["timelineTakeLaneDown"] = juce::KeyPress(juce::KeyPress::downKey, takeChord, 0);
    bindings["timelineSoloTake"] = juce::KeyPress('t', juce::ModifierKeys(), 0);
    // Off the Mac Cmd is Ctrl, where Ctrl+Alt+M is Toggle Mod Matrix, so the key is U there.
    bindings["timelineMakeSound"] = juce::KeyPress(isMac ? 'm' : 'o', takeChord, 0);
    bindings["timelineCompBar"] = juce::KeyPress(juce::KeyPress::returnKey, takeChord, 0);
    bindings["timelineKeepComposite"] = juce::KeyPress('k', takeChord | juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineInsertTakeLane"] =
        juce::KeyPress('t', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
}
} // namespace

void ShortcutManager::addTimelineDefaultBindings() {
    // ---- Timeline ----
    // The bare-key DAW conventions. All three are already what TimelinePanelComponent's
    // keyPressed() hardcoded before it started resolving them through here, so the defaults are
    // a no-op for anyone who has already learned them. timelineSnapToggle is shared with the
    // piano roll on purpose: one binding, one key, whichever surface has focus.
    // J, not Q: Cubase's own snap key. Q is Cubase's *quantise*, which is what the piano roll
    // uses it for, so leaving snap on Q made one letter mean two different verbs depending on
    // which timeline surface had focus. Still shared with the roll.
    bindings["timelineSnapToggle"] = juce::KeyPress('j', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineLoopSelection"] = juce::KeyPress('p', juce::ModifierKeys::noModifiers, 0);
    // F mirrors the transport strip's follow-playhead button; global like J/P (ShortcutScope.cpp). Bare L is not here:
    // Loop is the General transportToggleLoop, which works from every focus region.
    bindings["timelineFollowPlayheadToggle"] = juce::KeyPress('f', juce::ModifierKeys::noModifiers, 0);
    // Ctrl+F cycles the follow mode (Page / Smooth). A REAL ctrlModifier on the Mac; off the Mac Cmd IS Ctrl, so that
    // chord would be Cmd+F (focusLibrarySearch) and the key takes Ctrl+Alt+F.
    bindings["timelineFollowModeCycle"] =
        defaultsPlatform == DefaultsPlatform::Mac
            ? juce::KeyPress('f', juce::ModifierKeys::ctrlModifier, 0)
            : juce::KeyPress('f', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0);
    // Holding Cmd+Left / Cmd+Right glides the cursor (TimelinePanelComponent). Nothing else binds an arrow with
    // Cmd: the timeline's own arrows are bare (clips) or Alt (move clip), the grid cycle is Ctrl+Shift, and the
    // category-scoped conflict check sees no other Timeline binding on these chords.
    bindings["timelineGlideBack"] =
        juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys(juce::ModifierKeys::commandModifier), 0);
    bindings["timelineGlideForward"] =
        juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys(juce::ModifierKeys::commandModifier), 0);
    // Cubase's tool row (see synth::ui::EditTool for why 6 and 9 stay unclaimed). Bare
    // digits: category scoping is what makes that safe next to the Ctrl+Shift+digit grid block
    // below — and modifier equality is exact, so Ctrl+Shift+1 can never match a bare 1.
    bindings["timelineToolSelect"] = juce::KeyPress('1', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineToolRange"] = juce::KeyPress('2', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineToolSplit"] = juce::KeyPress('3', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineToolGlue"] = juce::KeyPress('4', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineToolErase"] = juce::KeyPress('5', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineToolMute"] = juce::KeyPress('7', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineToolDraw"] = juce::KeyPress('8', juce::ModifierKeys::noModifiers, 0);
    // The Draw tool's shapes (synth::ui::DrawShape), Shift+1..7 in strip order: each picks Draw and the
    // shape. Stored as Shift plus the digit, never as the shifted glyph; keyPressMatches maps the '!'
    // macOS delivers back to '1'. No shipped version bound Shift+digit, so no saved setting shadows these.
    bindings["timelineShapeFree"] = juce::KeyPress('1', juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineShapeLine"] = juce::KeyPress('2', juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineShapeSine"] = juce::KeyPress('3', juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineShapeTriangle"] = juce::KeyPress('4', juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineShapeSaw"] = juce::KeyPress('5', juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineShapeSquare"] = juce::KeyPress('6', juce::ModifierKeys::shiftModifier, 0);
    bindings["timelineShapeNoise"] = juce::KeyPress('7', juce::ModifierKeys::shiftModifier, 0);
    // Shift+8 opens the pen's shape flyout (Shift on the Draw key): no other action uses Shift+8
    // (snapSetHundredTwentyEighth is Ctrl+Shift+8, and modifier equality is exact).
    bindings["timelineShapeMenu"] = juce::KeyPress('8', juce::ModifierKeys::shiftModifier, 0);
    // Option+1 / Option+2: park the cursor on the left / right loop locator.
    //
    // A PLAIN Alt chord, deliberately NOT Ctrl+Shift+digit, and the reason is a real bug rather
    // than taste. These two briefly lived on Ctrl+Shift+1/2 — the chord the grid-set family
    // owns — and were dead in the app, because moving a DEFAULT binding does not migrate a
    // user's PERSISTED one: `saveToProperties` writes every action's key, so any install whose
    // settings had ever been saved still had `snapSetWhole`/`snapSetHalf` sitting on
    // Ctrl+Shift+1/2. `getActionsForKeyPress` then returned both ids for that chord, and
    // `MainComponent::keyPressed` takes "the first action bound to this key that HAS a command"
    // — so the stale grid COMMAND won and the locator jump never ran. Option+digit was never
    // bound to anything in any shipped version, so no persisted value can shadow it.
    //
    // Alt is also the one modifier family immune to the macOS shifted-character problem
    // `keyPressMatches` exists to work around: `charactersIgnoringModifiers` DOES ignore
    // Option, so Option+1 arrives carrying '1' and matches by key code directly. Stored as a
    // key code plus a modifier set, never as the glyph macOS delivers for Option+digit — the
    // same reason `pianoRollNavPrevNote` stores an arrow plus altModifier.
    bindings["timelineJumpToLocator1"] = juce::KeyPress('1', juce::ModifierKeys::altModifier, 0);
    bindings["timelineJumpToLocator2"] = juce::KeyPress('2', juce::ModifierKeys::altModifier, 0);
    // Bare m/s/r toggle Mute/Solo/Arm on whichever track header row currently holds
    // keyboard focus (TimelineTrackHeaderComponent::keyPressed) — a "bare letter surface action"
    // like J/P/F above, but panel-scoped: it acts on the focused row, so it never leaves the timeline
    // (ShortcutScope.cpp). Free on all three: no other binding in this table
    // uses a BARE (unmodified) m/s/r — 'm' elsewhere is always Cmd+M (toggleModMatrix), 's'
    // elsewhere is always Cmd/Cmd+Alt/Cmd+Shift/Alt/Ctrl+S, and 'r' elsewhere is always Cmd+R
    // (repeatSelection) — and modifier equality is exact, so none of those can ever match a bare
    // press. `timelineToolMute` (bare 7, "Mute Tool") is the one real naming-adjacency risk: it
    // is a different KEY (a digit, not a letter) so there is no binding collision, but the
    // Settings search matches DESCRIPTION text too, so these are named "Mute/Solo/Arm Focused
    // Track" rather than bare "Mute"/"Solo"/"Arm" to keep the two rows from reading as the same
    // feature in a filtered list.
    bindings["timelineMuteFocusedTrack"] = juce::KeyPress('m', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineSoloFocusedTrack"] = juce::KeyPress('s', juce::ModifierKeys::noModifiers, 0);
    bindings["timelineArmFocusedTrack"] = juce::KeyPress('r', juce::ModifierKeys::noModifiers, 0);
    // Bare I switches the focused audio track's input monitoring between On and Auto (the header's speaker button).
    bindings["timelineMonitorFocusedTrack"] = juce::KeyPress('i', juce::ModifierKeys::noModifiers, 0);
    // Bare A folds the focused row's automation lanes, the letter the header's automation button
    // used to carry. Free in every category: every other 'a' binding carries a modifier.
    bindings["timelineToggleTrackAutomation"] = juce::KeyPress('a', juce::ModifierKeys::noModifiers, 0);
    // Option+= / Option+- / Option+0 size the focused row, the zoom keys' shape on the one free
    // modifier: Option ignores the shifted-glyph problem, and no Option+=/-/0 is bound anywhere.
    bindings["timelineIncreaseTrackHeight"] = juce::KeyPress('=', juce::ModifierKeys::altModifier, 0);
    bindings["timelineDecreaseTrackHeight"] = juce::KeyPress('-', juce::ModifierKeys::altModifier, 0);
    bindings["timelineResetTrackHeight"] = juce::KeyPress('0', juce::ModifierKeys::altModifier, 0);
    // Cmd+D duplicates the focused track row. It shares the chord with the General "duplicateSelection"
    // on purpose: conflicts are per category, and the row's own keyPressed claims the key before the
    // command layer sees it, so Cmd+D elsewhere keeps its current meaning.
    bindings["timelineDuplicateFocusedTrack"] = juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0);
    // Cmd+C / Cmd+V copy and paste the selected tracks from a track row. Same arrangement as Cmd+D above: the row's
    // keyPressed claims the chord (only with two or more tracks selected / tracks copied), everywhere else the
    // General copy and paste keep it.
    bindings["timelineCopyFocusedTracks"] = juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0);
    // Cmd+A on a track row selects every track: the row claims the chord, and the General select-all keeps it for the
    // clip lane (all clips), the canvas and the piano roll.
    bindings["timelineSelectAllTracks"] = juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0);
    bindings["timelinePasteTracks"] = juce::KeyPress('v', juce::ModifierKeys::commandModifier, 0);
    // Cmd+G / Cmd+Shift+G group the selected tracks into a folder row and dissolve the focused folder, the chords of
    // the canvas's Group and Ungroup (conflicts are per category, and only a focused track row claims them).
    bindings["timelineGroupTracks"] = juce::KeyPress('g', juce::ModifierKeys::commandModifier, 0);
    bindings["timelineUngroupFolder"] =
        juce::KeyPress('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Cmd+Shift+Opt+F: Cmd+Opt+F would be Ctrl+Alt+F off the Mac, which the follow-mode cycle takes.
    bindings["timelineFreezeTrack"] = juce::KeyPress(
        'f', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier,
        0);
    addTakeLaneBindings(bindings, defaultsPlatform == DefaultsPlatform::Mac);
    // Ctrl+E shows the focused track's module. A REAL ctrlModifier on every platform (Cmd+E is taken on the Mac, and
    // off the Mac Cmd is Ctrl, so the one literal chord is the same everywhere). The Mixer's "mixerToggleEq" also
    // carries Ctrl+E on the Mac; conflicts are per category and the track row claims the key first, so neither moves.
    bindings["timelineShowFocusedTrackModule"] = juce::KeyPress('e', juce::ModifierKeys::ctrlModifier, 0);
    // Ctrl+Cmd+E opens or closes the focused plugin track's own window (Ctrl+E only focuses its module). A REAL
    // Cmd+Ctrl+E on the Mac; off the Mac Cmd IS Ctrl, so that chord would collapse into Ctrl+E and the key takes
    // Ctrl+Alt+E (free in the Timeline category; the Mixer's Ctrl+Alt+E is another category).
    bindings["timelineToggleFocusedTrackPluginWindow"] =
        defaultsPlatform == DefaultsPlatform::Mac
            ? juce::KeyPress('e', juce::ModifierKeys::commandModifier | juce::ModifierKeys::ctrlModifier, 0)
            : juce::KeyPress('e', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0);
    // Clip keyboard mode: bare arrows step between clips (Right on a track header enters its
    // clips), Return opens the clip in its editor, Alt+Left/Right move it one grid step.
    // Piano-roll and mixer arrow keys live in other categories, so nothing here conflicts.
    const juce::ModifierKeys none, alt{juce::ModifierKeys::altModifier};
    bindings["timelineClipPrevious"] = juce::KeyPress(juce::KeyPress::leftKey, none, 0);
    bindings["timelineClipNext"] = juce::KeyPress(juce::KeyPress::rightKey, none, 0);
    bindings["timelineClipAbove"] = juce::KeyPress(juce::KeyPress::upKey, none, 0);
    bindings["timelineClipBelow"] = juce::KeyPress(juce::KeyPress::downKey, none, 0);
    bindings["timelineClipOpen"] = juce::KeyPress(juce::KeyPress::returnKey, none, 0);
    bindings["timelineClipMoveEarlier"] = juce::KeyPress(juce::KeyPress::leftKey, alt, 0);
    bindings["timelineClipMoveLater"] = juce::KeyPress(juce::KeyPress::rightKey, alt, 0);
    // Shift+Cmd+D: Duplicate's Cmd+D plus Shift, bound nowhere else in any category.
    bindings["timelineClipDuplicateLinked"] =
        juce::KeyPress('d', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Shift+Cmd+J: bound nowhere else. The obvious Option+Cmd+S is Save Snippet, an Edit-menu command whose native key
    // equivalent fires before the timeline sees the key; Cmd+J is the bottom panel, so this is its Shift variant.
    bindings["timelineMakeSection"] =
        juce::KeyPress('j', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // Shift+Cmd+R: Repeat's Cmd+R plus Shift, free on the Mac. Off the Mac Ctrl+Shift+R is Repeat and Ctrl+Alt+R is
    // Replace, so Render takes Ctrl+Alt+Shift+R there.
    bindings["timelineRenderToAudioTrack"] =
        defaultsPlatform == DefaultsPlatform::Mac
            ? juce::KeyPress('r', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)
            : juce::KeyPress('r',
                             juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier |
                                 juce::ModifierKeys::shiftModifier,
                             0);
    // Backspace deletes the focused track (a row or a mixer strip), asking first; Delete counts too while this is
    // the binding (DeleteTrackKey.h). Backspace/Delete on clips and the canvas are fixed keys outside this table; a
    // track claims the key only while it has focus.
    bindings["timelineDeleteFocusedTrack"] =
        juce::KeyPress(juce::KeyPress::backspaceKey, juce::ModifierKeys::noModifiers, 0);
    // Alt+Up / Down move the focused automation lane within its track, or the focused modulator row, the way the
    // canvas moves a card and the mixer a row: every "move this item one place" action is Alt+arrow. No other
    // timeline action is on Alt+Up/Down; a curve editor with points selected keeps the chord for the points.
    bindings["timelineMoveLaneUp"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::altModifier, 0);
    bindings["timelineMoveLaneDown"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0);

    // REAL ctrlModifier, not commandModifier. On macOS the Ctrl+digit space is genuinely free
    // (Cmd+digit is reserved by hosts and by the native menu bar), which is what the user asked
    // for; on Windows/Linux juce::ModifierKeys::commandModifier IS ctrlModifier, so these read
    // as Ctrl+Shift+digit on every platform and the table needs no per-platform branch. The
    // digit key codes are what keeps them clear of the Cmd+Shift General bindings, which use
    // letters and the two zoom punctuation keys.
    //
    // These are back on their ORIGINAL Ctrl+Shift+digit home, which is also what every existing
    // install has persisted — see the locator note above for why briefly moving them to
    // Ctrl+Alt was the wrong half of the problem to solve.
    const int ctrlShift = juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier;
    bindings["snapSetWhole"] = juce::KeyPress('1', juce::ModifierKeys(ctrlShift), 0);
    bindings["snapSetHalf"] = juce::KeyPress('2', juce::ModifierKeys(ctrlShift), 0);
    bindings["snapSetQuarter"] = juce::KeyPress('3', juce::ModifierKeys(ctrlShift), 0);
    bindings["snapSetEighth"] = juce::KeyPress('4', juce::ModifierKeys(ctrlShift), 0);
    bindings["snapSetSixteenth"] = juce::KeyPress('5', juce::ModifierKeys(ctrlShift), 0);
    // 6/7/8 continue the row for the finer grid. Clear of everything on both counts:
    //  - Ctrl+Shift+digit appears nowhere else in this table (the Cmd+Shift General bindings are
    //    all letters plus the two zoom punctuation keys), so no binding-vs-binding conflict; and
    //  - the tool digits that share these key codes — bare 7 (Mute) and bare 8 (Draw); bare 6 is
    //    one of the three EditTool.h deliberately leaves unclaimed — carry NO modifiers, and
    //    modifier equality is exact on the binding side (keyPressMatches only normalizes the key
    //    CODE, never the modifier set), so Ctrl+Shift+7 can no more reach the Mute tool than
    //    Ctrl+Shift+1 could reach Select. The Option+digit locator pair above is a third
    //    modifier set on the same two key codes, and stays distinct for exactly the same reason.
    bindings["snapSetThirtySecond"] = juce::KeyPress('6', juce::ModifierKeys(ctrlShift), 0);
    bindings["snapSetSixtyFourth"] = juce::KeyPress('7', juce::ModifierKeys(ctrlShift), 0);
    bindings["snapSetHundredTwentyEighth"] = juce::KeyPress('8', juce::ModifierKeys(ctrlShift), 0);
    // Same modifier family as the eight above (they are the same verb, stepped instead of
    // absolute), on the horizontal arrows: coarser is left, finer is right, which matches the
    // snap combo reading coarsest-to-finest top-to-bottom. The piano roll's arrow bindings are
    // bare/Shift/Alt, so Ctrl+Shift is clear of all six of those as well.
    bindings["snapCyclePrev"] = juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys(ctrlShift), 0);
    bindings["snapCycleNext"] = juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys(ctrlShift), 0);
}

void ShortcutManager::addDrumMachineDefaultBindings() {
    // The defaults DrumMachineComponent::keyPressed() falls back to when no manager is installed.
    bindings["drumMachineToggleHit"] = juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::noModifiers, 0);
    bindings["drumMachineToggleAccent"] =
        juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier, 0);
    bindings["drumMachineLouder"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0);
    bindings["drumMachineSofter"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0);
    bindings["drumMachineCarryRight"] =
        juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::commandModifier, 0);
    bindings["drumMachineCarryLeft"] = juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::commandModifier, 0);
    // Shift+arrows select cells from the focus, as in every list and grid; loudness and carry therefore take Cmd.
    // Cmd+Left/Right is also the timeline's cursor glide: the grid consumes it first while it has the focus.
    for (const auto& [action, code] : {std::pair<const char*, int>{"drumMachineSelectLeft", juce::KeyPress::leftKey},
                                       {"drumMachineSelectRight", juce::KeyPress::rightKey},
                                       {"drumMachineSelectUp", juce::KeyPress::upKey},
                                       {"drumMachineSelectDown", juce::KeyPress::downKey}})
        bindings[action] = juce::KeyPress(code, juce::ModifierKeys::shiftModifier, 0);
    // Shift+Space, not Space: plain Space stays the song's play key from every control, as in the Sounds view.
    bindings["drumMachinePlayClip"] = juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier, 0);
    // A drum's own length: Alt+Left / Alt+Right by a step, Alt+Shift by a bar. Conflicts are per category, and the
    // grid claims these before the timeline's clip-move chords (also Alt+arrows) can see them.
    const auto alt = juce::ModifierKeys::altModifier;
    const auto altShift = juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
    bindings["drumMachineRowShorter"] = juce::KeyPress(juce::KeyPress::leftKey, alt, 0);
    bindings["drumMachineRowLonger"] = juce::KeyPress(juce::KeyPress::rightKey, alt, 0);
    bindings["drumMachineRowShorterBar"] = juce::KeyPress(juce::KeyPress::leftKey, altShift, 0);
    bindings["drumMachineRowLongerBar"] = juce::KeyPress(juce::KeyPress::rightKey, altShift, 0);
}

void ShortcutManager::addEqDefaultBindings() {
    // The defaults EQCurveComponent::keyPressed() falls back to when no manager is installed. Shift on any arrow is
    // the fine step, so none of these carries it. The plus key has no modifier here: the curve also takes it as Shift+=
    // (how a US keyboard sends it) and as the numpad plus while this default stands.
    const auto none = juce::ModifierKeys::noModifiers;
    const auto alt = juce::ModifierKeys::altModifier;
    bindings["eqSelectPrev"] = juce::KeyPress(juce::KeyPress::leftKey, none, 0);
    bindings["eqSelectNext"] = juce::KeyPress(juce::KeyPress::rightKey, none, 0);
    bindings["eqMoveLeft"] = juce::KeyPress(juce::KeyPress::leftKey, alt, 0);
    bindings["eqMoveRight"] = juce::KeyPress(juce::KeyPress::rightKey, alt, 0);
    bindings["eqMoveUp"] = juce::KeyPress(juce::KeyPress::upKey, alt, 0);
    bindings["eqMoveDown"] = juce::KeyPress(juce::KeyPress::downKey, alt, 0);
    bindings["eqWidthUp"] = juce::KeyPress(juce::KeyPress::upKey, none, 0);
    bindings["eqWidthDown"] = juce::KeyPress(juce::KeyPress::downKey, none, 0);
    bindings["eqSolo"] = juce::KeyPress('s', none, 0);
    bindings["eqTypeMenu"] = juce::KeyPress('t', none, 0);
    bindings["eqAddBand"] = juce::KeyPress('+', none, 0);
    bindings["eqRemoveBand"] = juce::KeyPress(juce::KeyPress::backspaceKey, none, 0);
    bindings["eqDuplicateBand"] = juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0);
    bindings["allEqsPrevious"] = juce::KeyPress('[', juce::ModifierKeys::commandModifier, 0);
    bindings["allEqsNext"] = juce::KeyPress(']', juce::ModifierKeys::commandModifier, 0);
}

void ShortcutManager::addPianoRollDefaultBindings() {
    // ---- Piano roll ----
    // Exactly the defaults PianoRollComponent::keyPressed() falls back to when no manager is
    // installed — see its matchesAction(). Registering them here is what makes them rebindable;
    // MISSING one from this table would make that key INERT the moment a manager is installed,
    // which is what ShortcutManagerTest's surface-id tripwire exists to catch.
    bindings["pianoRollNudgeLeft"] = juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::noModifiers, 0);
    bindings["pianoRollNudgeRight"] = juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::noModifiers, 0);
    bindings["pianoRollTransposeUp"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::noModifiers, 0);
    bindings["pianoRollTransposeDown"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::noModifiers, 0);
    bindings["pianoRollTransposeOctaveUp"] =
        juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0);
    bindings["pianoRollTransposeOctaveDown"] =
        juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0);
    bindings["pianoRollNavPrevNote"] = juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0);
    bindings["pianoRollNavNextNote"] = juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::altModifier, 0);
    // BARE Q IS QUANTISE in the piano roll (Cubase parity): on a note editor the most reachable
    // key belongs to the verb you use constantly, not to an on/off switch you set once a session.
    // Snap moved off Q to J — but as the SHARED "timelineSnapToggle" (which is J), not as a
    // piano-roll action of its own: two rebindable actions both labelled "Toggle Snap", both
    // defaulting to J and both flipping the same TimelineViewState flag would be a Settings list
    // the user cannot reason about. One binding, one key, whichever surface has focus, exactly as
    // before — only the key it lands on changed.
    bindings["pianoRollQuantise"] = juce::KeyPress('q', juce::ModifierKeys::noModifiers, 0);
    // Alt+Q: the length twin of bare Q -- quantises note LENGTHS instead of note starts. Clear
    // of both bare Q and Option+Shift+Q below on every platform: modifier equality is exact, and
    // keyPressMatches never normalizes Alt out of a chord.
    bindings["pianoRollQuantiseLength"] = juce::KeyPress('q', juce::ModifierKeys::altModifier, 0);
    // Pitch quantise keeps Option+Shift+Q: still recognisably the same "Q family" verb, and one
    // chord away from anything destructive. Stored as a KEY CODE plus a modifier set, never as the
    // Unicode glyph macOS actually delivers for Option+letter ('œ' for Option+Q) — keyPressMatches
    // compares key codes, the same reason "pianoRollNavPrevNote" can store an arrow key plus
    // altModifier and still match.
    bindings["pianoRollQuantisePitches"] =
        juce::KeyPress('q', juce::ModifierKeys(juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier), 0);
    // Shift+Q opens the Groove chip's menu (swing, timing drift, another clip's feel): the Q family, one modifier up.
    bindings["pianoRollQuantiseGroove"] = juce::KeyPress('q', juce::ModifierKeys::shiftModifier, 0);
    // Shift+F opens the Functions chip's menu (legato, fixed length, transpose, velocity, delete overlaps and
    // doubles); each of its verbs is also a rebindable action, unbound by default.
    bindings["pianoRollMidiFunctions"] = juce::KeyPress('f', juce::ModifierKeys::shiftModifier, 0);
    bindings["pianoRollLegato"] = juce::KeyPress();
    bindings["pianoRollFixedLength"] = juce::KeyPress();
    bindings["pianoRollDeleteOverlaps"] = juce::KeyPress();
    bindings["pianoRollDeleteDuplicates"] = juce::KeyPress();
    bindings["pianoRollVelocityUp"] = juce::KeyPress();
    bindings["pianoRollVelocityDown"] = juce::KeyPress();
    // Option+S, the keyboard twin of the header's row-filter chip. Clear of "pianoRollToggleScalePanel"
    // (Ctrl+S, below) on every platform: modifier equality is exact, and Alt is Alt even on
    // Windows/Linux where JUCE's Cmd collapses onto Ctrl.
    bindings["pianoRollToggleScaleFilter"] = juce::KeyPress('s', juce::ModifierKeys::altModifier, 0);
    // Real ctrlModifier, deliberately NOT commandModifier — "savePreset" already owns Cmd+S, and
    // this toggle must never be that shortcut wearing a different hat. On macOS the two chords
    // are genuinely distinct physical keys. On Windows/Linux, where juce::ModifierKeys::
    // commandModifier IS ctrlModifier, a bare Ctrl+S while the roll has focus toggles the panel
    // INSTEAD of saving — the same "whichever surface has focus wins" contract
    // "timelineSnapToggle" already follows for its own bare 'q', and exactly why this is filed
    // under PianoRoll (a scoped category) rather than General: EveryDefaultBindingIsUnique only
    // checks within a category, by design.
    bindings["pianoRollToggleScalePanel"] = juce::KeyPress('s', juce::ModifierKeys::ctrlModifier, 0);
    // Show / hide the velocity strip: a REAL Ctrl+V on macOS (Cmd+V is Paste), Cmd+Shift+V on
    // Windows/Linux, where Cmd IS Ctrl — the same per-platform split as "toggleAiPanel" above.
    bindings["pianoRollToggleVelocityLane"] =
        defaultsPlatform == DefaultsPlatform::Mac
            ? juce::KeyPress('v', juce::ModifierKeys::ctrlModifier, 0)
            : juce::KeyPress('v', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    // The next lane under the notes (velocity, then each controller curve): the strip's key with Shift.
    bindings["pianoRollNextLane"] =
        defaultsPlatform == DefaultsPlatform::Mac
            ? juce::KeyPress('v', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier, 0)
            : juce::KeyPress('v',
                             juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier |
                                 juce::ModifierKeys::shiftModifier,
                             0);

    // Show / hide the mixer's Inserts, Sends and EQ rows from any focus -- the keyboard twins of its
    // toolbar toggles. On macOS a REAL Ctrl+letter, like "pianoRollToggleScalePanel": Cmd+S is Save and
    // Cmd+I/E are taken, while Ctrl is a distinct physical key there. (Ctrl+S is also the piano roll's
    // Scale panel: a focused piano roll takes it first, anywhere else it is the Sends key.) On
    // Windows/Linux Cmd IS Ctrl, so Ctrl+S would shadow Save; those platforms take Ctrl+Alt+letter
    // instead, except Sends: Ctrl+Alt+S is Save Snippet there, so Sends takes Ctrl+Alt+D (the "d" of Sends).
    const auto mixerSectionMods =
        defaultsPlatform == DefaultsPlatform::Mac
            ? juce::ModifierKeys(juce::ModifierKeys::ctrlModifier)
            : juce::ModifierKeys(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier);
    bindings["mixerToggleInserts"] = juce::KeyPress('i', mixerSectionMods, 0);
    bindings["mixerToggleSends"] =
        juce::KeyPress(defaultsPlatform == DefaultsPlatform::Mac ? 's' : 'd', mixerSectionMods, 0);
    bindings["mixerToggleEq"] = juce::KeyPress('e', mixerSectionMods, 0);
    // The "u" of loudness: L is the take lanes'.
    bindings["mixerResetLoudness"] = juce::KeyPress('u', mixerSectionMods, 0);

    // Down moves from the focused column into its insert, send and EQ rows (Tab is the app-wide region cycle, so it
    // stays free); bare E opens the focused column's EQ. Return is not free for the EQ: it already selects the focused
    // column on the canvas.
    bindings["mixerEnterRows"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::noModifiers, 0);
    bindings["mixerOpenEq"] = juce::KeyPress('e', juce::ModifierKeys::noModifiers, 0);
    // Bare C opens the focused column's colour picker, the keyboard twin of a click on its colour dot.
    bindings["mixerOpenColour"] = juce::KeyPress('c', juce::ModifierKeys::noModifiers, 0);
    // Option+Shift+Left / Option+Shift+Right pan the focused column (the plain arrows walk the columns, Shift+arrows
    // extend the strip selection, Option+arrows move the selected strips); H hides it, or shows and hides the side
    // pane's cursor row while that list has the keyboard.
    const auto mixerPanMods = juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
    bindings["mixerPanLeft"] = juce::KeyPress(juce::KeyPress::leftKey, mixerPanMods, 0);
    bindings["mixerPanRight"] = juce::KeyPress(juce::KeyPress::rightKey, mixerPanMods, 0);
    bindings["mixerToggleChannelHidden"] = juce::KeyPress('h', juce::ModifierKeys::noModifiers, 0);
    // Bare G links the focused strip with the selected strips (their faders, mute and solo then move together), or
    // unlinks it when it is already linked.
    bindings["mixerToggleChannelLink"] = juce::KeyPress('g', juce::ModifierKeys::noModifiers, 0);
    // Bare B bypasses the focused send or insert row; it is only read while a row holds the panel's row focus.
    bindings["mixerToggleRowBypass"] = juce::KeyPress('b', juce::ModifierKeys::noModifiers, 0);
    // Shift+B -- the focused strip's EQ bypass, from the column itself (B belongs to the focused row).
    bindings["mixerToggleEqBypass"] = juce::KeyPress('b', juce::ModifierKeys::shiftModifier, 0);
    // Alt+Up / Alt+Down move the focused row one place within its list (the zones pane's own Alt+Up/Down is a
    // different focus region, so the two never meet).
    bindings["mixerMoveRowUp"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::altModifier, 0);
    bindings["mixerMoveRowDown"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0);
    // Cmd+Up (Ctrl+Up off the Mac, where Cmd is Ctrl) climbs from the focused column to the top bar's key ring.
    bindings["mixerFocusTopBar"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0);
    // Shift+Up / Shift+Down nudge the focused fader 1 dB (Alt added: 0.1 dB); plain Down goes into the rows and Cmd+Up
    // is the top bar, so the fader takes Shift.
    bindings["mixerNudgeFaderUp"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0);
    bindings["mixerNudgeFaderDown"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0);
}

// The card layout editor's list keys: Space shows or hides the focused control, Cmd+Up/Down moves it
// (the list's plain Up/Down move the focus), Return renames it. The panel is the only thing focused
// while it is open, so these share keys freely with the other categories.
// Bare P flips the focused track's Poly voice toggle. The Timeline's own bare P (loop the selection) is a different
// category on purpose: a header row holding focus claims P only when it has a toggle, and every other surface keeps
// its P, so the two never meet in one focus context.
void ShortcutManager::addTrackHeaderDefaultBindings() {
    bindings["trackHeaderTogglePoly"] = juce::KeyPress('p', juce::ModifierKeys::noModifiers, 0);
}

// Bare P plays the selected recording while the Sampler's map window has focus. Its own category: the map window
// holds the keyboard alone, and no other P is read there.
void ShortcutManager::addSamplerMapDefaultBindings() {
    bindings["samplerMapPlaySelected"] = juce::KeyPress('p', juce::ModifierKeys::noModifiers, 0);
}

// The AI panel's title-bar keys, read while keyboard focus is anywhere in the panel (message box included). Opt+Cmd
// on the Mac; off the Mac Cmd is Ctrl, so N and Y become Ctrl+Alt+N and Ctrl+Alt+Y and Export takes X, because
// Ctrl+Alt+E is the timeline's plugin-window key and the mixer's EQ toggle there. A (ask about the selection) opens the
// panel from anywhere and puts the selection chips back; P (point at something) opens it and starts Point mode.
void ShortcutManager::addAIChatDefaultBindings() {
    const auto optCmd = juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier;
    bindings["aiNewChat"] = juce::KeyPress('n', optCmd, 0);
    bindings["aiHistory"] = juce::KeyPress('y', optCmd, 0);
    bindings["aiAskAboutSelection"] = juce::KeyPress('a', optCmd, 0);
    bindings["aiPoint"] = juce::KeyPress('p', optCmd, 0);
    bindings["aiEditLastMessage"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::noModifiers, 0);
    bindings["aiExportChat"] = juce::KeyPress(defaultsPlatform == DefaultsPlatform::Mac ? 'e' : 'x', optCmd, 0);
}

// The shape window's tools: 1 the plain cursor (the timeline's Select digit), 2..8 the Draw pens in flyout order.
// Their own category: the window holds the keyboard alone, so the timeline's bare digits never meet them.
void ShortcutManager::addShapeEditorDefaultBindings() {
    int digit = '1';
    for (const char* tool : {"Select", "Free", "Line", "Sine", "Triangle", "Saw", "Square", "Steps"})
        bindings["shapeEditorTool" + juce::String(tool)] = juce::KeyPress(digit++, juce::ModifierKeys::noModifiers, 0);
    // The curve and EQ windows' way back from a zoom; plain Cmd+0 focuses the main view.
    bindings["pointEditorZoomFit"] =
        juce::KeyPress('0', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
}

void ShortcutManager::addLayoutEditorDefaultBindings() {
    bindings["layoutEditorToggleShown"] = juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::noModifiers, 0);
    bindings["layoutEditorMoveUp"] = juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0);
    bindings["layoutEditorMoveDown"] = juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0);
    bindings["layoutEditorRename"] = juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::noModifiers, 0);
    // The on-card editor's nudge: an arrow moves the focused control 1 px, Shift+arrow 8 px.
    const auto arrow = [](int keyCode, bool big) {
        return juce::KeyPress(keyCode, big ? juce::ModifierKeys::shiftModifier : juce::ModifierKeys::noModifiers, 0);
    };
    bindings["layoutEditorNudgeLeft"] = arrow(juce::KeyPress::leftKey, false);
    bindings["layoutEditorNudgeRight"] = arrow(juce::KeyPress::rightKey, false);
    bindings["layoutEditorNudgeUp"] = arrow(juce::KeyPress::upKey, false);
    bindings["layoutEditorNudgeDown"] = arrow(juce::KeyPress::downKey, false);
    bindings["layoutEditorNudgeLeftBig"] = arrow(juce::KeyPress::leftKey, true);
    bindings["layoutEditorNudgeRightBig"] = arrow(juce::KeyPress::rightKey, true);
    bindings["layoutEditorNudgeUpBig"] = arrow(juce::KeyPress::upKey, true);
    bindings["layoutEditorNudgeDownBig"] = arrow(juce::KeyPress::downKey, true);
    // Backspace takes the focused control off the card, as "Hide from card" does (Delete does too, unbound).
    bindings["layoutEditorRemoveControl"] =
        juce::KeyPress(juce::KeyPress::backspaceKey, juce::ModifierKeys::noModifiers, 0);
    // A control on a lane card: Alt+arrow moves it to another slot, Shift+Alt+arrow places it freely (1 px, 4 held) and
    // Shift+Alt+0 puts it back at its slot.
    const auto alt = juce::ModifierKeys::altModifier;
    const auto shiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    bindings["layoutEditorLanePrevSlot"] = juce::KeyPress(juce::KeyPress::leftKey, alt, 0);
    bindings["layoutEditorLaneNextSlot"] = juce::KeyPress(juce::KeyPress::rightKey, alt, 0);
    bindings["layoutEditorLaneSlotUp"] = juce::KeyPress(juce::KeyPress::upKey, alt, 0);
    bindings["layoutEditorLaneSlotDown"] = juce::KeyPress(juce::KeyPress::downKey, alt, 0);
    bindings["layoutEditorLaneNudgeLeft"] = juce::KeyPress(juce::KeyPress::leftKey, shiftAlt, 0);
    bindings["layoutEditorLaneNudgeRight"] = juce::KeyPress(juce::KeyPress::rightKey, shiftAlt, 0);
    bindings["layoutEditorLaneNudgeUp"] = juce::KeyPress(juce::KeyPress::upKey, shiftAlt, 0);
    bindings["layoutEditorLaneNudgeDown"] = juce::KeyPress(juce::KeyPress::downKey, shiftAlt, 0);
    bindings["layoutEditorLaneNudgeReset"] = juce::KeyPress('0', shiftAlt, 0);
}
