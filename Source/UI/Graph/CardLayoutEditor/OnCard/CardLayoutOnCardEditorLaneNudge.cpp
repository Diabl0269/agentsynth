// CardLayoutOnCardEditorLaneNudge.cpp -- a lane control moved a few pixels inside its cell: by Shift+drag (live under
// the pointer) or by Shift+Alt+arrows (written once the keys settle). The offset is cut to what the cell can give
// without coming near its neighbours (clampLaneNudge), shown as a badge and a dotted limit box, and stored as ONE
// write. docs/layout/module-card-layout.md#lane-presentation.
#include "CardLayoutOnCardEditor.h"
#include "OnCardLaneMove.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cstdlib>
#include <utility>

namespace synth::ui {

namespace {

constexpr int kBigStep = 4; // a key of a batch nudges this much once the batch has taken kFineKeys presses
constexpr int kFineKeys = 3;
constexpr int kBadgeGap = 2;
constexpr double kMarksFadeMs = 120.0;

// "3 px right, 1 px up", or "" for no offset.
juce::String sentenceOf(juce::Point<int> nudge) {
    juce::StringArray parts;
    if (nudge.x != 0)
        parts.add(juce::String(std::abs(nudge.x)) + " px " + (nudge.x > 0 ? "right" : "left"));
    if (nudge.y != 0)
        parts.add(juce::String(std::abs(nudge.y)) + " px " + (nudge.y > 0 ? "down" : "up"));
    return parts.joinIntoString(", ");
}

} // namespace

// The pointer carries the offset it began with by how far it has moved, cut to the cell's slack: the control is under
// the pointer until it reaches a limit, and no slot changes.
void CardLayoutOnCardEditor::dragLaneNudge(juce::Point<int> pointer) {
    const auto view = laneViewNow();
    const auto* cell = laneCellFor(view, cells_[(size_t)drag_.cell].key);
    if (cell == nullptr)
        return;
    const auto want = drag_.lane.startNudge + (pointer - drag_.pressPoint);
    drag_.lane.nudge = cardbody::clampLaneNudge(cell->slack, want);
    const auto moved = drag_.lane.nudge - drag_.lane.startNudge;
    moveCellTo(drag_.cell, drag_.baseline[(size_t)drag_.cell].translated(moved.x, moved.y));
    showLaneMarks(cells_[(size_t)drag_.cell].key, drag_.lane.nudge);
    repaint();
}

// The release: the nudge is stored (or, at zero, cleared) as one write; nothing changed writes nothing.
void CardLayoutOnCardEditor::commitLaneNudge(int cell, juce::Rectangle<int> start, juce::Point<int> nudge,
                                             bool announceIt) {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr || cell < 0 || cell >= (int)cells_.size() || closed_)
        return;
    const auto key = cells_[(size_t)cell].key;
    const auto caption = cells_[(size_t)cell].caption;
    const auto layout =
        nudgeLaneItem(body->explicitLayout(), body->getPlan(), key, cells_[(size_t)cell].section, nudge);
    if (!layout) {
        moveCellTo(cell, start);
        refreshLaneMarks();
        return;
    }
    marksKey_ = key;
    writeLayout(*layout);
    if (announceIt) {
        const auto sentence = sentenceOf(nudge);
        announce(sentence.isEmpty() ? caption + " back at its slot" : caption + " nudged " + sentence);
    }
}

// A key moves the control at once, under the key; the write waits for the keys to stop. Every key of a batch is 1 px,
// then each is kBigStep once the batch is a held arrow.
void CardLayoutOnCardEditor::nudgeLaneByKey(const juce::String& key, int dx, int dy) {
    if (laneNudge_.key != key) {
        flushNudge();
        const auto view = laneViewNow();
        const auto* cell = laneCellFor(view, key);
        const int index = indexOfCell(key);
        if (cell == nullptr || index < 0)
            return;
        const auto stored = cell->rect.getPosition() - cell->packed.getPosition();
        laneNudge_ = {key, cells_[(size_t)index].rect, stored, stored, 0};
    }
    const int index = indexOfCell(key);
    const auto view = laneViewNow();
    const auto* cell = laneCellFor(view, key);
    if (index < 0 || cell == nullptr)
        return;
    const int step = ++laneNudge_.presses > kFineKeys ? kBigStep : 1;
    const auto next = cardbody::clampLaneNudge(cell->slack, laneNudge_.nudge + juce::Point<int>(dx * step, dy * step));
    startTimer(kNudgeSettleMs);
    if (next == laneNudge_.nudge) {
        announce("No room to nudge");
        return;
    }
    laneNudge_.nudge = next;
    const auto moved = next - laneNudge_.startNudge;
    moveCellTo(index, laneNudge_.startRect.translated(moved.x, moved.y));
    showLaneMarks(key, next);
    const auto sentence = sentenceOf(next);
    announce(cells_[(size_t)index].caption + (sentence.isEmpty() ? " back at its slot" : " nudged " + sentence));
}

void CardLayoutOnCardEditor::flushLaneNudge() {
    if (laneNudge_.key.isEmpty())
        return;
    const auto pending = std::exchange(laneNudge_, {});
    if (const int cell = indexOfCell(pending.key); cell >= 0)
        commitLaneNudge(cell, pending.startRect, pending.nudge, false);
}

// Shift+Alt+0 or a double-click on the badge: the control back at its packed place, as one write.
void CardLayoutOnCardEditor::resetLaneNudgeOf(const juce::String& key) {
    flushNudge();
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    const int cell = indexOfCell(key);
    if (body == nullptr || cell < 0 || closed_)
        return;
    const auto caption = cells_[(size_t)cell].caption;
    const auto layout = resetLaneNudge(body->explicitLayout(), body->getPlan(), key, cells_[(size_t)cell].section);
    if (!layout) {
        clearLaneMarks();
        announce(caption + " is already at its slot");
        return;
    }
    marksKey_ = key;
    writeLayout(*layout);
    announce(caption + " back at its slot");
}

// The badge and the dotted limit box of `key`: its offset (`live` while it is being nudged, else the stored one; none
// shown when that is zero), over the cell, and the box its offset stays within around the cell's packed place.
void CardLayoutOnCardEditor::showLaneMarks(const juce::String& key, std::optional<juce::Point<int>> live) {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    const int index = indexOfCell(key);
    const auto view = laneViewNow();
    const auto* cell = laneCellFor(view, key);
    if (body == nullptr || index < 0 || cell == nullptr) {
        clearLaneMarks();
        return;
    }
    const auto nudge = live.value_or(cell->rect.getPosition() - cell->packed.getPosition());
    if (!live.has_value() && nudge == juce::Point<int>()) {
        clearLaneMarks();
        return;
    }
    marksKey_ = key;
    const auto& slack = cell->slack;
    const int gridTop = body->getPlan().sections[(size_t)cells_[(size_t)index].section].cellTop - view.titleBand;
    const auto packed = cell->packed.translated(0, gridTop);
    const auto reach = [](int room) { return std::min(room, cardbody::kLaneNudgeMax); };
    marksLimit_ = juce::Rectangle<int>::leftTopRightBottom(
        packed.getX() - reach(slack.left), packed.getY() - reach(slack.up), packed.getRight() + reach(slack.right),
        packed.getBottom() + reach(slack.down));
    laneBadge_.setNudge(nudge);
    const int width = laneBadge_.preferredWidth();
    int y = marksLimit_.getY() - CardLayoutNudgeBadge::kHeight - kBadgeGap;
    if (y < 0)
        y = marksLimit_.getBottom() + kBadgeGap;
    const int x = juce::jlimit(0, std::max(0, getWidth() - width), cells_[(size_t)index].rect.getCentreX() - width / 2);
    laneBadge_.setBounds(x, y, width, CardLayoutNudgeBadge::kHeight);
    paintedLimit_ = marksLimit_;
    laneBadge_.toFront(false);
    fadeLaneMarks(1.0f);
    repaint();
}

void CardLayoutOnCardEditor::refreshLaneMarks() {
    if (!marksKey_.isEmpty())
        showLaneMarks(marksKey_);
}

void CardLayoutOnCardEditor::clearLaneMarks() {
    marksKey_ = {};
    marksLimit_ = {};
    fadeLaneMarks(0.0f);
    repaint();
}

void CardLayoutOnCardEditor::fadeLaneMarks(float target) {
    const bool still = prefersReducedMotion() || animationsOff() || !canAnimate() || closing_ || closed_;
    if (marksTarget_ == target && !still)
        return; // already there, or on its way
    marksTarget_ = target;
    marksPump_.stop();
    marksFrom_ = marksFade_;
    if (still || marksFrom_ == target) {
        applyMarksFade(target);
        return;
    }
    laneBadge_.setVisible(true);
    laneBadge_.setAlpha(marksFrom_);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    marksPump_.run(
        kMarksFadeMs,
        [this, start] {
            applyMarksFadeFrame(
                (float)juce::jlimit(0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - start) / kMarksFadeMs));
        },
        [this] { applyMarksFade(marksTarget_); });
}

// The marks at progress `t` (0..1) of the fade in flight.
void CardLayoutOnCardEditor::applyMarksFadeFrame(float t) {
    const float eased = marksTarget_ > marksFrom_ ? easeOutCubic(t) : easeInCubic(t);
    applyMarksFade(marksFrom_ + (marksTarget_ - marksFrom_) * eased);
}

void CardLayoutOnCardEditor::applyMarksFade(float fade) {
    marksFade_ = fade;
    laneBadge_.setAlpha(fade);
    laneBadge_.setVisible(fade > 0.0f);
    if (fade <= 0.0f)
        paintedLimit_ = {};
    repaint();
}

void CardLayoutOnCardEditor::paintLaneNudgeLimit(juce::Graphics& g) const {
    if (paintedLimit_.isEmpty() || marksFade_ <= 0.0f)
        return;
    const auto& theme = synth::theme::themeOf(*this);
    juce::Path box, dotted;
    box.addRoundedRectangle(paintedLimit_.toFloat().reduced(0.5f), 2.0f);
    const float dots[] = {1.5f, 2.5f};
    juce::PathStrokeType(1.0f).createDashedStroke(dotted, box, dots, 2);
    g.setColour(theme.colors.accent.withAlpha(0.85f * marksFade_));
    g.fillPath(dotted);
}

} // namespace synth::ui
