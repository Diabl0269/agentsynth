#pragma once

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

// The app-wide keyboard focus-region framework — Tab/Shift+Tab cycling (plus one transient stop, the action toast's
// button, ahead of the regions while it shows) and two direct-focus
// shortcuts, phase 1 (arrow-key navigation WITHIN the module library and the
// timeline track headers is built separately, on top of this). See docs/control/shortcuts.md and
// docs/architecture/app-wiring.md#app-wiring--who-owns-the-timeline-and-every-hook-that-keeps-it-in-step for the
// user-facing behaviour this implements.
//
// Deliberately a plain, ownable type rather than a Desktop-global singleton (Source/Plugin/CLAUDE.md
// forbids that shape for exactly this reason: a host process can run multiple plugin instances, and
// a future separate-window mixer/timeline would need its OWN registry rather than sharing one across
// every top-level window in the process). `MainComponent` owns the one instance that exists today, as
// a plain member (`focusRegions_`), and wires it to the getters/toggles it already has — this type
// itself knows nothing about MainComponent.
class ShortcutManager;

namespace synth::ui {

// One region MainComponent's Tab-cycle and direct-focus shortcuts can land keyboard focus in.
//
//  - `id`   — a short stable string ("library", "canvas", "timeline", "aiPanel", "modMatrix" today).
//             Never persisted, so it is free to add/rename.
//  - `root` — the component `grabKeyboardFocus()` is called on. Never null once registered.
//  - `isOpen` — null means "always open" (the graph canvas, which has no closed state); otherwise
//             called on demand, never cached, so it always reflects live panel-visibility state.
//  - `open` — how to open this region if `focusRegionById` is asked to focus it while closed. Null
//             for a region with no closed state (`isOpen` also null) or one no direct-focus shortcut
//             ever targets (Mod Matrix, Tab-cycling never opens a closed region,
//             see FocusRegionRegistry::cycleFocus, so leaving this null there is safe either way).
struct FocusRegion {
    juce::String id;
    juce::Component* root = nullptr;
    std::function<bool()> isOpen;
    std::function<void()> open;

    bool isCurrentlyOpen() const { return !isOpen || isOpen(); }
};

// One stop in the Tab cycle that is not a region: a transient surface that shows for a moment (the action toast) and is
// reached from wherever focus is. While `isLive` answers true, Tab or Shift+Tab from outside `root` calls `focus` with
// the component that held focus (so the stop can give it back when it goes), and Tab from inside `root` leaves it for
// the region after the one focus came from. Never part of the region list, so rebuilding the regions keeps it.
struct TransientStop {
    juce::Component* root = nullptr;
    std::function<bool()> isLive;
    std::function<void(juce::Component* from)> focus;
};

// Registration + the two cycle/direct-focus operations, all built on top of two small PURE
// functions (`regionContaining`, `nextOpenRegionId`) that never touch real OS keyboard focus — that
// split is what makes the region-choice LOGIC headlessly testable (see FocusRegionTests.cpp) even
// though a real `grabKeyboardFocus()` needs a native peer this test suite has never created (the
// same constraint FocusArbitrationTests.cpp's SurfaceResolverRealFocus documents).
class FocusRegionRegistry {
public:
    void addRegion(FocusRegion region) { regions_.push_back(std::move(region)); }
    // Test seam: told the id of every region focusRegionById moved focus to, since a headless window
    // cannot hold keyboard focus to read back.
    std::function<void(const juce::String&)> onRegionFocused;
    void clear() { regions_.clear(); }
    // The one transient stop (set once; clear() leaves it alone). A default-constructed stop switches it off.
    void setTransientStop(TransientStop stop) { stop_ = std::move(stop); }

    // Pure decision: whether Tab from `focused` enters the transient stop (it is live and `focused` is not already
    // inside it) rather than cycling the regions.
    bool shouldEnterTransientStop(const juce::Component* focused) const {
        if (stop_.root == nullptr || !stop_.isLive || !stop_.isLive())
            return false;
        return focused == nullptr || (focused != stop_.root && !stop_.root->isParentOf(focused));
    }
    const std::vector<FocusRegion>& getRegions() const { return regions_; }

    const FocusRegion* findById(const juce::String& id) const {
        for (const auto& r : regions_)
            if (r.id == id)
                return &r;
        return nullptr;
    }

    // The region `component` sits inside — its root IS `component`, or its root `isParentOf` it.
    // Pure component-TREE logic (juce::Component::isParentOf needs no native peer/real focus), so
    // this is exactly as testable with a real MainComponent tree as it is in production.
    //
    // Regions can NEST (Mod Matrix is a child component of the Graph Canvas), so more than one
    // region can match: prefer the most specific one (the one whose root is deepest / itself
    // contained by the other candidate's root), never just the first-registered match, or focus
    // inside the Mod Matrix would always be reported as "canvas".
    const FocusRegion* regionContaining(juce::Component* component) const {
        if (component == nullptr)
            return nullptr;
        const FocusRegion* best = nullptr;
        for (const auto& r : regions_) {
            if (r.root == nullptr || (r.root != component && !r.root->isParentOf(component)))
                continue;
            if (best == nullptr || best->root->isParentOf(r.root))
                best = &r;
        }
        return best;
    }

    std::vector<const FocusRegion*> openRegions() const {
        std::vector<const FocusRegion*> result;
        for (const auto& r : regions_)
            if (r.isCurrentlyOpen())
                result.push_back(&r);
        return result;
    }

    // Pure decision: given the id currently holding focus (empty/unknown counts as "no current
    // region"), the id of the next OPEN region Tab-cycling should land in. Closed regions are
    // skipped entirely — see docs/control/shortcuts.md — and the ends wrap. Every
    // region closed (never happens today; Canvas has no closed state) answers an empty string.
    juce::String nextOpenRegionId(const juce::String& currentId, bool forward) const {
        const auto open = openRegions();
        if (open.empty())
            return {};
        int idx = -1;
        for (size_t i = 0; i < open.size(); ++i) {
            if (open[i]->id == currentId) {
                idx = (int)i;
                break;
            }
        }
        const int count = (int)open.size();
        int next;
        if (idx < 0)
            next = forward ? 0 : count - 1;
        else
            next = forward ? (idx + 1) % count : (idx - 1 + count) % count;
        return open[(size_t)next]->id;
    }

    // Focuses `id`'s root, opening it first via `open` if it is currently closed — the direct-focus
    // shortcuts' contract (Cmd+Shift+T/L), deliberately different from cycleFocus below, which never
    // opens anything. Returns false only if `id` is unknown or its root is null (never happens once
    // MainComponent has registered every region, but keeps this safe to call speculatively).
    bool focusRegionById(const juce::String& id) {
        for (auto& r : regions_) {
            if (r.id != id)
                continue;
            if (r.root == nullptr)
                return false;
            if (!r.isCurrentlyOpen() && r.open)
                r.open();
            r.root->grabKeyboardFocus();
            if (onRegionFocused)
                onRegionFocused(r.id);
            return true;
        }
        return false;
    }

    // Production Tab/Shift+Tab entry point: cycleFocusFrom the REAL currently-focused component.
    bool cycleFocus(bool forward) { return cycleFocusFrom(juce::Component::getCurrentlyFocusedComponent(), forward); }

    // Tab/Shift+Tab from `focused`. A live transient stop is entered first from anywhere outside it; from inside it
    // the cycle goes on from the component focus came from (no current region when that is gone). Otherwise it finds
    // the OPEN region containing `focused`, moves to the next/prev OPEN region (wrapping) and grabs its keyboard
    // focus. Never opens a closed region -- only the PURE functions above decide WHICH region that is, so a test can
    // pin the decision without a real focus grab ever happening.
    bool cycleFocusFrom(juce::Component* focused, bool forward) {
        if (shouldEnterTransientStop(focused)) {
            enteredFrom_ = focused;
            if (stop_.focus)
                stop_.focus(focused);
            return true;
        }
        if (stop_.root != nullptr && focused != nullptr && (focused == stop_.root || stop_.root->isParentOf(focused)))
            focused = enteredFrom_.getComponent();
        const auto* current = regionContaining(focused);
        const auto currentId = current != nullptr ? current->id : juce::String();
        const auto nextId = nextOpenRegionId(currentId, forward);
        if (nextId.isEmpty())
            return false;
        return focusRegionById(nextId);
    }

private:
    std::vector<FocusRegion> regions_;
    TransientStop stop_;
    juce::Component::SafePointer<juce::Component> enteredFrom_;
};

// The theme's one "selected/focused" token (docs/layout/theming.md's `accent`), painted as a translucent
// outline (55% alpha, at the theme's normal border weight) around `comp`'s own bounds whenever it or
// a descendant holds keyboard focus (`hasKeyboardFocus(true)`) — the visual half of it, shared by
// every focus-region root's paint() rather than each one reinventing it. Softer than the "accent when
// focused" treatment AppLookAndFeel already applies to ComboBox/TextEditor outlines (solid, full
// alpha), deliberately: that reads fine around a small control but is too heavy around an entire
// panel. Event-driven, not a per-tick
// timer — but `Component::focusGained`/`focusLost`/`focusOfChildComponentChanged` are no-op virtuals
// by default, so nothing repaints a region root just because focus moved into or out of it. The
// repaint trigger lives in MainComponent, which is a `juce::FocusChangeListener` and repaints every
// registered region root on `globalFocusChanged` (see MainComponent::globalFocusChanged) — this
// function only decides WHAT to paint once a repaint happens, not when one happens.
// Tests: paintFocusRegionOutline paints as if its component held focus (a headless window cannot take focus).
inline bool& regionOutlinesShownForTest() {
    static bool shown = false;
    return shown;
}

// `amount` (0..1) scales the outline's opacity for a root that fades it (FocusRegionOutlineFade); 1 is the plain
// on-or-off outline every other root paints, and a root that fades passes its own amount and no focus test (the fade
// decides when it shows).
inline void paintFocusRegionOutline(juce::Component& comp, juce::Graphics& g, float amount = -1.0f) {
    if (amount < 0.0f) {
        if (!comp.hasKeyboardFocus(true) && !regionOutlinesShownForTest())
            return;
        amount = 1.0f;
    } else if (amount <= 0.0f) {
        return;
    }
    juce::Colour colour = juce::Colours::orange;
    float thickness = 1.0f;
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&comp.getLookAndFeel())) {
        colour = lf->getTheme().colors.accent;
        thickness = lf->getTheme().metrics.borderWidth; // the app's normal border weight (1px in
                                                        // every built-in theme), not an arbitrary one
    }
    // A hard-edged, fully-opaque rect around a whole panel reads as much heavier than the same
    // treatment on a small control (ComboBox/TextEditor), so this is deliberately softer than that
    // precedent: translucent, at the theme's normal border weight, inset by half so the stroke
    // doesn't clip against the component's own edge (mirrors AppLookAndFeel::drawTextEditorOutline's
    // 0.5px inset convention).
    g.setColour(colour.withAlpha(0.55f * amount));
    g.drawRect(comp.getLocalBounds().toFloat().reduced(thickness * 0.5f), thickness);
}

// Resolves a keypress to a Tab-cycle direction the same way MainComponent::keyPressed's
// command-table dispatch does (focusNextRegion/focusPrevRegion), but as a free function so a
// top-level window with no ApplicationCommandTarget of its own -- a DetachedPanelWindow -- can
// reach the same verdict without one. Returns true for forward (Tab)/false for backward
// (Shift+Tab)/nullopt if `key` isn't bound to either action right now (a user rebind is honoured
// automatically, same as the command table). Pure: never touches real focus, so it's exactly as
// testable as FocusRegionRegistry's own pure helpers above (see docs/mixer/panel.md).
std::optional<bool> resolveFocusCycleKeyPress(const juce::KeyPress& key, const ShortcutManager& shortcutManager);

/** resolveFocusCycleKeyPress for a widget that may have no manager (a headless embedding): with none, the default keys,
 *  Tab forward and Shift+Tab backward. For a widget that walks its own stops with the region cycle's keys. */
std::optional<bool> focusCycleDirection(const juce::KeyPress& key, const ShortcutManager* shortcutManager);

/** Whether a ring waiting for a panel slide may still be placed when the slide lands. Not if the dock closed again
 *  while it slid, nor if the keys moved on since the command ran (focus is neither where the command left it nor
 *  inside the panel, which takes focus itself once it shows): a late ring must not steal focus from a later scene. */
inline bool deferredRingStillWanted(bool sliding, bool dockVisible, const juce::Component* focused,
                                    const juce::Component* focusAtPress, const juce::Component& panel) {
    if (!sliding)
        return true;
    return dockVisible &&
           (focused == focusAtPress || (focused != nullptr && (focused == &panel || panel.isParentOf(focused))));
}

} // namespace synth::ui
