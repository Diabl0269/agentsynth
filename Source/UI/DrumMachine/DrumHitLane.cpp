// DrumHitLane: the bars, the one-drag ramp, the keyboard and the screen-reader text of every lane under the grid.

#include "DrumHitLane.h"
#include "DrumCellBorder.h"
#include "DrumHitBlocks.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointerState.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kValueTextPad = 2.0f;
constexpr float kValueTextHeight = 12.0f;
constexpr int kLabelledBarMinWidth = 16;
constexpr float kCentreLineAlpha = 0.35f;
} // namespace

DrumHitLane::DrumHitLane(DrumLaneKind kind)
    : spec_(drumLaneSpec(kind)) {
    setComponentID(spec_.componentId);
    setTitle(spec_.name + " lane");
    setTooltip(spec_.tooltip);
    setDescription("Left and Right pick a hit, Up and Down change its " + spec_.word + ", with Shift by more");
    setWantsKeyboardFocus(true);
}

void DrumHitLane::setHits(std::vector<Hit> hits, const juce::String& rowName, juce::Colour colour, bool glide,
                          bool sameGrid) {
    const int focusStep =
        focusedHit_ >= 0 && focusedHit_ < static_cast<int>(hits_.size()) ? hits_[(size_t)focusedHit_].step : 0;
    // A bar that is still there and changed its value eases to it after an undo or redo; any other change (another row,
    // a live drag, a hit that came or went) lands at once. A bar part that joins others rises from nothing, as its
    // block in the grid does.
    std::map<ValueKey, int> before;
    for (const auto& hit : hits_)
        before.merge(valuesOf(hit));
    std::map<ValueKey, int> after;
    for (const auto& hit : hits) {
        const auto values = valuesOf(hit);
        const auto renamed = sameGrid ? renamedKeys(hit) : std::map<ValueKey, ValueKey>{};
        const auto wasOf = [&](ValueKey key) {
            const auto found = before.find(key);
            const auto old = renamed.find(key);
            return found == before.end() && old != renamed.end() ? before.find(old->second) : found;
        };
        const bool joins = glide && rowName_ == rowName &&
                           std::any_of(values.begin(), values.end(),
                                       [&](const auto& value) { return wasOf(value.first) != before.end(); });
        for (const auto& [key, value] : values) {
            after[key] = value;
            const auto was = wasOf(key);
            if (was == before.end() ? !joins : was->second == value)
                continue;
            const juce::Point<float> from =
                was == before.end() ? juce::Point<float>{}
                                    : valueTween_.drawnAt(was->first, {static_cast<float>(was->second), 0.0f});
            if (joins)
                valueTween_.retarget(key, from, {static_cast<float>(value), 0.0f}, true);
            else
                valueTween_.erase(key);
        }
    }
    for (const auto& [key, value] : before)
        if (after.count(key) == 0 || rowName_ != rowName)
            valueTween_.erase(key);
    hits_ = std::move(hits);
    preview_.clear();
    rowName_ = rowName;
    colour_ = colour;
    // Keep the keyboard on the same step; when it is gone, on the nearest hit after it.
    focusedHit_ = hits_.empty() ? -1 : static_cast<int>(hits_.size()) - 1;
    for (size_t i = 0; i < hits_.size(); ++i)
        if (hits_[i].step >= focusStep) {
            focusedHit_ = static_cast<int>(i);
            break;
        }
    repaint();
}

void DrumHitLane::setFocusedHit(int index) {
    focusedHit_ = hits_.empty() ? -1 : juce::jlimit(0, static_cast<int>(hits_.size()) - 1, index);
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

int DrumHitLane::valueOf(int index) const {
    if (index < 0 || index >= static_cast<int>(hits_.size()))
        return 0;
    if (preview_.size() == hits_.size())
        return preview_[(size_t)index];
    const auto& hit = hits_[(size_t)index];
    return linked_ && linked_->step == hit.step ? linked_->value : hit.value;
}

std::optional<int> DrumHitLane::previewAt(int step) const {
    for (size_t i = 0; i < hits_.size() && preview_.size() == hits_.size(); ++i)
        if (hits_[i].step == step)
            return preview_[i];
    return std::nullopt;
}

void DrumHitLane::showLinked(int step, int value) {
    const Hit next{step, value};
    if (linked_ && *linked_ == next)
        return;
    linked_ = next;
    repaint();
}

void DrumHitLane::clearLinked() {
    if (!linked_)
        return;
    linked_.reset();
    repaint();
}

juce::Rectangle<int> DrumHitLane::barsArea() const {
    return getLocalBounds().withTrimmedLeft(mapping_.gutterWidth).reduced(0, kBarInsetPx);
}

// The values the lane draws for a hit: one per note where each has a bar part of its own, else the step's.
std::map<DrumHitLane::ValueKey, int> DrumHitLane::valuesOf(const Hit& hit) const {
    std::map<ValueKey, int> values;
    if (getKind() == DrumLaneKind::Loudness)
        for (const auto& block : hit.cell.blocks)
            values[block.id.value] = block.velocity;
    if (values.empty())
        values[hit.step] = hit.value;
    return values;
}

// Restoring a linked clip can give its notes new ids: the same count of notes on the same step are the same hits, as
// for their blocks in the grid. Maps each note of `hit` to the one that stood in its place.
std::map<DrumHitLane::ValueKey, DrumHitLane::ValueKey> DrumHitLane::renamedKeys(const Hit& hit) const {
    std::map<ValueKey, ValueKey> renamed;
    const auto old = std::find_if(hits_.begin(), hits_.end(), [&](const Hit& h) { return h.step == hit.step; });
    if (old != hits_.end() && old->cell.blocks.size() == hit.cell.blocks.size())
        for (size_t i = 0; i < hit.cell.blocks.size(); ++i)
            renamed[hit.cell.blocks[i].id.value] = old->cell.blocks[i].id.value;
    return renamed;
}

DrumHitLane::BlockGlide DrumHitLane::glideOf(synth::NoteId id) const {
    return mapping_.glideOf ? mapping_.glideOf(id) : BlockGlide{};
}

// A live drag, here or in the grid, shows its value at once and never eases.
bool DrumHitLane::hasLiveValue(int index) const {
    return preview_.size() == hits_.size() || (linked_ && linked_->step == hits_[(size_t)index].step);
}

// The nearest value to `value` the hit can take: the loudest of several hits stops when the quietest reaches 1.
int DrumHitLane::reachable(const Hit& hit, int value) const {
    return getKind() == DrumLaneKind::Loudness && !hit.cell.blocks.empty() ? drumgrid::reachableLoudest(hit.cell, value)
                                                                           : value;
}

// A bar is at least a pixel tall whatever its value (a chance of 0 or no repeat still has a bar to see and focus). A
// bipolar lane draws from its centre line: up for a positive value, down for a negative one.
juce::Rectangle<int> DrumHitLane::barBounds(int index) const { return barFor(index, valueOf(index)); }

// The bar of a hit as an undo's glide draws it: the same bar, at the drawn value. A live drag's preview wins.
juce::Rectangle<int> DrumHitLane::drawnBarBounds(int index) const {
    if (index < 0 || index >= static_cast<int>(hits_.size()))
        return {};
    const auto& hit = hits_[(size_t)index];
    auto bar = barBounds(index);
    if (!hasLiveValue(index)) {
        float tallest = 0.0f;
        for (const auto& [key, value] : valuesOf(hit))
            tallest = std::max(tallest, valueTween_.drawnAt(key, {static_cast<float>(value), 0.0f}).x);
        if (spec_.bipolar)
            tallest = valueTween_.drawnAt(hit.step, {static_cast<float>(hit.value), 0.0f}).x;
        bar = barFor(index, static_cast<double>(tallest));
    }
    if (hit.cell.blocks.empty())
        return bar;
    const auto first = glideOf(hit.cell.blocks.front().id).offset;
    const auto last = glideOf(hit.cell.blocks.back().id).offset;
    return juce::Rectangle<int>::leftTopRightBottom(bar.getX() + juce::roundToInt(first.getX()), bar.getY(),
                                                    bar.getRight() + juce::roundToInt(last.getX() + last.getWidth()),
                                                    bar.getBottom());
}

float DrumHitLane::barAlpha(int index) const {
    if (index < 0 || index >= static_cast<int>(hits_.size()))
        return 1.0f;
    const auto& hit = hits_[(size_t)index];
    float alpha = hit.cell.blocks.empty() ? 1.0f : glideOf(hit.cell.blocks.front().id).alpha;
    for (const auto& [key, value] : valuesOf(hit))
        alpha = std::min(alpha, valueTween_.alphaFor(key));
    return alpha;
}

juce::Rectangle<int> DrumHitLane::barFor(int index, double value) const {
    if (index < 0 || index >= static_cast<int>(hits_.size()) || !mapping_.stepRange)
        return {};
    const auto area = barsArea();
    auto range = mapping_.stepRange(hits_[(size_t)index].step);
    if (mapping_.barInsets) {
        const auto [left, right] = mapping_.barInsets(hits_[(size_t)index].step);
        range = {range.getStart() + left, std::max(range.getStart() + left + 1, range.getEnd() - right)};
    }
    const double fraction = spec_.fractionOf(value);
    const double span = static_cast<double>(area.getHeight());
    int top = 0, height = 1;
    if (spec_.bipolar) {
        const int centre = area.getCentreY();
        const int extent = static_cast<int>(std::lround(std::abs(fraction - 0.5) * span));
        height = std::max(1, extent);
        top = fraction >= 0.5 ? centre - height : centre;
    } else {
        height = std::max(1, static_cast<int>(std::lround(span * fraction)));
        top = area.getBottom() - height;
    }
    const int inset = std::min(2, std::max(0, (range.getLength() - 1) / 2));
    return {range.getStart() + inset, top, std::max(1, range.getLength() - 2 * inset), height};
}

//==============================================================================
void DrumHitLane::paintGutter(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.fillAll(theme.colors.bg1);
    g.setColour(theme.colors.surface);
    g.fillRect(0, 0, mapping_.gutterWidth, getHeight());
    g.setColour(theme.colors.border);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawVerticalLine(mapping_.gutterWidth - 1, 0.0f, static_cast<float>(getHeight()));
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
    g.setColour(theme.colors.textPrimary);
    g.drawText(spec_.name, juce::Rectangle<int>(8, 0, mapping_.gutterWidth - 12, getHeight()),
               juce::Justification::centredLeft, true);
}

// The Loudness bar of a step, split as its hits are in the grid: each part under its block and as tall as it is loud.
void DrumHitLane::paintBlocks(juce::Graphics& g, int index) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bar = barBounds(index).toFloat();
    const auto area = barsArea().toFloat();
    const bool live = hasLiveValue(index);
    auto cell = hits_[(size_t)index].cell;
    drumgrid::shiftLoudness(cell, valueOf(index));
    const auto bars =
        mapping_.barCutsAt ? mapping_.barCutsAt(hits_[(size_t)index].step) : std::vector<drumblocks::BarCut>{};
    for (const auto& block :
         drumblocks::layOut(cell, bar.getX(), bar.getWidth(), theme.metrics.cornerRadiusSmall, 1.0, bars)) {
        const auto glide = glideOf(block.id);
        const auto shape = drumblocks::moved(block.shape, glide.offset);
        if (shape.getWidth() <= 0.0f)
            continue;
        float value = static_cast<float>(block.velocity);
        if (!live)
            value = valueTween_.drawnAt(block.id.value, {value, 0.0f}).x;
        const float height =
            drumblocks::heightOf(static_cast<float>(barFor(index, static_cast<double>(value)).getHeight()), value,
                                 area.getHeight(), shape.getHeight());
        g.setColour(theme.colors.accent.withMultipliedAlpha(glide.alpha * valueTween_.alphaFor(block.id.value)));
        g.fillPath(drumblocks::outline(block, shape, area.getBottom() - height, area.getBottom()));
    }
}

void DrumHitLane::paintBar(juce::Graphics& g, int index) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bar = drawnBarBounds(index);
    if (bar.isEmpty())
        return;
    {
        juce::Graphics::ScopedSaveState state(g);
        // The focused bar, with every part of it, stands in from the ring.
        const auto resting = bar.toFloat();
        const float inset = drumcell::focusInset(resting, focusStepIn_.amount(hits_[(size_t)index].step));
        if (inset > 0.0f)
            g.addTransform(juce::RectanglePlacement(juce::RectanglePlacement::stretchToFit)
                               .getTransformToFit(resting, resting.reduced(inset)));
        if (getKind() == DrumLaneKind::Loudness && !hits_[(size_t)index].cell.blocks.empty()) {
            paintBlocks(g, index);
        } else {
            g.setColour(theme.colors.accent.withMultipliedAlpha(barAlpha(index)));
            g.fillRoundedRectangle(resting, theme.metrics.cornerRadiusSmall);
        }
    }
    // The value reads on hover or while the bar is being set: a bar this narrow has no room for it otherwise. A
    // discrete lane (Repeat, Condition) labels every bar wide enough, since its value is a word.
    const bool hovered = isMouseOver(true) && bar.contains(synth::ui::pointerIn(*this));
    const bool linked = linked_ && linked_->step == hits_[(size_t)index].step;
    if (!dragging_ && !linked && !hovered && !(spec_.isDiscrete() && bar.getWidth() >= kLabelledBarMinWidth))
        return;
    g.setColour(theme.colors.textPrimary);
    const float y = std::max(0.0f, static_cast<float>(bar.getY()) - kValueTextHeight - kValueTextPad);
    g.drawText(spec_.textOf(valueOf(index)),
               juce::Rectangle<float>(static_cast<float>(bar.getX()) - 8.0f, y,
                                      static_cast<float>(bar.getWidth()) + 16.0f, kValueTextHeight),
               juce::Justification::centred, false);
}

void DrumHitLane::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    paintGutter(g);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(getLocalBounds().withTrimmedLeft(mapping_.gutterWidth));
        if (spec_.bipolar) {
            g.setColour(theme.colors.textMuted.withAlpha(kCentreLineAlpha));
            g.drawHorizontalLine(barsArea().getCentreY(), static_cast<float>(mapping_.gutterWidth),
                                 static_cast<float>(getWidth()));
        }
        g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value - 1.0f, juce::Font::plain));
        std::optional<std::int64_t> ringed;
        if (showsFocusRing(*this) && focusedHit_ >= 0 && focusedHit_ < static_cast<int>(hits_.size()))
            ringed = hits_[(size_t)focusedHit_].step;
        focusStepIn_.follow(ringed);
        for (int i = 0; i < static_cast<int>(hits_.size()); ++i)
            paintBar(g, i);
        if (mapping_.barLineXs)
            drumblocks::paintBarLines(g, theme, mapping_.barLineXs(), 0.0f, static_cast<float>(getHeight()));
    }
    // A lane with no hit to ring is still a Tab stop: its bar area takes the ring.
    if (showsFocusRing(*this) && focusedHit_ < 0)
        drumcell::strokeFocusRing(g, theme, barsArea().reduced(3, 0).toFloat(), theme.metrics.cornerRadiusSmall);
    if (showsFocusRing(*this) && focusedHit_ >= 0) {
        const auto bar = drawnBarBounds(focusedHit_);
        if (!bar.isEmpty())
            drumcell::strokeFocusRing(g, theme, bar.toFloat(), theme.metrics.cornerRadiusSmall,
                                      getLocalBounds().toFloat());
    }
}

//==============================================================================
int DrumHitLane::valueAtY(int y) const {
    const auto area = barsArea();
    return spec_.valueAtFraction(static_cast<double>(area.getBottom() - y) / std::max(1, area.getHeight()));
}

// A hit takes the straight line between two pointer samples (in height, so a discrete lane steps through its options)
// at its column's centre when the pointer crosses it. A hit the pointer only rests on (a press, or the end of a drag
// short of its centre) takes the pointer's height for now, until a later crossing sets it exactly.
void DrumHitLane::applyPoint(int x, int y) {
    if (preview_.size() != hits_.size()) {
        preview_.clear();
        crossed_.assign(hits_.size(), 0);
        for (const auto& hit : hits_)
            preview_.push_back(hit.value);
    }
    const int fromX = dragging_ ? lastX_ : x;
    const int lo = std::min(fromX, x);
    const int hi = std::max(fromX, x);
    for (size_t i = 0; i < hits_.size(); ++i) {
        const auto range = mapping_.stepRange(hits_[i].step);
        const double centre = static_cast<double>(range.getStart() + range.getEnd()) * 0.5;
        if (dragging_ && centre >= lo && centre <= hi) {
            const double t = hi == lo ? 1.0 : (centre - fromX) / (x - fromX);
            preview_[i] = reachable(hits_[i], valueAtY(static_cast<int>(std::lround(lastY_ + (y - lastY_) * t))));
            crossed_[i] = 1;
        } else if (!crossed_[i] && range.getStart() <= x && x < range.getEnd()) {
            preview_[i] = reachable(hits_[i], valueAtY(y));
        }
    }
    lastX_ = x;
    lastY_ = y;
    dragging_ = true;
    repaint();
    if (onPreviewChanged)
        onPreviewChanged();
}

void DrumHitLane::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    if (hits_.empty() || e.x < mapping_.gutterWidth)
        return;
    for (int i = 0; i < (int)hits_.size(); ++i)
        if (mapping_.stepRange(hits_[(size_t)i].step).contains(e.x))
            setFocusedHit(i);
    if (e.mods.isPopupMenu())
        return;
    dragging_ = false;
    applyPoint(e.x, e.y);
}

void DrumHitLane::mouseDrag(const juce::MouseEvent& e) {
    if (!dragging_)
        return;
    applyPoint(std::max(e.x, mapping_.gutterWidth), e.y);
    if (mapping_.onDragAt)
        mapping_.onDragAt(e.getPosition(), e.getMouseDownPosition());
}

// The last sample is a pixel on the columns, so it moves with them; the line from there to the still pointer then
// crosses exactly the hits that scrolled in under it.
void DrumHitLane::followScroll(int movedPx, juce::Point<int> pointer) {
    if (!dragging_ || movedPx == 0)
        return;
    lastX_ -= movedPx;
    applyPoint(std::max(pointer.x, mapping_.gutterWidth), pointer.y);
}

void DrumHitLane::mouseUp(const juce::MouseEvent&) { endGesture(true); }

void DrumHitLane::endGesture(bool commit) {
    if (!dragging_)
        return;
    dragging_ = false;
    if (mapping_.onDragEnd)
        mapping_.onDragEnd();
    std::vector<Hit> changed;
    for (size_t i = 0; i < hits_.size() && i < preview_.size(); ++i)
        if (preview_[i] != hits_[i].value)
            changed.push_back({hits_[i].step, preview_[i]});
    if (!commit)
        preview_.clear();
    repaint();
    if (commit && !changed.empty() && onCommit)
        onCommit(changed); // the owner rewrites the notes and hands the lane its hits back
    preview_.clear();
    if (onPreviewChanged)
        onPreviewChanged();
}

//==============================================================================
bool DrumHitLane::keyPressed(const juce::KeyPress& key) {
    // Esc mid-drag drops the ramp (nothing written) instead of reaching the drum machine, which would close.
    if (key == juce::KeyPress::escapeKey && dragging_) {
        endGesture(false);
        return true;
    }
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown() || hits_.empty())
        return false;
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) {
        setFocusedHit(focusedHit_ + (code == juce::KeyPress::rightKey ? 1 : -1));
        if (onHitFocused && focusedHit_ >= 0)
            onHitFocused(hits_[(size_t)focusedHit_].step);
        return true;
    }
    if (code != juce::KeyPress::upKey && code != juce::KeyPress::downKey)
        return false;
    if (focusedHit_ < 0)
        return true;
    const int steps = (mods.isShiftDown() ? spec_.shiftStep : spec_.keyStep) * (code == juce::KeyPress::upKey ? 1 : -1);
    const auto& hit = hits_[(size_t)focusedHit_];
    const int next = reachable(hit, spec_.stepped(hit.value, steps));
    if (next != hit.value && onCommit)
        onCommit({Hit{hit.step, next}});
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    return true;
}

juce::String DrumHitLane::getAccessibilityValueText() const {
    if (focusedHit_ < 0 || focusedHit_ >= static_cast<int>(hits_.size()))
        return rowName_ + ", no hits";
    const auto& hit = hits_[(size_t)focusedHit_];
    const auto where = rowName_ + ", step " + juce::String(hit.step + 1) + ", ";
    const int count = static_cast<int>(hit.cell.blocks.size());
    if (getKind() == DrumLaneKind::Loudness && count > 1)
        return where + juce::String(count) + " hits, " + spec_.word + " " + drumblocks::loudnessList(hit.cell);
    return where + spec_.word + " " + spec_.textOf(hit.value);
}

void DrumHitLane::focusGained(FocusChangeType) {
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void DrumHitLane::focusLost(FocusChangeType) { repaint(); }

std::unique_ptr<juce::AccessibilityHandler> DrumHitLane::createAccessibilityHandler() {
    return makeValueTextHandler(*this, [this] { return getAccessibilityValueText(); });
}

} // namespace synth::ui
