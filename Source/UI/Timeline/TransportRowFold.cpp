#include "UI/Timeline/TransportRowFold.h"

#include "UI/Layout/ControlMotion.h"

#include <numeric>

namespace synth::ui {

namespace {
constexpr int kMoreGap = 4;

int nextItemId() {
    static int id = 0;
    return ++id;
}
} // namespace

// Scaling instead of resizing: a squeezed control keeps its own layout, so nothing inside it re-flows or clips.
void placeInFoldSlot(juce::Component& component, juce::Rectangle<int> slot, int fullWidth, float presence) {
    constexpr float kGone = 0.02f; // a scale of zero is not a transform
    if (presence >= 1.0f) {
        component.setTransform({});
        component.setBounds(slot);
    } else if (presence <= kGone) {
        component.setTransform({});
        component.setBounds({});
    } else {
        const auto whole = slot.withSizeKeepingCentre(fullWidth, slot.getHeight());
        component.setBounds(whole);
        component.setTransform(control_motion::scaleAbout(whole, presence, control_motion::axisFor(whole)));
    }
}

TransportMoreButton::TransportMoreButton()
    : SpaceClaimingButton<ToolbarButton>("timelineTransportMore") {
    setTriggeredByPopupMenuClicks(true);
    setCaption({});
    setLook(ToolbarButtonLook::Neutral);
    setLayout(ToolbarButtonLayout::Inline);
    setComponentID("timelineTransportMore");
    setTitle("More transport controls");
    setTooltip("More transport controls");
    setMouseClickGrabsKeyboardFocus(false);
}

// Three dots, the usual sign for "the rest is in here".
void TransportMoreButton::paintOwnGlyph(juce::Graphics& g, juce::Rectangle<float> cell, juce::Colour ink, bool) const {
    g.setColour(ink);
    const auto centre = cell.getCentre();
    for (int i = -1; i <= 1; ++i)
        g.fillEllipse(juce::Rectangle<float>(3.0f, 3.0f).withCentre(centre.translated(5.0f * (float)i, 0.0f)));
}

void TransportMoreButton::clicked() {
    if (!buildMenu)
        return;
    auto menu = buildMenu();
    if (showMenuHook) {
        showMenuHook(menu);
        return;
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
}

std::vector<bool> planTransportFold(const std::vector<int>& widths, int available, int moreWidth) {
    std::vector<bool> folded(widths.size(), false);
    int used = std::accumulate(widths.begin(), widths.end(), 0);
    if (used <= available)
        return folded;
    for (size_t i = 0; i < widths.size() && used > available - moreWidth; ++i) {
        folded[i] = true;
        used -= widths[i];
    }
    return folded;
}

void addFoldedAction(juce::PopupMenu& menu, const juce::String& name, std::function<void()> action, bool enabled,
                     bool ticked) {
    juce::PopupMenu::Item item(name);
    item.itemID = nextItemId();
    item.isEnabled = enabled;
    item.isTicked = ticked;
    item.action = std::move(action);
    menu.addItem(std::move(item));
}

TransportRowFold::TransportRowFold(juce::Component& host)
    : more_(std::make_unique<TransportMoreButton>()) {
    more_->buildMenu = [this] { return buildMenu(); };
    host.addChildComponent(*more_);
    moreFade_ = makeFade(*more_);
}

TransportRowFold::~TransportRowFold() = default;

std::unique_ptr<FadeVisibility> TransportRowFold::makeFade(juce::Component& component) {
    auto fade = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{&component});
    fade->onFrame = [this] {
        if (!updating_ && onFrame)
            onFrame();
    };
    return fade;
}

void TransportRowFold::add(Control control) {
    auto entry = std::make_unique<Entry>();
    entry->fade = makeFade(*control.component);
    entry->control = std::move(control);
    // A control that has finished leaving takes no room, so nothing finds it under what moved there.
    auto* component = entry->control.component;
    entry->fade->onHidden = [component] { component->setBounds({}); };
    entries_.push_back(std::move(entry));
}

// Under Reduce Motion nothing shrinks, so a leaving control could only fade on top of what takes its room: it goes at
// once, and only what arrives in room already made fades.
void TransportRowFold::show(juce::Component& component, FadeVisibility& fade, bool shown) {
    if (!shown && prefersReducedMotion())
        fade.snapTo(false);
    else
        fade.setShown(shown);
    if (!shown && !component.isVisible())
        component.setBounds({});
}

void TransportRowFold::update(int available) {
    std::vector<int> widths;
    for (const auto& entry : entries_)
        widths.push_back(entry->control.width());
    const auto folded = planTransportFold(widths, available, getMoreWidth());
    {
        const juce::ScopedValueSetter<bool> scope(updating_, true);
        for (size_t i = 0; i < entries_.size(); ++i) {
            entries_[i]->folded = folded[i];
            show(*entries_[i]->control.component, *entries_[i]->fade, !folded[i]);
        }
        show(*more_, *moreFade_, isAnyFolded());
    }
    shareLeavingRoom(available);
}

// What stays or arrives has its room first; what is leaving shrinks into what is left, so the two never overlap even
// while the bar itself is still narrowing (a side panel sliding in).
void TransportRowFold::shareLeavingRoom(int available) {
    const bool anyFolded = isAnyFolded();
    float staying = 0.0f;
    float leaving = 0.0f;
    for (const auto& entry : entries_)
        (entry->folded ? leaving : staying) += (float)entry->control.width() * entry->fade->progress();
    (anyFolded ? staying : leaving) += (float)getMoreWidth() * moreFade_->progress();
    leavingShare_ = leaving > 0.0f ? juce::jlimit(0.0f, 1.0f, ((float)available - staying) / leaving) : 1.0f;
}

float TransportRowFold::getPresence(const juce::Component& component) const {
    for (const auto& entry : entries_) {
        if (entry->control.component != &component)
            continue;
        if (prefersReducedMotion())
            return entry->folded ? 0.0f : 1.0f;
        return entry->fade->progress() * (entry->folded ? leavingShare_ : 1.0f);
    }
    return 1.0f;
}

float TransportRowFold::getMorePresence() const {
    if (prefersReducedMotion())
        return isAnyFolded() ? 1.0f : 0.0f;
    return moreFade_->progress() * (isAnyFolded() ? 1.0f : leavingShare_);
}

bool TransportRowFold::isFolded(const juce::Component& component) const {
    for (const auto& entry : entries_)
        if (entry->control.component == &component)
            return entry->folded;
    return false;
}

bool TransportRowFold::isAnyFolded() const {
    for (const auto& entry : entries_)
        if (entry->folded)
            return true;
    return false;
}

int TransportRowFold::getMoreWidth() const {
    return (int)neutralChipSpec(ToolbarButtonLayout::Inline).iconCell + kMoreGap;
}

juce::PopupMenu TransportRowFold::buildMenu() const {
    juce::PopupMenu menu;
    for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry)
        if ((*entry)->folded)
            (*entry)->control.addToMenu(menu);
    return menu;
}

} // namespace synth::ui
