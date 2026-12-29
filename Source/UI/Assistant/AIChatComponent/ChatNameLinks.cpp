#include "ChatNameLinks.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Theme/Theme.h"
#include <algorithm>
#include <map>

namespace synth::namelinks {

// Concern: which runs of a reply's text name a part of the project, the one set of hooks the app installs, and the
// pointer and keys on those runs. The text view (SelectableChatText.h) hands its mouse and keys to State first.

namespace {
constexpr float kWash = 0.16f;
constexpr float kUnderlineAtRest = 0.8f;

Hooks& hooksRef() {
    static Hooks instance;
    return instance;
}

bool wordChar(juce::juce_wchar c) { return juce::CharacterFunctions::isLetterOrDigit(c); }

int priority(PartKind kind) { return kind == PartKind::card ? 0 : (kind == PartKind::track ? 1 : 2); }

juce::String kindWord(PartKind kind) {
    switch (kind) {
    case PartKind::card:
        return "card";
    case PartKind::track:
        return "track";
    case PartKind::clip:
        return "clip";
    case PartKind::point:
        return "point";
    }
    return {};
}

std::optional<PartRef>& appLitRef() {
    static std::optional<PartRef> instance;
    return instance;
}

std::vector<Listener*>& listeners() {
    static std::vector<Listener*> instance;
    return instance;
}

void broadcast() {
    const auto all = listeners(); // a listener may leave while it repaints
    for (auto* listener : all)
        if (std::find(listeners().begin(), listeners().end(), listener) != listeners().end())
            listener->linksStateChanged();
}

bool sameLink(const Link& a, const Link& b) { return a.range == b.range && a.part == b.part; }
} // namespace

std::vector<Link> find(const juce::String& text, const std::vector<PartRef>& parts) {
    // One part per name: the best kind that has it, and nothing when two different parts of that kind share it.
    struct Pick {
        int best = 3;
        int count = 0;
        PartRef part;
    };
    std::map<juce::String, Pick> byName;
    for (const auto& part : parts) {
        if (part.name.length() < 2)
            continue;
        auto& pick = byName[part.name];
        const int rank = priority(part.kind);
        if (rank < pick.best) {
            pick = {rank, 1, part};
        } else if (rank == pick.best && !(part.id == pick.part.id)) {
            ++pick.count;
        }
    }
    std::vector<const PartRef*> names;
    for (const auto& [name, pick] : byName)
        if (pick.count == 1)
            names.push_back(&pick.part);
    std::stable_sort(names.begin(), names.end(),
                     [](const PartRef* a, const PartRef* b) { return a->name.length() > b->name.length(); });

    std::vector<Link> links;
    std::vector<bool> used((size_t)text.length(), false);
    for (const auto* part : names) {
        const int length = part->name.length();
        for (int at = text.indexOf(0, part->name); at >= 0; at = text.indexOf(at + 1, part->name)) {
            const int end = at + length;
            if ((at > 0 && wordChar(text[at - 1])) || (end < text.length() && wordChar(text[end])))
                continue;
            if (std::any_of(used.begin() + at, used.begin() + end, [](bool u) { return u; }))
                continue;
            std::fill(used.begin() + at, used.begin() + end, true);
            links.push_back({{at, end}, *part});
        }
    }
    std::sort(links.begin(), links.end(),
              [](const Link& a, const Link& b) { return a.range.getStart() < b.range.getStart(); });
    return links;
}

void setHooks(Hooks hooks) { hooksRef() = std::move(hooks); }
const Hooks& hooks() { return hooksRef(); }

std::vector<Link> linksIn(const juce::String& text) {
    const auto& h = hooks();
    if ((!h.parts && !h.points) || text.isEmpty())
        return {};
    auto links = h.parts ? find(text, h.parts()) : std::vector<Link>{};
    if (h.points)
        for (auto& link : findPoints(text, h.points(), links))
            links.push_back(std::move(link));
    std::sort(links.begin(), links.end(),
              [](const Link& a, const Link& b) { return a.range.getStart() < b.range.getStart(); });
    return links;
}

void setAppLit(const std::optional<PartRef>& part) {
    if (part == appLitRef())
        return;
    appLitRef() = part;
    broadcast();
}

const std::optional<PartRef>& appLit() { return appLitRef(); }

void addListener(Listener* listener) { listeners().push_back(listener); }

void removeListener(Listener* listener) {
    listeners().erase(std::remove(listeners().begin(), listeners().end(), listener), listeners().end());
}

void pointsChanged() { broadcast(); }

Probe& probe() {
    static Probe instance;
    return instance;
}

juce::String spokenFor(const PartRef& part) {
    if (part.kind == PartKind::point)
        return part.name + ". Return selects what it points at.";
    return part.name + ", " + kindWord(part.kind) + ". Return selects it, Option-Return shows it.";
}

void activate(juce::Component& owner, const PartRef& part, Use use) {
    // A click can rebuild the list that holds the link, so the work runs a turn later, as the "On top of" link's does.
    juce::Component::SafePointer<juce::Component> safe(&owner);
    juce::MessageManager::callAsync([safe, part, use] {
        if (safe == nullptr)
            return;
        const auto& h = hooks();
        if (use == Use::reveal) {
            if (h.reveal)
                h.reveal(part);
        } else if (h.select) {
            h.select(part, use == Use::add);
        }
    });
}

State::State(juce::TextEditor& owner)
    : owner_(owner) {}

State::~State() {
    if (lit_ && hooks().light)
        hooks().light(*lit_, false);
}

void State::enable() {
    enabled_ = true;
    refresh(true);
}

void State::refresh(bool record, bool relightNow) {
    if (!enabled_)
        return;
    auto next = linksIn(owner_.getText());
    const bool same =
        next.size() == links_.size() && std::equal(next.begin(), next.end(), links_.begin(),
                                                   [](const Link& a, const Link& b) { return sameLink(a, b); });
    if (!same) {
        const auto remap = [&](int index) {
            if (index < 0 || index >= (int)links_.size())
                return -1;
            for (size_t i = 0; i < next.size(); ++i)
                if (sameLink(next[i], links_[(size_t)index]))
                    return (int)i;
            return -1;
        };
        hovered_ = remap(hovered_);
        focused_ = remap(focused_);
        pressed_ = remap(pressed_);
        links_ = std::move(next);
        if (relightNow)
            relight();
        if (onChanged)
            onChanged();
    }
    if (record) {
        juce::StringArray texts;
        for (const auto& link : links_)
            texts.add(owner_.getText().substring(link.range.getStart(), link.range.getEnd()));
        probe().links = texts.joinIntoString(" | ");
    }
}

int State::linkAt(juce::Point<int> p) const {
    for (size_t i = 0; i < links_.size(); ++i)
        if (owner_.getTextBounds(links_[i].range).containsPoint(p))
            return (int)i;
    return -1;
}

void State::relight() {
    const int want = hovered_ >= 0 ? hovered_ : focused_;
    std::optional<PartRef> part;
    if (want >= 0 && want < (int)links_.size())
        part = links_[(size_t)want].part;
    if (part != lit_) {
        const auto& h = hooks();
        if (lit_ && h.light)
            h.light(*lit_, false);
        lit_ = part;
        if (lit_ && h.light)
            h.light(*lit_, true);
    }
    if (onChanged)
        onChanged();
}

bool State::mouseDown(const juce::MouseEvent& e) {
    pressed_ = -1;
    forwarded_ = false;
    if (!enabled_)
        return false;
    refresh();
    const int index = linkAt(e.getPosition());
    if (index != focused_)
        moveFocus(index); // Return acts on the link last pressed, never on the one the arrows left
    if (index < 0 || e.mods.isPopupMenu())
        return false;
    pressed_ = index;
    press_ = std::make_unique<juce::MouseEvent>(e);
    owner_.setHighlightedRegion({});
    return true;
}

bool State::mouseDrag(const juce::MouseEvent& e) {
    if (pressed_ < 0 || forwarded_)
        return false;
    if (!e.mouseWasDraggedSinceMouseDown())
        return true;
    // The drag is a selection that began on a link: the editor sees the press it was not given.
    forwarded_ = true;
    owner_.juce::TextEditor::mouseDown(*press_);
    return false;
}

bool State::mouseUp(const juce::MouseEvent& e) {
    const int index = pressed_;
    const bool forwarded = forwarded_;
    pressed_ = -1;
    forwarded_ = false;
    press_.reset();
    if (index < 0 || forwarded)
        return false;
    if (!e.mouseWasDraggedSinceMouseDown() && index < (int)links_.size() && linkAt(e.getPosition()) == index) {
        const auto use = e.getNumberOfClicks() > 1 ? Use::reveal : (e.mods.isCommandDown() ? Use::add : Use::select);
        activate(owner_, links_[(size_t)index].part, use);
    }
    return true;
}

void State::mouseMove(const juce::MouseEvent& e) {
    if (!enabled_ || links_.empty())
        return;
    const int index = linkAt(e.getPosition());
    if (index == hovered_)
        return;
    hovered_ = index;
    if (index >= 0 && !cursorSet_) {
        restoreCursor_ = owner_.getMouseCursor();
        cursorSet_ = true;
    }
    if (cursorSet_)
        owner_.setMouseCursor(index >= 0 ? juce::MouseCursor(juce::MouseCursor::PointingHandCursor) : restoreCursor_);
    if (index < 0)
        cursorSet_ = false;
    relight();
}

void State::mouseExit() {
    if (hovered_ < 0)
        return;
    hovered_ = -1;
    if (cursorSet_) {
        owner_.setMouseCursor(restoreCursor_);
        cursorSet_ = false;
    }
    relight();
}

void State::moveFocus(int index) {
    focused_ = index;
    probe().focused = index >= 0 ? links_[(size_t)index].part.name : juce::String();
    relight();
    if (index >= 0)
        juce::AccessibilityHandler::postAnnouncement(spokenFor(links_[(size_t)index].part),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void State::clearFocus() {
    if (focused_ >= 0)
        moveFocus(-1);
}

void State::focusLost() { clearFocus(); }

bool State::keyPressed(const juce::KeyPress& key, bool wordsHighlighted) {
    if (!enabled_ || wordsHighlighted)
        return false;
    refresh();
    if (links_.empty())
        return false;
    const auto mods = key.getModifiers();
    const int count = (int)links_.size();
    if (!mods.isAnyModifierKeyDown() &&
        (key.isKeyCode(juce::KeyPress::rightKey) || key.isKeyCode(juce::KeyPress::leftKey))) {
        const bool right = key.isKeyCode(juce::KeyPress::rightKey);
        const int next =
            focused_ < 0 ? (right ? 0 : count - 1) : juce::jlimit(0, count - 1, focused_ + (right ? 1 : -1));
        if (next != focused_)
            moveFocus(next);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey) && focused_ >= 0) {
        activate(owner_, links_[(size_t)focused_].part,
                 mods.isAltDown() ? Use::reveal : (mods.isCommandDown() ? Use::add : Use::select));
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::escapeKey) && focused_ >= 0) {
        clearFocus();
        return true;
    }
    return false;
}

NameLinkOverlay::NameLinkOverlay(juce::TextEditor& text, State& state)
    : clip_(text.getParentComponent())
    , text_(text)
    , state_(state) {
    setInterceptsMouseClicks(false, false);
    addListener(this);
    setComponentID("chatNameLinks");
    // Beside the clip that holds the text, never inside it: the clip's children are the text view alone.
    if (clip_ != nullptr) {
        if (auto* host = clip_->getParentComponent() != nullptr ? clip_->getParentComponent() : clip_.getComponent())
            host->addAndMakeVisible(*this);
        clip_->addComponentListener(this);
    }
    text_.addComponentListener(this);
    place();
}

NameLinkOverlay::~NameLinkOverlay() {
    removeListener(this);
    text_.removeComponentListener(this);
    if (clip_ != nullptr)
        clip_->removeComponentListener(this);
}

void NameLinkOverlay::componentMovedOrResized(juce::Component&, bool, bool) { place(); }

void NameLinkOverlay::place() {
    if (clip_ == nullptr)
        return;
    setBounds(clip_->getParentComponent() != nullptr ? clip_->getBounds() : text_.getBounds());
}

void NameLinkOverlay::paint(juce::Graphics& g) {
    state_.refresh(false, false);
    if (clip_ != nullptr && clip_->getParentComponent() != nullptr)
        g.setOrigin(text_.getPosition()); // the text view's own place inside the clip
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    const bool keys = text_.hasKeyboardFocus(false) && synth::ui::focusMarksShown();
    const auto& links = state_.links();
    for (int i = 0; i < (int)links.size(); ++i) {
        const bool focused = keys && i == state_.focused();
        const bool hot = i == state_.hovered() || focused || (appLit() && *appLit() == links[(size_t)i].part);
        const auto rects = text_.getTextBounds(links[(size_t)i].range);
        for (const auto& r : rects) {
            const auto box = r.toFloat();
            if (hot) {
                g.setColour(accent.withAlpha(kWash));
                g.fillRoundedRectangle(box, 2.0f);
            }
            g.setColour(accent.withAlpha(hot ? 1.0f : kUnderlineAtRest));
            g.fillRect(box.getX(), box.getBottom() - (hot ? 2.0f : 1.0f), box.getWidth(), hot ? 2.0f : 1.0f);
        }
        if (focused && !rects.isEmpty())
            synth::ui::paintFocusRingAlways(g, rects.getBounds().toFloat().expanded(1.0f), *this, 3.0f);
    }
}

} // namespace synth::namelinks
