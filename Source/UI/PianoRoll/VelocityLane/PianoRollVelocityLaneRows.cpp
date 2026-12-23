// PianoRollVelocityLane — the lane stack: the lanes under the notes, top to bottom, each a PianoRollControllerLane with
// its own chip, height and curve; adding (the new lane rises in from the bottom edge), removing (a picture of the lane
// sinks away in the slot it left while the others close the gap), picking (one lane per thing shown: a pick of what
// another lane shows swaps the two), each lane's own resize, the keyboard stops and the set the owner remembers. See
// docs/timeline/controller-lanes.md.

#include "PianoRollVelocityLane.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/IconButton.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Reduce Motion keeps a short slide: a lane that appeared or left with no motion at all would read as a jump of the
// whole grid.
constexpr double kReducedSlideMs = 90.0;
} // namespace

PianoRollControllerLane* PianoRollVelocityLane::laneAt(int index) noexcept {
    return index >= 0 && index < laneCount() ? rows_[(size_t)index]->lane.get() : nullptr;
}

int PianoRollVelocityLane::velocityRow() const noexcept {
    for (int i = 0; i < laneCount(); ++i)
        if (!rows_[(size_t)i]->lane->showsCurve())
            return i;
    return -1;
}

int PianoRollVelocityLane::rowIndexOf(const PianoRollControllerLane& lane) const {
    for (int i = 0; i < laneCount(); ++i)
        if (rows_[(size_t)i]->lane.get() == &lane)
            return i;
    return -1;
}

ControllerLaneSet PianoRollVelocityLane::laneSet() const {
    std::vector<ControllerLaneSet::Lane> lanes;
    for (const auto& row : rows_)
        lanes.push_back({row->lane->shownController(), row->height});
    return ControllerLaneSet(std::move(lanes));
}

juce::Rectangle<int> PianoRollVelocityLane::laneBounds(int index) const {
    return index >= 0 && index < (int)rowBounds_.size() ? rowBounds_[(size_t)index] : juce::Rectangle<int>();
}

juce::Rectangle<int> PianoRollVelocityLane::velocityRowBounds() const { return laneBounds(velocityRow()); }

PianoRollControllerLane& PianoRollVelocityLane::makeLane() {
    auto row = std::make_unique<Row>();
    row->lane = std::make_unique<PianoRollControllerLane>(*host_.view, *host_.snapSource);
    auto& lane = *row->lane;
    rows_.push_back(std::move(row));
    wireLane(lane);
    return lane;
}

// Each lane reaches the stack through its own hooks, keyed by the lane itself (never by an index captured at wiring:
// lanes move up when one above them goes).
void PianoRollVelocityLane::wireLane(PianoRollControllerLane& lane) {
    lane.setContextProvider(host_.controllerContext);
    lane.onViewScrolled = host_.onViewScrolled;
    lane.onShownChanged = [this, &lane] {
        lastLane_ = std::max(0, rowIndexOf(lane));
        repaint();
        notifyLanes();
    };
    lane.laneShowing = [this, &lane](int shows) {
        for (int i = 0; i < laneCount(); ++i)
            if (rows_[(size_t)i]->lane.get() != &lane && rows_[(size_t)i]->lane->shownController() == shows)
                return i;
        return -1;
    };
    lane.onPick = [this, &lane](int shows) { pickInLane(rowIndexOf(lane), shows); };
    lane.onRemoveRequested = [this, &lane] { removeLane(rowIndexOf(lane)); };
    lane.onAddRequested = [this] { addLane(); };
    lane.onResize = [this, &lane](int desired) { resizeRow(lane, desired, false); };
    lane.onResizeCommitted = [this, &lane](int desired) { resizeRow(lane, desired, true); };
    addAndMakeVisible(lane);
    if (add_->getParentComponent() == nullptr)
        addAndMakeVisible(*add_);
    add_->toFront(false);
}

void PianoRollVelocityLane::restoreLanes(const ControllerLaneSet& set) {
    if (host_.view == nullptr || host_.snapSource == nullptr)
        return;
    const juce::ScopedValueSetter<bool> quiet(quiet_, true);
    for (auto& row : rows_) {
        row->slide.finish();
        row->lane->setVisible(false);
        retired_.push_back(std::move(row->lane));
    }
    rows_.clear();
    if (leaving_ != nullptr) {
        leaving_->slide.finish();
        leaving_->picture = {};
    }
    const auto lanes = set.size() > 0 ? set : ControllerLaneSet({{ControllerLaneSet::kVelocity, kDefaultHeight}});
    for (const auto& spec : lanes.lanes()) {
        auto& lane = makeLane();
        rows_.back()->height = std::max(kMinHeight, spec.height);
        lane.showController(spec.shows);
    }
    lastLane_ = 0;
    layoutRows();
    syncController();
    repaint();
}

// New lanes go under the others, as Cubase's Create Controller Lane does: the lane rises in from the strip's bottom
// edge with its content revealed, never squashed, and the grid gives up the room frame by frame.
int PianoRollVelocityLane::addLane() {
    if (rows_.empty())
        return -1;
    retired_.clear(); // a later action: whatever retired a lane has long unwound
    const bool hadFocus = hasKeyboardFocus(true);
    const int shows = laneSet().nextToAdd(rows_.front()->lane->offeredControllers());
    auto& lane = makeLane();
    auto& row = *rows_.back();
    row.height = kDefaultHeight;
    row.slide.setProgress(0.0f);
    {
        const juce::ScopedValueSetter<bool> quiet(quiet_, true);
        lane.showController(shows);
    }
    const int index = laneCount() - 1;
    lastLane_ = index;
    layoutRows();
    lane.sync();
    slideRow(row, 1.0f);
    notifyLanes();
    if (hadFocus && lane.selector().isShowing())
        lane.selector().grabKeyboardFocus();
    return index;
}

// The lane's picture sinks away in the slot it left while the lanes below rise to close it. The component itself goes
// at once (its state must not answer keys or edits), parked in retired_ because the remove can come from its own
// button or menu.
bool PianoRollVelocityLane::removeLane(int index) {
    if (index < 0 || index >= laneCount())
        return false;
    if (laneCount() == 1) {
        if (host_.onHideRequested)
            host_.onHideRequested();
        return true;
    }
    const bool hadFocus = hasKeyboardFocus(true);
    auto& row = *rows_[(size_t)index];
    row.lane->cancelGesture();
    if (index == velocityRow())
        cancelGesture();
    const auto slot = laneBounds(index).getIntersection(getLocalBounds());
    juce::Image picture;
    if (isShowing() && !animationsOff() && !slot.isEmpty())
        picture = createComponentSnapshot(laneBounds(index), true);
    if (leaving_ == nullptr)
        leaving_ = std::make_unique<Leaving>();
    leaving_->slide.finish();
    leaving_->at = index;
    leaving_->height = laneBounds(index).getHeight();
    leaving_->picture = picture;
    leaving_->slide.setProgress(picture.isValid() ? 1.0f : 0.0f);

    row.lane->setVisible(false);
    retired_.push_back(std::move(row.lane));
    row.slide.finish();
    rows_.erase(rows_.begin() + index);
    lastLane_ = std::min(index, laneCount() - 1);
    layoutRows();
    if (picture.isValid()) {
        leaving_->slide.start(
            *this, 0.0f, true, motionMs(kLaneSlideMs, kReducedSlideMs), [this] { requestHeight(); },
            [this] {
                leaving_->picture = {}; // never destroy the slide from inside its own callback
                requestHeight();
            });
    }
    requestHeight();
    notifyLanes();
    if (hadFocus)
        if (auto* next = laneAt(lastLane_); next != nullptr && next->selector().isShowing())
            next->selector().grabKeyboardFocus();
    return true;
}

void PianoRollVelocityLane::pickInLane(int index, int shows) {
    auto set = laneSet();
    const auto other = set.pick(index, shows);
    if (index < 0 || index >= laneCount() || set[index].shows != shows)
        return;
    rows_[(size_t)index]->lane->showController(shows);
    if (other)
        rows_[(size_t)*other]->lane->showController(set[*other].shows);
    lastLane_ = index;
    repaint();
}

int PianoRollVelocityLane::keyLane() const {
    for (int i = 0; i < laneCount(); ++i)
        if (rows_[(size_t)i]->lane->hasKeyboardFocus(true))
            return i;
    if (hasKeyboardFocus(false) && velocityRow() >= 0)
        return velocityRow();
    if (add_->hasKeyboardFocus(false))
        return laneCount() - 1;
    return juce::jlimit(0, std::max(0, laneCount() - 1), lastLane_);
}

int PianoRollVelocityLane::desiredHeight() const {
    int total = 0;
    for (const auto& row : rows_)
        total += VelocityLaneSlide::revealedHeight(row->slide.progress(), row->height);
    if (leaving_ != nullptr && leaving_->picture.isValid())
        total += VelocityLaneSlide::revealedHeight(leaving_->slide.progress(), leaving_->height);
    return total;
}

bool PianoRollVelocityLane::isLaneSliding() const {
    for (const auto& row : rows_)
        if (row->slide.isRunning())
            return true;
    return leaving_ != nullptr && leaving_->slide.isRunning();
}

void PianoRollVelocityLane::setLaneSlideProgressForTest(int index, float progress) {
    if (index < 0) {
        if (leaving_ != nullptr)
            leaving_->slide.setProgress(progress);
    } else if (index < laneCount()) {
        rows_[(size_t)index]->slide.setProgress(progress);
    }
    requestHeight();
}

void PianoRollVelocityLane::slideRow(Row& row, float target) {
    row.slide.start(
        *this, target, true, motionMs(kLaneSlideMs, kReducedSlideMs), [this] { requestHeight(); },
        [this] { requestHeight(); });
}

void PianoRollVelocityLane::requestHeight() {
    if (host_.onResizeRequest)
        host_.onResizeRequest(desiredHeight());
    layoutRows();
    repaint();
}

void PianoRollVelocityLane::notifyLanes() {
    if (!quiet_ && host_.onLanesChanged)
        host_.onLanesChanged(laneSet());
}

// A lane's handle asks for that lane's height, measured from its own bottom edge (the lanes below stay put, the ones
// above move up). The lanes' heights are taken as they are drawn once per gesture, since layout may have scaled them to
// the strip; taking them at every step would feed a clamped stack's shrink back into the other lanes. Past the owner's
// cap the dragged lane stops growing, as the single strip did, and the other lanes keep their size.
void PianoRollVelocityLane::resizeRow(const PianoRollControllerLane& lane, int desired, bool commit) {
    const int index = rowIndexOf(lane);
    if (index < 0)
        return;
    if (!resizing_)
        for (int i = 0; i < laneCount(); ++i)
            if (!rows_[(size_t)i]->slide.isRunning() && laneBounds(i).getHeight() > 0)
                rows_[(size_t)i]->height = laneBounds(i).getHeight();
    resizing_ = !commit;
    auto& row = *rows_[(size_t)index];
    row.height = std::max(kMinHeight, desired);
    int total = 0;
    for (const auto& r : rows_)
        total += r->height;
    if (host_.onResizeRequest)
        host_.onResizeRequest(total);
    if (getHeight() > 0 && total > getHeight())
        row.height = std::max(kMinHeight, row.height - (total - getHeight()));
    if (commit) {
        total = 0;
        for (const auto& r : rows_)
            total += r->height;
        if (host_.onResizeCommitted)
            host_.onResizeCommitted(total);
        notifyLanes();
    }
    layoutRows();
    repaint();
}

// Lanes stack from the top. Each is laid out at its own full height and advances the next by what its slide reveals,
// so a lane rising in at the bottom shows its top part first; a leaving lane's slot is painted from its picture. When
// the owner clamped the strip, every lane scales by the same factor.
void PianoRollVelocityLane::layoutRows() {
    rowBounds_.clear();
    leavingBounds_ = {};
    const bool leaving = leaving_ != nullptr && leaving_->picture.isValid();
    const int leavingShown =
        leaving ? VelocityLaneSlide::revealedHeight(leaving_->slide.progress(), leaving_->height) : 0;
    const int sum = desiredHeight();
    const double scale = sum > 0 && getHeight() > 0 ? (double)getHeight() / (double)sum : 1.0;
    double y = 0.0;
    const auto placeLeaving = [&](int at) {
        if (!leaving || leaving_->at != at)
            return;
        leavingBounds_ = {0, (int)std::lround(y), getWidth(), (int)std::lround(leavingShown * scale)};
        y += leavingShown * scale;
    };
    const int count = laneCount();
    for (int i = 0; i < count; ++i) {
        placeLeaving(i);
        auto& row = *rows_[(size_t)i];
        const int top = (int)std::lround(y);
        int height = (int)std::lround(row.height * scale);
        const bool settled = row.slide.progress() >= 1.0f;
        if (i == count - 1 && settled && !(leaving && leaving_->at == count))
            height = std::max(0, getHeight() - top); // the last lane meets the bottom edge exactly
        rowBounds_.push_back({0, top, getWidth(), height});
        y += VelocityLaneSlide::revealedHeight(row.slide.progress(), row.height) * scale;
        row.lane->setPlace(i, count);
        row.lane->setBounds(rowBounds_.back());
    }
    placeLeaving(count);
    if (count > 0) {
        // The add button rides the strip's bottom edge beside the last lane's remove button, so a lane rising in or
        // sinking away never moves it.
        const auto& removeBounds = rows_.back()->lane->removeButton().getBounds();
        const int fromBottom = rowBounds_.back().getHeight() - removeBounds.getY();
        add_->setBounds(removeBounds.getRight() + 2, getHeight() - fromBottom, PianoRollControllerLane::kButtonSize,
                        PianoRollControllerLane::kButtonSize);
        add_->toFront(false);
    }
}

std::vector<juce::Component*> PianoRollVelocityLane::tabStops() {
    std::vector<juce::Component*> stops;
    for (int i = 0; i < laneCount(); ++i) {
        auto& lane = *rows_[(size_t)i]->lane;
        stops.push_back(&lane.selector());
        stops.push_back(&lane.removeButton());
        if (i == laneCount() - 1)
            stops.push_back(add_.get());
        stops.push_back(&plotStopFor(i));
    }
    return stops;
}

} // namespace synth::ui
