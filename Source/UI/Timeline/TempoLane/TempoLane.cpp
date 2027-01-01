#include "TempoLane.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Transport/TransportService.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LanePointEdits.h"
#include "UI/Timeline/TempoLane/TempoLanePoints.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr const char* kScratchNode = "tempo";
constexpr const char* kScratchParam = "bpm";
constexpr const char* kOpenSetting = "timelineTempoLaneOpen";
constexpr const char* kHeightSetting = "timelineTempoLaneHeight";
constexpr int kHandleThickness = 5; // the strip along the bottom edge, as on a track row
constexpr int kBottomRule = 2;      // the board's 2 px rule that closes the lane off from the tracks

juce::String bpmText(double bpm) {
    auto text = juce::String(bpm, 1);
    return text.endsWith(".0") ? text.dropLastCharacters(2) : text;
}

bool samePoints(const std::vector<synth::AutomationLane::Breakpoint>& a,
                const std::vector<synth::AutomationLane::Breakpoint>& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) {
               return std::abs(x.beat - y.beat) < 1e-9 && std::abs(x.value - y.value) < 1e-6 && x.curve == y.curve;
           });
}

// A free move ends between two ticks and the song keeps the nearest: the point stays where it was dropped, so it keeps
// its selection and the undo that follows glides from it. The last point's curve draws nothing (no segment follows it),
// so it keeps the one it is drawn with: an undo that takes a ramp's end point away is then a removal only, which the
// editor glides, not a removal plus a re-shape.
void keepDrawnPlaces(std::vector<synth::AutomationLane::Breakpoint>& wanted,
                     const std::vector<synth::AutomationLane::Breakpoint>& shown) {
    if (wanted.empty())
        return;
    for (auto& w : wanted)
        for (const auto& p : shown)
            if (sameTempoBeat(p.beat, w.beat))
                w.beat = p.beat;
    for (const auto& p : shown)
        if (p.beat == wanted.back().beat) {
            wanted.back().curve = p.curve;
            wanted.back().tension = p.tension;
        }
}
} // namespace

TempoLane::TempoLane(TimelineViewState& panelView)
    : clipboard_(std::make_unique<LanePointClipboard>())
    , editor_(std::make_unique<AutomationLaneEditor>(panelView))
    , toggle_(std::make_unique<ToolbarButton>("Tempo")) {
    setComponentID("timelineTempoLane");
    setTitle("Tempo lane");
    scratchTrack_ = scratch_.addTrack(synth::TrackKind::Automation, "Tempo");
    rebuildScratchLane(range_.first, range_.second);
    scratch_.addListener(this);

    editor_->setTimelineDoc(&scratch_);
    editor_->setActiveLane(scratchLane_);
    editor_->setClipboard(clipboard_.get());
    editor_->setComponentID("timelineTempoCurve");
    editor_->setTitle("Tempo curve");
    editor_->setTooltip(editor_->getTooltip().replace("Automation:", "Tempo (points follow Snap; a sloped line is a "
                                                                     "ramp, a step is a jump):"));
    editor_->setFirstPointFixed(true); // a song always has a tempo at its start
    editor_->valueToText = [](double value) { return bpmText(value) + " bpm"; };
    editor_->textToValue = [](const juce::String& text) -> std::optional<double> {
        const auto trimmed = text.trim().upToFirstOccurrenceOf(" ", false, false);
        if (trimmed.isEmpty() || !trimmed.containsOnly("0123456789."))
            return std::nullopt;
        return trimmed.getDoubleValue();
    };
    editor_->laneLabel = [] { return juce::String("Tempo"); };
    editor_->onViewScrolledByDrag = [this] {
        if (onViewScrolled)
            onViewScrolled();
    };
    addChildComponent(*editor_); // shown while the lane is open or moving, so a closed lane is no keyboard stop

    toggle_->setComponentID("timelineTempoLaneButton");
    toggle_->setIcon(synth::theme::Icon::TrackAutomation, ToolbarGroup::View);
    toggle_->setLayout(ToolbarButtonLayout::Inline);
    toggle_->setLabel("Tempo", false);       // icon only: Add is the row's main button
    toggle_->setClickingTogglesState(false); // the lane's own state is the truth
    toggle_->onClick = [this] { toggleOpen(); };
    handle_.setComponentID("timelineTempoLaneHeightHandle");
    handle_.setTitle("Resize tempo lane");
    handle_.onDragStarted = [this] {
        applyHeight(height_, false); // lands an ease; a press alone keeps the height, even one laid out shorter
        dragStartHeight_ = laidHeight();
    };
    handle_.onDragged = [this](int delta) { applyHeight(dragStartHeight_ + delta, false); };
    handle_.onDragEnded = [this] { keepHeight(); };
    handle_.onResetRequested = [this] { stepHeight(0); };
    addChildComponent(handle_); // over the curve, shown while the lane is open
    refreshHandleTip();
    lookAndFeelChanged();
}

TempoLane::~TempoLane() {
    motion_.stop(updater_);
    heightMotion_.stop(updater_);
    cancelPendingUpdate();
    scratch_.removeListener(this);
}

void TempoLane::setTransport(synth::TransportService* transport) {
    transport_ = transport;
    editor_->setTransport(transport);
    sync();
}

void TempoLane::setRestoreSource(const AppUndoManager* undo) { editor_->setRestoreSource(undo); }

void TempoLane::setSettings(juce::PropertiesFile* settings) {
    settings_ = nullptr; // restoring is not a change to keep
    if (settings != nullptr) {
        applyHeight(settings->getIntValue(kHeightSetting, kDefaultHeight), false);
        setOpen(settings->getBoolValue(kOpenSetting, false), false);
    }
    settings_ = settings;
}

void TempoLane::setHeaderWidth(int width) {
    if (width == headerWidth_)
        return;
    headerWidth_ = width;
    resized();
    repaint();
}

void TempoLane::viewChanged() { repaint(); }

// The range is fixed when a lane is made, so a new range is a new scratch lane.
void TempoLane::rebuildScratchLane(double minBpm, double maxBpm) {
    const juce::ScopedValueSetter<bool> guard(loading_, true);
    if (scratchLane_.isValid())
        scratch_.removeLane(scratchLane_);
    scratchLane_ = scratch_.addLane(scratchTrack_, kScratchNode, kScratchParam,
                                    {(float)minBpm, (float)maxBpm, (float)((minBpm + maxBpm) * 0.5)});
    range_ = {minBpm, maxBpm};
}

void TempoLane::sync() {
    if (writing_)
        return;
    loadFromTransport();
    repaint();
}

void TempoLane::loadFromTransport() {
    if (transport_ == nullptr)
        return;
    const auto& doc = transport_->getDocumentState();
    const auto range = tempoLaneRange(doc);
    if (range != range_) {
        rebuildScratchLane(range.first, range.second);
        editor_->setActiveLane(scratchLane_);
    }
    auto wanted = tempoLanePoints(doc, transport_->getTempoMap());
    const auto* lane = scratch_.getLane(scratchLane_);
    if (lane != nullptr)
        keepDrawnPlaces(wanted, lane->points);
    if (lane == nullptr || samePoints(lane->points, wanted)) {
        // The curve's own edit already holds the song's points: the editor takes them as its drawn state now, so the
        // undo that follows glides from them (it compares against what it last synced).
        editor_->laneDocChanged();
        return;
    }
    std::vector<double> remove;
    for (const auto& p : lane->points)
        remove.push_back(p.beat);
    {
        const juce::ScopedValueSetter<bool> guard(loading_, true);
        scratch_.editBreakpoints(scratchLane_, remove, wanted);
    }
    editor_->laneDocChanged();
}

// One gesture in the curve is one change of the scratch lane, so one undo step on the song. The points then reload
// from the song once the gesture has unwound: on their ticks, in the range the song now needs.
void TempoLane::writeToTransport() {
    if (transport_ == nullptr)
        return;
    const auto* lane = scratch_.getLane(scratchLane_);
    if (lane == nullptr)
        return;
    const auto& current = transport_->getDocumentState();
    const auto next = tempoFromLanePoints(lane->points, current, transport_->getTempoMap());
    if (!next.has_value() && onMessage)
        onMessage("The song has no room for more changes");
    if (next.has_value() && *next != current) {
        const juce::ScopedValueSetter<bool> guard(writing_, true);
        if (onEdit)
            onEdit(*next);
        else
            transport_->applyDocumentState(*next);
    }
    triggerAsyncUpdate();
}

void TempoLane::timelineChanged(const synth::TimelineDoc&) {
    if (!loading_ && !writing_)
        writeToTransport();
}

void TempoLane::handleAsyncUpdate() { sync(); }

int TempoLane::laidHeight() const noexcept {
    return std::min((int)std::lround(shownHeight_), std::max(kMinHeight, available_));
}

int TempoLane::drawnHeight() const noexcept { return (int)std::lround(openness_ * (float)laidHeight()); }

void TempoLane::showLaidHeight() {
    resized();
    repaint();
    if (onHeightChanged)
        onHeightChanged();
}

// The height is a view setting: no undo step. A drag follows the pointer; a key step or a reset eases there.
void TempoLane::applyHeight(int height, bool animate) {
    height_ = juce::jlimit(kMinHeight, kMaxHeight, height);
    heightMotion_.stop(updater_);
    if (!animate || !open_ || !FadeVisibility::canAnimateIn(this) || prefersReducedMotion()) {
        shownHeight_ = (float)height_;
        showLaidHeight();
        return;
    }
    heightFrom_ = shownHeight_;
    heightMotion_.start(
        updater_, kMotionMs, easeOutCubic,
        [this](float t) {
            shownHeight_ = heightFrom_ + ((float)height_ - heightFrom_) * t;
            showLaidHeight();
        },
        [this] {
            shownHeight_ = (float)height_;
            showLaidHeight();
        });
}

void TempoLane::keepHeight() {
    if (settings_ != nullptr)
        settings_->setValue(kHeightSetting, height_);
}

void TempoLane::stepHeight(int direction) {
    const double current = (double)std::min(height_, std::max(kMinHeight, available_));
    const double next = direction > 0   ? current * kHeightStepFactor
                        : direction < 0 ? current / kHeightStepFactor
                                        : (double)kDefaultHeight;
    applyHeight((int)std::lround(next), true);
    keepHeight();
}

void TempoLane::stepHeightForTest(float t) {
    if (!heightMotion_.isRunning())
        return;
    if (t >= 1.0f)
        heightMotion_.stop(updater_);
    shownHeight_ = t >= 1.0f ? (float)height_ : heightFrom_ + ((float)height_ - heightFrom_) * t;
    showLaidHeight();
}

void TempoLane::setAvailableHeight(int height) {
    if (height == available_)
        return;
    available_ = height;
    resized();
    repaint();
}

void TempoLane::setShortcutManager(const ShortcutManager* shortcuts) {
    shortcuts_ = shortcuts;
    refreshHandleTip();
}

void TempoLane::refreshHandleTip() {
    const auto key = [this](const char* action) {
        const auto bound = shortcuts_ != nullptr ? shortcuts_->getBinding(action) : juce::KeyPress();
        return bound.isValid() ? bound.getTextDescriptionWithIcons() : juce::String("unbound");
    };
    juce::String tip = "Drag to resize the tempo lane; double-click for the default height.";
    if (shortcuts_ != nullptr)
        tip << " Keys on the lane: " << key("timelineIncreaseTrackHeight") << " taller, "
            << key("timelineDecreaseTrackHeight") << " shorter, " << key("timelineResetTrackHeight") << " default.";
    handle_.setTooltip(tip);
}

// The track rows' own taller / shorter / default keys (rebindable), from the curve while it has the keyboard.
bool TempoLane::keyPressed(const juce::KeyPress& key) {
    if (!open_)
        return false;
    const auto matches = [this, &key](const char* action, int character) {
        return shortcuts_ == nullptr ? key == juce::KeyPress(character, juce::ModifierKeys::altModifier, 0)
                                     : ShortcutManager::keyPressMatches(shortcuts_->getBinding(action), key);
    };
    if (matches("timelineIncreaseTrackHeight", '='))
        stepHeight(1);
    else if (matches("timelineDecreaseTrackHeight", '-'))
        stepHeight(-1);
    else if (matches("timelineResetTrackHeight", '0'))
        stepHeight(0);
    else
        return false;
    return true;
}

// The lane grows from the bottom of its button's row and folds back into it: its top edge never moves, only its
// bottom does, on the 160 ms ease-out every lane block uses (docs/timeline/lane-motion.md).
void TempoLane::setOpen(bool open, bool animate) {
    if (open == open_)
        return;
    open_ = open;
    toggle_->setToggleState(open, juce::dontSendNotification);
    if (settings_ != nullptr)
        settings_->setValue(kOpenSetting, open);
    if (onOpenChanged)
        onOpenChanged(open);
    if (open)
        editor_->setVisible(true);
    handle_.setVisible(open);
    if (!animate || !FadeVisibility::canAnimateIn(toggle_.get()) || prefersReducedMotion()) {
        landMotion();
        return;
    }
    motionFrom_ = openness_;
    motion_.start(updater_, kMotionMs, easeOutCubic, [this](float t) { motionFrame(t); }, [this] { landMotion(); });
}

void TempoLane::motionFrame(float t) {
    const float target = open_ ? 1.0f : 0.0f;
    openness_ = motionFrom_ + (target - motionFrom_) * t;
    if (onHeightChanged)
        onHeightChanged();
}

void TempoLane::landMotion() {
    motion_.stop(updater_);
    openness_ = open_ ? 1.0f : 0.0f;
    editor_->setVisible(open_);
    if (onHeightChanged)
        onHeightChanged();
}

std::vector<synth::AutomationLane::Breakpoint> TempoLane::shownPointsForTest() const {
    const auto* lane = scratch_.getLane(scratchLane_);
    return lane != nullptr ? lane->points : std::vector<synth::AutomationLane::Breakpoint>{};
}

void TempoLane::stepMotionForTest(float t) {
    if (!motion_.isRunning())
        return;
    if (t >= 1.0f)
        landMotion();
    else
        motionFrame(t);
}

juce::Rectangle<int> TempoLane::headerArea() const {
    return juce::Rectangle<int>(0, 0, headerWidth_, laidHeight() - kBottomRule);
}

// Laid out at the full open height whatever the drawn height: while it moves the lane is cut at its moving bottom
// edge, never squashed.
void TempoLane::resized() {
    editor_->setBounds(headerWidth_, 0, juce::jmax(0, getWidth() - headerWidth_), laidHeight() - kBottomRule);
    handle_.setBounds(0, laidHeight() - kHandleThickness, getWidth(), kHandleThickness);
}

// The curve takes the tempo flags' violet, so the lane and the ruler's flags read as one thing.
void TempoLane::lookAndFeelChanged() {
    editor_->setCurveColour(synth::theme::themeOf(*this).colors.hueViolet);
    repaint();
}

// A look and feel inherited from the panel arrives with the parent, not through lookAndFeelChanged: the curve takes
// the theme's violet (the ruler's tempo-flag colour) from the first paint.
void TempoLane::parentHierarchyChanged() { lookAndFeelChanged(); }

void TempoLane::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& c = theme.colors;
    g.fillAll(c.bg1);
    const auto header = headerArea();
    g.setColour(c.surface);
    g.fillRect(header);
    // The bpm scale beside the curve: the top and the bottom of the range, right-aligned to the column's edge.
    g.setColour(c.textMuted);
    g.setFont(synth::theme::AppLookAndFeel::uiSemiBoldFont(theme.type.label));
    const auto scale = header.reduced(8, 3);
    g.drawText(bpmText(range_.second) + " bpm", scale, juce::Justification::topRight, false);
    g.drawText(bpmText(range_.first) + " bpm", scale, juce::Justification::bottomRight, false);
    g.setColour(c.border);
    g.fillRect(0, laidHeight() - kBottomRule, getWidth(), kBottomRule);
}

} // namespace synth::ui
