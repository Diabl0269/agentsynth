#pragma once

// PointOverlay: Point mode's surface over the main window's work area (everything but the AI panel). While the mode is
// on it draws the accent frame and the hint tab, takes a press-drag as a dashed box (or a click as a point) and steps a
// candidate through the parts with the keys. The numbered outlines of the points stay after the mode is left, for as
// long as their chips or the answer to them live. It decides nothing about the project: the app answers what a box
// means through the callbacks. docs/ai/chat-component.md#point

#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

class PointOutline;

class PointOverlay
    : public juce::Component
    , private juce::ComponentListener
    , private juce::Timer {
public:
    /** What a pick came to. */
    enum class PickResult { added, nothing, full };

    /** A part the keys can point at: its name, its kind in words, and where it is in the overlay's parent. */
    struct Candidate {
        juce::String name;
        juce::String kind;
        juce::Rectangle<int> area;
        int index = 0;
    };

    /** What the app answers; each is empty when nothing is wired. */
    struct Callbacks {
        std::function<juce::Rectangle<int>()> workArea; ///< The parent's area the overlay covers.
        std::function<PickResult(juce::Rectangle<int>, std::optional<juce::Point<int>>)> pick; ///< A box, or a click.
        std::function<std::vector<Candidate>(juce::Component*)> candidates; ///< On-screen parts, the key holder first.
        std::function<PickResult(const Candidate&)> pickCandidate;          ///< Return on a candidate.
        std::function<void(const Candidate*)> candidateLit;                 ///< The candidate to light, null for none.
        std::function<juce::Rectangle<int>(int)> outlineArea;               ///< Where point N is now; empty off screen.
        std::function<void(int)> outlineHover;                              ///< The point the pointer is in, 0 none.
        std::function<void(bool)> activeChanged;                            ///< Point mode started or was left.
    };

    PointOverlay(juce::Component& host, Callbacks callbacks);
    ~PointOverlay() override;

    /** Starts Point mode: the frame and hint fade in and the keys come here (what held them is given back on leaving).
     */
    void start();
    /** Leaves Point mode; the outlines stay. */
    void leave();
    /** The Point key: starts the mode, or leaves it. */
    void toggle();
    bool isActive() const noexcept { return active_; }
    /** Follows `other` (the AI panel): the overlay covers what it leaves free of the host. */
    void watch(juce::Component& other);
    /** Covers the work area again (the host or a watched panel moved). */
    void place();

    /** Shows the outline of point `number` around `area` (the host's coordinates), a live one (its chip is in the
     * field). */
    void addOutline(int number, juce::Rectangle<int> area);
    /** Fades the outline of point `number` away. */
    void removeOutline(int number);
    /** The outlines of the points just sent stay, but no longer belong to the field. */
    void markSent();
    /** Fades away every outline of sent points (the next message carried none, or a new point began). */
    void clearSent();
    /** Fades away every outline. */
    void clearOutlines();
    int outlineCount() const;
    int sentOutlineCount() const;
    /** The point whose outline holds the pointer, 0 none. */
    int hoveredOutline() const noexcept { return hovered_; }
    /** How far the badge of point `number` has grown, 0.8 to 1; 0 when there is no such outline. */
    float badgeScale(int number) const;

    /** The deepest component under `inHost` (the host's coordinates) that is not the overlay or one of its outlines:
     * what a press there would have reached. Null when there is none. */
    juce::Component* componentBeneath(juce::Point<int> inHost);

    /** What the host's mouse events reach to note the pointer over an outline (tests send it events). */
    juce::MouseListener& hostListener();

    /** The text on the hint tab now. */
    const juce::String& hint() const noexcept { return hint_; }
    /** The candidate the keys are on, empty when none. */
    juce::String candidateName() const;
    /** True while a drag draws its box. */
    bool isDragging() const noexcept { return dragging_; }

    bool hitTest(int x, int y) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusLost(FocusChangeType) override;

private:
    class ModeLayer;
    class HostWatch;
    void componentMovedOrResized(juce::Component&, bool, bool) override { place(); }
    void componentVisibilityChanged(juce::Component&) override { place(); }
    void timerCallback() override;
    void say(const juce::String& text);
    void restHint();
    void step(int direction);
    void showCandidate(const Candidate* candidate);
    void finishPick(PickResult result);
    void hoverAt(juce::Point<int> inHost);
    void syncTimer();
    PointOutline* find(int number) const;
    void dropOutline(PointOutline& outline);

    juce::Component& host_;
    Callbacks callbacks_;
    std::unique_ptr<ModeLayer> layer_;
    std::unique_ptr<HostWatch> watch_;
    std::vector<std::unique_ptr<PointOutline>> outlines_;
    std::vector<juce::Component::SafePointer<juce::Component>> watched_;
    juce::Component::SafePointer<juce::Component> before_;
    bool active_ = false;
    bool dragging_ = false;
    juce::Point<int> down_;
    juce::Rectangle<int> box_;
    std::vector<Candidate> candidates_;
    int candidate_ = -1;
    int hovered_ = 0;
    juce::String hint_;
    int hintSerial_ = 0;
};

} // namespace synth::ui
