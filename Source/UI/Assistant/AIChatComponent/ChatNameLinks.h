#pragma once

// Names in Synthy's replies: a run of an answer's text that is exactly the name of a card, a track or a clip of the
// open project is a link to that part (hover lights it, a click selects it, a double click shows it, Cmd adds it to the
// selection). Matching is by the words alone, on this side only: nothing about it goes to the server. The app installs
// the hooks (MainComponentNameLinks.cpp); with none (the plugin, a test with no app) nothing links.
// docs/ai/chat-component.md#names-in-replies

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::namelinks {

/** What a link names: a part of the project, or a point the user drew a box for (`id` "1" to "9", `name` "Point 1"). */
enum class PartKind { card, track, clip, point };

/** One part of the open project by the name a reply may use for it. `id` is the app's own handle for it. */
struct PartRef {
    PartKind kind = PartKind::card;
    juce::String id;
    juce::String name;

    bool operator==(const PartRef& other) const { return kind == other.kind && id == other.id && name == other.name; }
};

/** The part a link to point `number` (1 to 9) names. */
inline PartRef pointRef(int number) { return {PartKind::point, juce::String(number), "Point " + juce::String(number)}; }

/** One run of a text that names a part, in characters of that text. */
struct Link {
    juce::Range<int> range;
    PartRef part;
};

/** The links in `text`: a run is one when it is exactly (case-sensitive, no letter or digit just before or after) the
 *  name of a part. Longest name first, no two overlapping; a name under two characters links nothing; a card wins over
 *  a track and a track over a clip of the same name; two different parts of one kind with one name link nothing. */
std::vector<Link> find(const juce::String& text, const std::vector<PartRef>& parts);

/** What the app does for a link; each is empty when nothing is wired. */
struct Hooks {
    std::function<std::vector<PartRef>()> parts;               ///< Every part of the open project.
    std::function<void(const PartRef&, bool on)> light;        ///< The part lights in the app (hover, keyboard focus).
    std::function<void(const PartRef&, bool additive)> select; ///< Selects it; the view moves only if it is off screen.
    std::function<void(const PartRef&)> reveal;                ///< Selects it alone, centres and zooms to it.
    std::function<std::vector<int>()> points;                  ///< The numbers of the points whose outlines are up.
};

/** The links to points in `text` (a digit 1 to 9 in `live`, or "Point 2", "box 3"), outside every run in `others`. A
 * digit with a letter, digit, hyphen, slash, colon or percent sign next to it, or a dot with a digit beyond it, links
 * nothing. */
std::vector<Link> findPoints(const juce::String& text, const std::vector<int>& live, const std::vector<Link>& others);

/** Installs the one set of hooks (empty functions remove them). Message thread only. */
void setHooks(Hooks hooks);
const Hooks& hooks();
/** The links of `text` against the hooked parts and points; none with no hooks. */
std::vector<Link> linksIn(const juce::String& text);

/** The part that is lit for a reason other than a name under the pointer (the pointer is in a point's outline); the
 *  overlays draw its links as hovered. */
void setAppLit(const std::optional<PartRef>& part);
const std::optional<PartRef>& appLit();
/** What listens for the app-lit part and the live points changing, to repaint the links. */
class Listener {
public:
    virtual ~Listener() = default;
    virtual void linksStateChanged() = 0;
};
void addListener(Listener* listener);
void removeListener(Listener* listener);
/** The points that can be linked changed: every overlay repaints (and so finds its links again). */
void pointsChanged();

/** What the test-mode probe `aiNameLinks` reads: the link texts of the last assistant message built and the link the
 *  keys are on now. */
struct Probe {
    juce::String links;
    juce::String focused;
};
Probe& probe();

/** How a link was used. */
enum class Use { select, add, reveal };

/** Runs `use` on `part` on the next message-loop turn: a click can rebuild the list that holds the link. */
void activate(juce::Component& owner, const PartRef& part, Use use);

/** "Reverb, card. Return selects it, Option-Return shows it." */
juce::String spokenFor(const PartRef& part);

/**
 * The links of one message's text and the pointer and keys on them. It belongs to a SelectableChatText, which calls
 * its handlers first and keeps its own behaviour (selecting words, replying to them) for whatever it does not take.
 */
class State {
public:
    explicit State(juce::TextEditor& owner);
    ~State();

    /** Turns links on for this text; they are recomputed from the hooks whenever the text is set or painted. */
    void enable();
    bool enabled() const noexcept { return enabled_; }
    /** Recomputes the links; `record` also tells the probe which links the newest message holds. */
    void refresh(bool record = false, bool relightNow = true);
    const std::vector<Link>& links() const noexcept { return links_; }
    int hovered() const noexcept { return hovered_; }
    int focused() const noexcept { return focused_; }
    int linkAt(juce::Point<int> p) const;

    /** A press on a link: true when the owner must not start a text selection with it. */
    bool mouseDown(const juce::MouseEvent& e);
    /** A drag after a press on a link: true until the drag has become a text selection, which the owner then goes on
     *  with as it always did (the press is replayed to its editor first). */
    bool mouseDrag(const juce::MouseEvent& e);
    /** A release after a press on a link: true when it was taken (a click, or a drag that never began a selection). */
    bool mouseUp(const juce::MouseEvent& e);
    void mouseMove(const juce::MouseEvent& e);
    void mouseExit();
    /** True between a press on a link and its release. */
    bool pressedOnLink() const noexcept { return pressed_ >= 0; }
    /** Left and Right step the link the keys are on, Return selects it (Cmd adds, Option shows it), Escape lets go;
     * true when taken. Nothing with words highlighted or with no links. */
    bool keyPressed(const juce::KeyPress& key, bool wordsHighlighted);
    void focusLost();
    /** Called whenever what is lit or focused changes, so the owner repaints its overlay. */
    std::function<void()> onChanged;

private:
    void relight();
    void moveFocus(int index);
    void clearFocus();

    juce::TextEditor& owner_;
    bool enabled_ = false;
    std::vector<Link> links_;
    int hovered_ = -1;
    int focused_ = -1;
    std::optional<PartRef> lit_;
    int pressed_ = -1;
    bool forwarded_ = false;
    std::unique_ptr<juce::MouseEvent> press_;
    juce::MouseCursor restoreCursor_;
    bool cursorSet_ = false;
};

/** Draws each link's run with an accent underline, stronger over a soft accent wash while hovered or holding the keys.
 *  It sits above the text view in its parent, covers it exactly, takes no mouse and asks for the links at every paint.
 */
class NameLinkOverlay
    : public juce::Component
    , private juce::ComponentListener
    , private Listener {
public:
    NameLinkOverlay(juce::TextEditor& text, State& state);
    ~NameLinkOverlay() override;
    void paint(juce::Graphics& g) override;

private:
    void componentMovedOrResized(juce::Component&, bool, bool) override;
    void linksStateChanged() override { repaint(); }
    void place();
    juce::Component::SafePointer<juce::Component> clip_;
    juce::TextEditor& text_;
    State& state_;
};

} // namespace synth::namelinks
