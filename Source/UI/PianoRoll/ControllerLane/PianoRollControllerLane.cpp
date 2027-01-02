#include "PianoRollControllerLane.h"
#include "Timeline/ControllerLanes.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Transport/TransportService.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/IconButton.h"
#include "UI/Layout/PanelResizeHandle.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LanePointEdits.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kVelocityItem = 1000; // menu id; a controller's id is its number + 1
constexpr int kAddItem = 1001;
constexpr int kRemoveItem = 1002;
constexpr int kSelectorMaxWidth = 56;
constexpr const char* kScratchNode = "controller";
constexpr const char* kScratchParam = "value";

// The gutter is narrow: the two common controllers go by name, the others by number (the tooltip says more).
juce::String shortTitle(int controller) {
    if (controller < 0)
        return "Vel";
    if (controller == synth::kModWheelController)
        return "Mod";
    if (controller == synth::kExpressionController)
        return "Exp";
    return "C" + juce::String(controller);
}

bool samePoints(const std::vector<synth::AutomationLane::Breakpoint>& a,
                const std::vector<synth::AutomationLane::Breakpoint>& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) {
               return std::abs(x.beat - y.beat) < 1e-9 && std::abs(x.value - y.value) < 1e-4 && x.curve == y.curve &&
                      std::abs(x.tension - y.tension) < 1e-4f;
           });
}
} // namespace

// The chip in the strip's gutter naming the lane on show; a click or Return opens the list. Painted like the roll's
// header chips, with a chevron for the list.
class PianoRollControllerLane::Selector : public juce::Button {
public:
    explicit Selector(PianoRollControllerLane& owner)
        : juce::Button("Lane under the notes")
        , owner_(owner) {
        setTitle("Lane under the notes");
        setComponentID("pianoRollLaneSelector");
        setWantsKeyboardFocus(true);
        setTriggeredByPopupMenuClicks(true);
        onClick = [this] {
            juce::Component::SafePointer<PianoRollControllerLane> safe(&owner_);
            owner_.buildMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int result) {
                if (safe != nullptr)
                    safe->applyMenuResult(result);
            });
        };
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (!isEnabled())
            return false;
        if ((key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey)) &&
            owner_.onRemoveRequested) {
            owner_.onRemoveRequested();
            return true;
        }
        if (!key.isKeyCode(juce::KeyPress::returnKey) || !onClick)
            return false;
        onClick();
        return true;
    }
    void paintButton(juce::Graphics& g, bool hovered, bool down) override {
        const auto& theme = synth::theme::themeOf(*this);
        synth::theme::ChipState state;
        state.hovered = hovered;
        state.down = down;
        state.raised = true;
        const auto fill = synth::theme::paintChip(g, getLocalBounds().toFloat(), theme, state);
        const auto text = fill.contrasting(0.9f);
        const auto area = getLocalBounds().toFloat();
        synth::theme::paintComboChevron(g, {area.getRight() - 9.0f, area.getCentreY()}, text);
        g.setColour(text);
        g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
        g.drawFittedText(getButtonText(), getLocalBounds().withTrimmedRight(13), juce::Justification::centred, 1, 0.7f);
        paintFocusRing(g, area, *this, theme.metrics.cornerRadiusSmall);
    }
    juce::String getTooltip() override {
        const int shown = owner_.shownController();
        return (shown < 0 ? juce::String("Velocity") : synth::controllerTitle(shown)) +
               ": choose what this lane draws (velocity or a MIDI controller). Delete removes the lane";
    }

private:
    PianoRollControllerLane& owner_;
};

PianoRollControllerLane::PianoRollControllerLane(TimelineViewState& view, const TimelineViewState& snapSource)
    : view_(view)
    , snapSource_(snapSource)
    , clipboard_(std::make_unique<LanePointClipboard>())
    , editor_(std::make_unique<AutomationLaneEditor>(view))
    , selector_(std::make_unique<Selector>(*this))
    , remove_(std::make_unique<IconButton>("Remove lane", synth::theme::Glyph::Close, IconButton::Style::Bare)) {
    setComponentID("pianoRollControllerLane");
    setInterceptsMouseClicks(false, true); // the velocity sticks under this keep their own clicks
    scratchTrack_ = scratch_.addTrack(synth::TrackKind::Automation, "Controller");
    rebuildScratchLane();
    scratch_.addListener(this);

    editor_->setTimelineDoc(&scratch_);
    editor_->setActiveLane(scratchLane_);
    editor_->setClipboard(clipboard_.get());
    editor_->setComponentID("pianoRollControllerCurve");
    editor_->setTooltip(editor_->getTooltip().replace("Automation:", "Controller curve:"));
    editor_->valueToText = [](double value) { return juce::String(juce::roundToInt(value)); };
    editor_->textToValue = [](const juce::String& text) -> std::optional<double> {
        const auto trimmed = text.trim();
        if (trimmed.isEmpty() || !trimmed.containsOnly("0123456789."))
            return std::nullopt;
        return trimmed.getDoubleValue();
    };
    editor_->laneLabel = [this] { return synth::controllerTitle(juce::jmax(0, controller_)); };
    editor_->onViewScrolledByDrag = [this] {
        if (onViewScrolled)
            onViewScrolled();
    };
    editor_->addMouseListener(this, false);
    addChildComponent(*editor_);
    addAndMakeVisible(*selector_);
    remove_->setWantsKeyboardFocus(true);
    remove_->onClick = [this] {
        if (onRemoveRequested)
            onRemoveRequested();
    };
    addAndMakeVisible(*remove_);
    addChildComponent(leaving_); // above the curve and the chip, while the lane just left fades out
    // Last, so the top edge stays draggable over the curve.
    handle_.onResize = [this](int desired) {
        if (onResize)
            onResize(desired);
    };
    handle_.onResizeCommitted = [this](int desired) {
        if (onResizeCommitted)
            onResizeCommitted(desired);
    };
    addAndMakeVisible(handle_);
    selector_->setButtonText(shortTitle(controller_));
    setPlace(0, 1);
}

// Ids and names by place, set again at every layout, so a lane that moved up after a removal answers to its new place
// (test mode finds the top lane as "pianoRollLaneSelector", the second as "pianoRollLaneSelector2").
void PianoRollControllerLane::setPlace(int index, int count) {
    index_ = index;
    count_ = count;
    const auto suffix = index == 0 ? juce::String() : juce::String(index + 1);
    setComponentID("pianoRollControllerLane" + suffix);
    selector_->setComponentID("pianoRollLaneSelector" + suffix);
    editor_->setComponentID("pianoRollControllerCurve" + suffix);
    remove_->setComponentID("pianoRollRemoveLane" + suffix);
    const auto lane =
        count > 1 ? "Lane " + juce::String(index + 1) + " under the notes" : juce::String("Lane under the notes");
    selector_->setTitle(lane);
    const auto shown = showsCurve() ? synth::controllerTitle(controller_) : juce::String("Velocity");
    remove_->setTitle("Remove the " + shown + " lane");
    remove_->setTooltip(
        count > 1 ? "Remove this lane (Delete on its chip)"
                  : "Hide the lanes under the notes (Delete on the chip); the Velocity chip shows them again");
}

PianoRollControllerLane::~PianoRollControllerLane() {
    cancelPendingUpdate();
    scratch_.removeListener(this);
    editor_->removeMouseListener(this);
}

juce::Button& PianoRollControllerLane::selector() noexcept { return *selector_; }
juce::Button& PianoRollControllerLane::removeButton() noexcept { return *remove_; }

// A lane of the shown controller's own, so an empty one rests its flat line at that controller's default.
void PianoRollControllerLane::rebuildScratchLane() {
    const juce::ScopedValueSetter<bool> guard(loading_, true);
    if (scratchLane_.isValid())
        scratch_.removeLane(scratchLane_);
    const auto rest = static_cast<float>(synth::controllerDefaultValue(juce::jmax(0, controller_)));
    scratchLane_ = scratch_.addLane(scratchTrack_, kScratchNode, kScratchParam, {0.0f, 127.0f, rest});
}

std::vector<synth::AutomationLane::Breakpoint> PianoRollControllerLane::clipPoints(const Context& context) const {
    std::vector<synth::AutomationLane::Breakpoint> out;
    const auto* clip = context.doc != nullptr ? context.doc->getClip(context.clip) : nullptr;
    const auto* lane = clip != nullptr ? synth::findCcLane(clip->ccLanes, controller_) : nullptr;
    if (lane != nullptr)
        for (const auto& p : lane->points)
            out.push_back({clip->startBeat + p.beat, p.value, p.tension, p.curve});
    return out;
}

void PianoRollControllerLane::loadFromClip(const Context& context) {
    const auto wanted = clipPoints(context);
    const auto* lane = scratch_.getLane(scratchLane_);
    if (lane == nullptr || samePoints(lane->points, wanted))
        return;
    std::vector<double> remove;
    for (const auto& p : lane->points)
        remove.push_back(p.beat);
    {
        const juce::ScopedValueSetter<bool> guard(loading_, true);
        scratch_.editBreakpoints(scratchLane_, remove, wanted);
    }
    editor_->laneDocChanged();
}

// One gesture in the curve is one change of the scratch lane, so one undo step on the clip. A point dragged past the
// clip's edge stops at it.
void PianoRollControllerLane::writeToClip() {
    if (!context_ || !showsCurve())
        return;
    const auto context = context_();
    const auto* clip = context.doc != nullptr ? context.doc->getClip(context.clip) : nullptr;
    const auto* lane = scratch_.getLane(scratchLane_);
    if (clip == nullptr || lane == nullptr)
        return;

    std::vector<synth::CcPoint> points;
    for (const auto& p : lane->points)
        points.push_back({juce::jlimit(0.0, clip->lengthBeats, p.beat - clip->startBeat), p.value, p.tension, p.curve});
    // Dragging the flat line of an empty lane sets its level: that is one point at the clip's start.
    const auto rest = static_cast<float>(synth::controllerDefaultValue(controller_));
    const bool levelled = points.empty() && lane->range.defaultValue != rest;
    if (levelled)
        points.push_back({0.0, lane->range.defaultValue});

    {
        const juce::ScopedValueSetter<bool> guard(writing_, true);
        auto mutate = [&] { context.doc->setClipControllerLane(context.clip, controller_, points); };
        if (context.undo != nullptr)
            context.undo->recordTimelineChange(*context.doc, mutate);
        else
            mutate();
    }
    if (levelled) {
        // The level now lives in the clip's point: the scratch lane rests again, then reloads that point.
        {
            const juce::ScopedValueSetter<bool> guard(loading_, true);
            scratch_.setLaneConstantValue(scratchLane_, rest);
        }
        triggerAsyncUpdate();
    }
    const auto* now = scratch_.getLane(scratchLane_);
    if (now != nullptr && !samePoints(now->points, clipPoints(context)))
        triggerAsyncUpdate(); // the clip holds something else (clamped): redraw once the gesture has unwound
}

void PianoRollControllerLane::timelineChanged(const synth::TimelineDoc&) {
    if (!loading_ && !writing_)
        writeToClip();
}

void PianoRollControllerLane::handleAsyncUpdate() { sync(); }

void PianoRollControllerLane::copySnapSettings() noexcept {
    view_.snap = snapSource_.snap;
    view_.snapEnabled = snapSource_.snapEnabled;
}

void PianoRollControllerLane::mouseEnter(const juce::MouseEvent&) { copySnapSettings(); }

void PianoRollControllerLane::sync() {
    if (!context_ || writing_)
        return;
    const auto context = context_();
    gutter_ = context.gutter;
    copySnapSettings();
    const bool visible = showsCurve() && context.doc != nullptr && context.doc->getClip(context.clip) != nullptr;
    editor_->setVisible(visible);
    editor_->setRestoreSource(context.undo);
    editor_->setTransport(context.transport);
    editor_->setEditTool(context.tool);
    resized();
    if (visible) {
        loadFromClip(context);
        editor_->repaint();
    }
    repaint();
}

void PianoRollControllerLane::showController(int controller) {
    if (controller != kVelocity && !synth::isClipController(controller))
        return;
    if (controller == controller_)
        return;
    cancelGesture();
    if (auto* strip = getParentComponent())
        leaving_.capture(*strip, getBounds()); // this lane's own band of the strip, sticks and all
    controller_ = controller;
    selector_->setButtonText(shortTitle(controller_));
    if (showsCurve()) {
        rebuildScratchLane();
        editor_->setActiveLane(scratchLane_);
        editor_->setTitle(synth::controllerTitle(controller_) + " curve");
    }
    setPlace(index_, count_);
    sync();
    if (onShownChanged)
        onShownChanged();
    leaving_.playAt(getLocalBounds()); // the lane just left fades out over the new one, so neither pops
}

std::vector<int> PianoRollControllerLane::offeredControllers() const {
    std::vector<int> out{synth::kModWheelController, synth::kExpressionController};
    if (context_) {
        const auto context = context_();
        if (const auto* clip = context.doc != nullptr ? context.doc->getClip(context.clip) : nullptr)
            for (const auto& lane : clip->ccLanes)
                if (std::find(out.begin(), out.end(), lane.controller) == out.end())
                    out.push_back(lane.controller);
    }
    if (showsCurve() && std::find(out.begin(), out.end(), controller_) == out.end())
        out.push_back(controller_);
    return out;
}

// Velocity, then the offered controllers, skipping whatever another lane shows (one lane per thing shown).
void PianoRollControllerLane::cycleLane() {
    std::vector<int> ring{kVelocity};
    for (const int c : offeredControllers())
        ring.push_back(c);
    std::vector<int> free;
    for (const int c : ring)
        if (c == controller_ || !laneShowing || laneShowing(c) < 0)
            free.push_back(c);
    const auto at = std::find(free.begin(), free.end(), controller_);
    if (at == free.end())
        return showController(free.front());
    showController(std::next(at) == free.end() ? free.front() : *std::next(at));
}

// An item another lane shows says which lane: picking it swaps the two lanes, so nothing is ever greyed out.
juce::PopupMenu PianoRollControllerLane::buildMenu() const {
    const auto label = [this](int c, const juce::String& name) {
        const int other = laneShowing && c != controller_ ? laneShowing(c) : -1;
        return other < 0 ? name : name + " (swap with lane " + juce::String(other + 1) + ")";
    };
    juce::PopupMenu menu;
    menu.addItem(kVelocityItem, label(kVelocity, "Velocity"), true, !showsCurve());
    menu.addSeparator();
    for (const int c : offeredControllers())
        menu.addItem(c + 1, label(c, synth::controllerTitle(c)), true, c == controller_);
    juce::PopupMenu other;
    for (int first = 0; first <= synth::kMaxClipController; first += 20) {
        const int last = juce::jmin(first + 19, synth::kMaxClipController);
        juce::PopupMenu range;
        for (int c = first; c <= last; ++c)
            range.addItem(c + 1, synth::controllerTitle(c), true, c == controller_);
        other.addSubMenu("CC " + juce::String(first) + " to " + juce::String(last), range);
    }
    menu.addSubMenu("Other controller", other);
    menu.addSeparator();
    menu.addItem(kAddItem, "Add lane", onAddRequested != nullptr);
    if (count_ > 1)
        synth::ui::addDestructiveItem(menu, kRemoveItem, "Remove this lane", onRemoveRequested != nullptr);
    else // the last lane is only hidden, nothing is deleted
        menu.addItem(kRemoveItem, "Hide the lanes", onRemoveRequested != nullptr);
    return menu;
}

void PianoRollControllerLane::applyMenuResult(int result) {
    if (result == kAddItem) {
        if (onAddRequested)
            onAddRequested();
        return;
    }
    if (result == kRemoveItem) {
        if (onRemoveRequested)
            onRemoveRequested();
        return;
    }
    const int picked = result == kVelocityItem ? kVelocity : result - 1;
    if (result <= 0)
        return;
    if (onPick)
        onPick(picked);
    else
        showController(picked);
}

bool PianoRollControllerLane::cancelGesture() {
    return showsCurve() && editor_->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
}

bool PianoRollControllerLane::keyPressed(const juce::KeyPress& key) {
    if (!showsCurve() || !editor_->hasKeyboardFocus(true))
        return false;
    const auto* shortcuts = context_ ? context_().shortcuts : nullptr;
    const auto is = [&](const char* action, int letter) {
        if (shortcuts == nullptr)
            return key == juce::KeyPress(letter, juce::ModifierKeys::commandModifier, 0);
        const auto binding = shortcuts->getBinding(action);
        return binding.isValid() && ShortcutManager::keyPressMatches(binding, key);
    };
    if (is("selectAllModules", 'a'))
        editor_->selectAllPoints();
    else if (is("copySelection", 'c'))
        editor_->copySelectedPoints();
    else if (is("cutSelection", 'x'))
        editor_->cutSelectedPoints();
    else if (is("pasteSelection", 'v'))
        editor_->pasteAtPlayhead();
    else if (is("duplicateSelection", 'd'))
        editor_->duplicateSelectedPoints();
    else
        return key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey) ||
               key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey);
    return true;
}

void PianoRollControllerLane::resized() {
    // Clear of the band the strip's focus ring owns.
    const int ring = static_cast<int>(std::ceil(synth::ui::focusRingInset(synth::theme::themeOf(*this))));
    const int left = juce::jmax(2, ring);
    selector_->setBounds(left, juce::jmax(PanelResizeHandle::kHeight + 2, ring),
                         juce::jlimit(0, kSelectorMaxWidth, gutter_ - left - 2), kSelectorHeight);
    // The remove button sits at the gutter's bottom-left, clear of the velocity scale's right-aligned numbers; the
    // stack's add button follows it on the last lane.
    remove_->setBounds(left, getHeight() - juce::jmax(3, ring) - kButtonSize, kButtonSize, kButtonSize);
    editor_->setBounds(getLocalBounds().withTrimmedLeft(gutter_));
    handle_.setBounds(0, 0, getWidth(), PanelResizeHandle::kHeight);
    handle_.setPaintInset(ring);
}

} // namespace synth::ui
