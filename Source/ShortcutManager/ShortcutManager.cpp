// Concern: ShortcutManager's bindings, key matching, conflict checks and category lookups. Kept out of
// ShortcutManager.h so a change here does not recompile every file that includes that header.
#include "ShortcutManager.h"

#include <cwctype>

// ShortcutCategory:
/** Which part of the app an action belongs to. Two jobs, and it is worth being explicit that they
 *  are the same list for a reason:
 *
 *  1. The Settings tab groups its rows into collapsible sections by category, so a user hunting for
 *     "the piano roll's transpose key" has one place to look instead of a 49-row flat list.
 *  2. Conflict detection is SCOPED to a category (see ShortcutManager::getConflictingAction). The
 *     surfaces never have keyboard focus at the same time, so a bare P meaning "loop the selection"
 *     in the timeline is not in competition with a bare P anywhere else — reporting that as a
 *     collision would force the bare-key DAW conventions (Q/L/P, the tool digits, the arrow keys)
 *     into modifier combinations nobody uses.
 *
 *  General is the residual, and deliberately wide: anything routed by
 *  MainComponent::resolveEditSurface() (copy/paste/cut/duplicate/repeat/select-all, and both zoom
 *  pairs) is General because it means something on EVERY surface — one key, whichever editor has
 *  focus. Graph holds only the verbs that have no meaning anywhere else. */

// Public juce::ChangeBroadcaster so MULTIPLE surfaces can each react to a rebind independently —
// TimelinePanelComponent's tool-strip/snap/follow tooltips and (in a future cached-tooltip surface)
// anyone else, all via addChangeListener(this)/removeChangeListener(this), unsubscribing in their
// destructors since a ShortcutManager (owned by MainComponent) outlives them. This is DELIBERATELY
// additive alongside the pre-existing single-slot `onBindingsChanged` callback below (which
// MainComponent's own ctor already claims for updateCommandShortcuts()) rather than replacing it —
// a second listener assigning onBindingsChanged would silently clobber MainComponent's own
// subscription, since a bare std::function has exactly one slot.

// A ShortcutManager is usually a MainComponent-owned member that outlives every UI
// surface holding a raw pointer to it, but a test that declares one as a LOCAL after the
// component under test gets the opposite lifetime — the manager destructs first (reverse
// declaration order) and a component whose OWN destructor unconditionally dereferences its
// `shortcuts_` pointer (TimelinePanelComponent, which removeChangeListener()s itself) is a
// heap-use-after-free the moment it destructs afterwards. Weak-referenceable so a holder that
// cares (see TimelinePanelComponent::shortcutsWeak_) can guard its teardown against exactly
// that instead of trusting every call site to remember an explicit setShortcutManager(nullptr)
// before scope exit — the idiom the test files use, but which is a test-authoring convention, not a
// compiler-enforced guarantee.

/** Rebuilds every binding from the defaults of `platform` (and makes migrations follow it). */
void ShortcutManager::setDefaultsPlatform(DefaultsPlatform platform) {
    defaultsPlatform = platform;
    resetToDefaults();
    sendSynchronousChangeMessage();
}

ShortcutManager::ShortcutManager() {
    for (const auto& entry : getActionTable())
        actionIds.add(entry.id);
    resetToDefaults();
}

void ShortcutManager::saveToProperties() {
    // Persistence is opt-in (no appProperties/no user-settings file is a legal, permanent
    // state — see loadFromProperties), but a binding that just changed in memory is real
    // either way, so the notification below is UNCONDITIONAL: a caller with nothing to persist
    // to disk still has every live listener told about the change, rather than being silently
    // skipped alongside the persistence it never asked for.
    if (appProperties != nullptr) {
        if (auto* settings = appProperties->getUserSettings()) {
            for (auto& actionId : actionIds)
                settings->setValue("shortcut_" + actionId, encodeKeyPress(bindings.at(actionId)));
            appProperties->saveIfNeeded();
        }
    }
    if (onBindingsChanged)
        onBindingsChanged();
    // Synchronous on purpose: binding edits only ever happen on the message thread (the
    // Settings tab), and the subscribers rebuild tooltip strings — an async post would leave a
    // window where a just-rebound key shows its old hint, and makes headless tests
    // non-deterministic (nothing pumps the queue mid-test).
    sendSynchronousChangeMessage();
}

juce::KeyPress ShortcutManager::getBinding(const juce::String& actionId) const {
    auto it = bindings.find(actionId);
    return it != bindings.end() ? it->second : juce::KeyPress();
}

/** EVERY action bound to `key`, in getActionIds() order. Plural because one keypress can now
 *  legitimately name more than one action: a bare Left arrow is the piano roll's nudge AND
 *  nothing else, but the general shape ("a surface action and a command action could share a
 *  key across categories") is exactly what category-scoped conflict checking permits. Callers
 *  that dispatch commands walk this and take the first entry with a real command — see
 *  MainComponent::keyPressed. */
juce::StringArray ShortcutManager::getActionsForKeyPress(const juce::KeyPress& key) const {
    juce::StringArray matches;
    for (const auto& actionId : actionIds)
        if (keyPressMatches(getBinding(actionId), key))
            matches.add(actionId);
    return matches;
}

/** THE one "did this keystroke fire that binding?" rule, shared by this class and by every
 *  component that resolves a surface action for itself (PianoRollComponent::matchesAction,
 *  TimelinePanelComponent::matchesAction). True when:
 *
 *   - the two are equal — key code compared case-insensitively, modifiers compared EXACTLY,
 *     which is what keeps Left / Shift+Left / Alt+Left three separate bindings and what keeps
 *     Ctrl+Shift+1 from ever matching a bare 1; OR
 *   - BOTH sides carry Shift and their key codes share a US-layout unshifted base — '!' and '1'
 *     are one physical key, so Ctrl+Shift+'!' fires the binding stored as Ctrl+Shift+'1'.
 *
 *  An invalid binding (an action the user cleared, or an id this build has never heard of)
 *  matches nothing.
 *
 *  WHY THE SECOND BRANCH EXISTS — the bug it fixes. On macOS,
 *  juce_NSViewComponentPeer_mac.mm's getKeyCodeFromEvent() derives a KeyPress's key code from
 *  `[ev charactersIgnoringModifiers]`, and its own comment concedes: "Unfortunately,
 *  charactersIgnoringModifiers does not ignore the shift key" — it compensates ONLY by
 *  upper-casing letters. So a Shift-chorded digit or symbol reaches keyPressed carrying the
 *  SHIFTED character as its key code: Ctrl+Shift+1 arrives as KeyPress('!', ctrl|shift) and
 *  never equalled the stored '1'. That killed the entire Ctrl+Shift+digit grid block AND both
 *  Cmd+Shift zoom keys (Cmd+Shift+'=' arrives as '+') in the real app, while every headless test
 *  stayed green — a test builds KeyPress('1', mods) directly and never goes through the peer.
 *
 *  LIMITATION, stated plainly: the table below is the US ANSI layout. Doing this properly needs
 *  the platform VIRTUAL key code, which identifies the physical key independently of layout and
 *  which juce::KeyPress does not carry — the peer has already collapsed the event to a character
 *  before any of our code sees it. On a layout where Shift+3 is not '#' (UK, French, German…)
 *  the affected chord falls back to exact match, i.e. exactly the behaviour it had before this
 *  function existed: nothing gets worse, and the layouts covered are the overwhelming majority.
 *  Bare (unshifted) keys and every letter are unaffected on every layout. */
bool ShortcutManager::keyPressMatches(const juce::KeyPress& binding, const juce::KeyPress& pressed) {
    if (!binding.isValid())
        return false;
    // Modifiers are never normalized — only the key CODE is. That is what keeps the bare tool
    // digits clear of the Ctrl+Shift grid commands they share key codes with.
    if (binding.getModifiers() != pressed.getModifiers())
        return false;
    if (foldKeyCodeCase(binding.getKeyCode()) == foldKeyCodeCase(pressed.getKeyCode()))
        return true;
    if (!binding.getModifiers().isShiftDown() || !pressed.getModifiers().isShiftDown())
        return false;
    return usLayoutUnshiftedBase(binding.getKeyCode()) == usLayoutUnshiftedBase(pressed.getKeyCode());
}

juce::String ShortcutManager::getActionForKeyPress(const juce::KeyPress& key) const {
    const auto matches = getActionsForKeyPress(key);
    return matches.isEmpty() ? juce::String() : matches[0];
}

// Broadcasts synchronously (see saveToProperties for why sync): the MUTATION is what the
// tooltip subscribers care about, and a caller that rebinds without persisting (tests, any
// future programmatic rebind) must still refresh them. A Settings-tab rebind therefore fires
// listeners twice (here and in saveToProperties) — the refresh is idempotent and cheap.
void ShortcutManager::setBinding(const juce::String& actionId, const juce::KeyPress& key) {
    bindings[actionId] = key;
    sendSynchronousChangeMessage();
}

/** The action already using `key` IN THE SAME CATEGORY as `actionId`, or an empty string.
 *
 *  Category-scoped on purpose (see ShortcutCategory): two surfaces that can never hold keyboard
 *  focus simultaneously may share a key, and the bare-key DAW conventions depend on it — the
 *  timeline's Q/L/P and tool digits, and the piano roll's arrows, would otherwise all read as
 *  collisions with each other and with any future surface. WITHIN a category the check is as
 *  strict as it ever was: a second General Cmd+X still reports the first one, which is what the
 *  Settings tab's auto-swap acts on.
 *
 *  An unknown `actionId` is treated as General, so a stray id can never silently claim a key
 *  that a real General action already owns. */
juce::String ShortcutManager::getConflictingAction(const juce::String& actionId, const juce::KeyPress& key) const {
    const auto category = getCategory(actionId);
    for (auto& [otherId, binding] : bindings) {
        if (otherId == actionId || getCategory(otherId) != category)
            continue;
        if (bindingsCollide(binding, key))
            return otherId;
    }
    return {};
}

/** Rebuilds `bindings` from scratch. Split by category (General/Graph/Timeline/Piano roll)
 *  into the addXDefaultBindings() helpers below purely to keep this function itself under the
 *  file's function-size cap -- the category split already existed as `// ---- X ----` comments
 *  in a single function; this promotes it to real structure. */
void ShortcutManager::resetToDefaults() {
    bindings.clear();
    addGeneralDefaultBindings();
    addGraphDefaultBindings();
    addTimelineDefaultBindings();
    addClipLevelDefaultBindings();
    addPianoRollDefaultBindings();
    addDrumMachineDefaultBindings();
    addLayoutEditorDefaultBindings();
    addEqDefaultBindings();
    addTrackHeaderDefaultBindings();
    addSamplerMapDefaultBindings();
    addAIChatDefaultBindings();
    addShapeEditorDefaultBindings();
}

// The non-character keys named in words: their key codes are control characters (Return is 13, Escape 27) or sit
// above 0x10000, so charToString would draw a stray glyph and the Settings search would match nothing readable.
// Empty for a key without a name here.
static juce::String namedKeyLabel(int keyCode) {
    struct Named {
        int code;
        const char* label;
    };
    static const Named named[] = {
        {juce::KeyPress::returnKey, "Return"},
        {juce::KeyPress::escapeKey, "Escape"},
        {juce::KeyPress::tabKey, "Tab"},
        {juce::KeyPress::backspaceKey, "Backspace"},
        {juce::KeyPress::deleteKey, "Delete"},
        {juce::KeyPress::homeKey, "Home"},
        {juce::KeyPress::endKey, "End"},
        {juce::KeyPress::pageUpKey, "Page Up"},
        {juce::KeyPress::pageDownKey, "Page Down"},
        {juce::KeyPress::F1Key, "F1"},
        {juce::KeyPress::F2Key, "F2"},
        {juce::KeyPress::F3Key, "F3"},
        {juce::KeyPress::F4Key, "F4"},
        {juce::KeyPress::F5Key, "F5"},
        {juce::KeyPress::F6Key, "F6"},
        {juce::KeyPress::F7Key, "F7"},
        {juce::KeyPress::F8Key, "F8"},
        {juce::KeyPress::F9Key, "F9"},
        {juce::KeyPress::F10Key, "F10"},
        {juce::KeyPress::F11Key, "F11"},
        {juce::KeyPress::F12Key, "F12"},
    };
    for (const auto& entry : named)
        if (entry.code == keyCode)
            return entry.label;
    return {};
}

juce::String ShortcutManager::keyPressToDisplayString(const juce::KeyPress& key) {
    juce::String result;
    auto mods = key.getModifiers();

#if JUCE_MAC
    // Mac keyboards have no Alt key and print their modifiers as symbols, so every modifier is a glyph there
    // (the same symbols the shortcut bubbles use): Command, Control, Option, Shift.
    if (mods.isCommandDown())
        result += juce::String::fromUTF8("\xe2\x8c\x98 + ");
    if (mods.isCtrlDown())
        result += juce::String::fromUTF8("\xe2\x8c\x83 + ");
    if (mods.isAltDown())
        result += juce::String::fromUTF8("\xe2\x8c\xa5 + ");
    if (mods.isShiftDown())
        result += juce::String::fromUTF8("\xe2\x87\xa7 + ");
#else
    if (mods.isCtrlDown())
        result += "Ctrl + ";
    if (mods.isAltDown())
        result += "Alt + ";
    if (mods.isShiftDown())
        result += "Shift + ";
#endif

    auto keyCode = key.getKeyCode();
    if (keyCode >= 'a' && keyCode <= 'z')
        result += juce::String::charToString(static_cast<juce::juce_wchar>(keyCode - 32));
    else if (keyCode >= 'A' && keyCode <= 'Z')
        result += juce::String::charToString(static_cast<juce::juce_wchar>(keyCode));
    else if (keyCode == ',')
        result += ",";
    else if (keyCode == '.')
        result += ".";
    else if (keyCode == '/')
        result += "/";
    else if (keyCode == ';')
        result += ";";
    else if (keyCode == '\'')
        result += "'";
    else if (keyCode == '[')
        result += "[";
    else if (keyCode == ']')
        result += "]";
    else if (keyCode == '-')
        result += "-";
    else if (keyCode == '=')
        result += "=";
    else if (keyCode == juce::KeyPress::spaceKey)
        result += "Space";
    // The extended keys, which are NOT characters: JUCE encodes them above 0x10000
    // (extendedKeyModifier), so charToString would render a stray glyph rather than a name. The
    // arrows earn their place here because six piano-roll actions and both grid-cycle commands
    // bind to them, and the Settings tab's search matches against this very string.
    else if (keyCode == juce::KeyPress::leftKey)
        result += "Left";
    else if (keyCode == juce::KeyPress::rightKey)
        result += "Right";
    else if (keyCode == juce::KeyPress::upKey)
        result += "Up";
    else if (keyCode == juce::KeyPress::downKey)
        result += "Down";
    else if (const auto label = namedKeyLabel(keyCode); label.isNotEmpty())
        result += label;
    else
        result += juce::String::charToString(static_cast<juce::juce_wchar>(keyCode));

    return result;
}

juce::String ShortcutManager::keyPressToSearchText(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    juce::String words = keyPressToDisplayString(key);
    // The modifier names, spelled out, so a glyph-printed binding is still found by typing its name.
#if JUCE_MAC
    if (mods.isCommandDown())
        words += " Cmd Command";
    if (mods.isCtrlDown())
        words += " Ctrl Control";
    if (mods.isAltDown())
        words += " Alt Option Opt";
#else
    if (mods.isCtrlDown())
        words += " Ctrl Control";
    if (mods.isAltDown())
        words += " Alt";
#endif
    if (mods.isShiftDown())
        words += " Shift";
    return words;
}

/** The category `actionId` belongs to. An id this build has never heard of answers General,
 *  which is the conservative choice: General is the widest conflict scope, so an unknown id can
 *  never quietly duplicate a real app-wide binding. */
ShortcutCategory ShortcutManager::getCategory(const juce::String& actionId) {
    for (const auto& entry : getActionTable())
        if (actionId == entry.id)
            return entry.category;
    return ShortcutCategory::General;
}

juce::String ShortcutManager::getCategoryName(ShortcutCategory category) {
    switch (category) {
    case ShortcutCategory::Graph:
        return "Graph Editor";
    case ShortcutCategory::Timeline:
        return "Timeline";
    case ShortcutCategory::PianoRoll:
        return "Piano Roll";
    case ShortcutCategory::DrumMachine:
        return "Drum Machine";
    case ShortcutCategory::Mixer:
        return "Mixer";
    case ShortcutCategory::LayoutEditor:
        return "Layout Editor";
    case ShortcutCategory::EQ:
        return "EQ";
    case ShortcutCategory::TrackHeader:
        return "Track Header";
    case ShortcutCategory::SamplerMap:
        return "Sampler Map";
    case ShortcutCategory::AIChat:
        return "AI Panel";
    case ShortcutCategory::ShapeEditor:
        return "Shape Editor";
    case ShortcutCategory::General:
        break;
    }
    return "General";
}

/** Sections are drawn in this order, and getActionIds() is grouped the same way — see
 *  getActionTable(). */
const std::vector<ShortcutCategory>& ShortcutManager::getCategoryOrder() {
    static const std::vector<ShortcutCategory> order{
        ShortcutCategory::General,      ShortcutCategory::Graph,       ShortcutCategory::Timeline,
        ShortcutCategory::PianoRoll,    ShortcutCategory::DrumMachine, ShortcutCategory::Mixer,
        ShortcutCategory::LayoutEditor, ShortcutCategory::EQ,          ShortcutCategory::TrackHeader,
        ShortcutCategory::SamplerMap,   ShortcutCategory::AIChat,      ShortcutCategory::ShapeEditor};
    return order;
}

/** The ids in `category`, in getActionIds() order (stable — it is the table's order). */
juce::StringArray ShortcutManager::getActionIdsInCategory(ShortcutCategory category) {
    juce::StringArray ids;
    for (const auto& entry : getActionTable())
        if (entry.category == category)
            ids.add(entry.id);
    return ids;
}

juce::KeyPress ShortcutManager::parseKeyPress(const juce::String& encoded) {
    auto parts = juce::StringArray::fromTokens(encoded, ":", "");
    if (parts.size() == 2)
        return juce::KeyPress(parts[0].getIntValue(), juce::ModifierKeys(parts[1].getIntValue()), 0);
    return {};
}

juce::String ShortcutManager::encodeKeyPress(const juce::KeyPress& key) {
    return juce::String(key.getKeyCode()) + ":" + juce::String(key.getModifiers().getRawFlags());
}

/** BINDING-vs-BINDING equality, for conflict detection only — case-insensitive on the key code
 *  and EXACT on the modifiers. Deliberately NOT keyPressMatches: that function's shifted-symbol
 *  normalization exists to rescue a real KEYSTROKE from the macOS peer (see its comment), and
 *  applying it here would merge two different STORED chords — a user who deliberately put one
 *  action on Cmd+Shift+'=' and another on Cmd+Shift+'+' would be told they collide, and the
 *  Settings tab's auto-swap would then quietly steal one of them. An invalid binding (an action
 *  the user cleared) collides with nothing. */
bool ShortcutManager::bindingsCollide(const juce::KeyPress& binding, const juce::KeyPress& key) {
    return binding.isValid() && foldKeyCodeCase(binding.getKeyCode()) == foldKeyCodeCase(key.getKeyCode()) &&
           binding.getModifiers() == key.getModifiers();
}

/** `keyCode` lower-cased when it is a character; an extended key (arrows, F-keys: above 0xFFFF on Windows) comes
 *  back unchanged. towlower takes a 16-bit wint_t on Windows, so F2 (0x10071) would fold to 'q' (0x71). */
int ShortcutManager::foldKeyCodeCase(int keyCode) {
    return keyCode >= 0 && keyCode <= 0xFFFF ? static_cast<int>(towlower(static_cast<wint_t>(keyCode))) : keyCode;
}

/** The US-ANSI unshifted character on the same physical key as `keyCode`: the digit row, plus
 *  the two punctuation keys the zoom pair uses. Anything else — every letter included, since the
 *  macOS peer already upper-cases those and key-code comparison is case-insensitive — comes back
 *  unchanged, and so do the extended keys (arrows and friends live above 0x10000).
 *
 *  keyPressMatches folds BOTH of its arguments through this, which is what makes the
 *  normalization bidirectional: a binding stored WITH the shifted character still matches a
 *  press that arrives as the base character. That direction is not hypothetical — the Settings
 *  tab records the juce::KeyPress it is handed, so every chord a user rebound on macOS while
 *  this bug was live was persisted as the shifted glyph. */
int ShortcutManager::usLayoutUnshiftedBase(int keyCode) {
    switch (keyCode) {
    case '!':
        return '1';
    case '@':
        return '2';
    case '#':
        return '3';
    case '$':
        return '4';
    case '%':
        return '5';
    case '^':
        return '6';
    case '&':
        return '7';
    case '*':
        return '8';
    case '(':
        return '9';
    case ')':
        return '0';
    case '+':
        return '=';
    case '_':
        return '-';
    default:
        return keyCode;
    }
}

/** Display text for `actionId`'s CURRENT binding — the shared helper every tooltip that names a
 *  rebindable key routes through, so a rebind can never leave a tooltip showing a stale key.
 *
 *  - `manager` non-null: uses its LIVE binding. An unset/cleared binding is a real state (the user
 *    deliberately removed the key) and returns an EMPTY string — a tooltip must not claim a key
 *    that does nothing.
 *  - `manager` null: uses `fallback` — the same "no manager installed -> the component's own
 *    hardcoded default" contract every surface's keyPressed()/matchesAction() already follows.
 *
 *  Formatting reuses ShortcutManager::keyPressToDisplayString (the "Ctrl + X" / "Shift + X" family
 *  this app's tooltips already show everywhere via synth::ui::formatShortcutHint) with ONE
 *  deliberate change: a BARE, unmodified letter renders lowercase ("q", "f", "l", "p") rather than
 *  upper — every one of this app's single-letter DAW-convention keys (Q/L/P/F, the tool digits) is
 *  conventionally shown lowercase, and keyPressToDisplayString's upper-casing exists for the
 *  modifier-chord case, not the bare-letter one. Anything carrying a modifier, or a non-letter key
 *  (an arrow, a digit, space…), is returned exactly as keyPressToDisplayString spells it. */
juce::String shortcutHintFor(const ShortcutManager* manager, const juce::String& actionId,
                             const juce::KeyPress& fallback) {
    const juce::KeyPress key = manager != nullptr ? manager->getBinding(actionId) : fallback;
    if (!key.isValid())
        return {};

    const auto display = ShortcutManager::keyPressToDisplayString(key);
    const auto code = key.getKeyCode();
    const bool bareLetter =
        key.getModifiers() == juce::ModifierKeys() && ((code >= 'a' && code <= 'z') || (code >= 'A' && code <= 'Z'));
    return bareLetter ? display.toLowerCase() : display;
}

/** Bare display name for the platform's primary modifier key ("Cmd" on macOS, "Ctrl" everywhere
 *  else) — the same #if JUCE_MAC ShortcutManager::keyPressToDisplayString uses above, pulled out
 *  for copy that names the modifier on its own rather than as part of a rebindable KeyPress (e.g.
 *  "hold Cmd while scrolling to zoom" — a mouse-wheel gesture, not an action in the shortcuts
 *  table, so shortcutHintFor doesn't apply). A hardcoded "Cmd" in a tooltip or label is wrong on
 *  every non-Mac build; route it through this instead. */
juce::String platformCommandKeyName() {
#if JUCE_MAC
    return "Cmd";
#else
    return "Ctrl";
#endif
}
