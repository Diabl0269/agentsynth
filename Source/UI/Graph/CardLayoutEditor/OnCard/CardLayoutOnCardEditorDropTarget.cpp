// CardLayoutOnCardEditorDropTarget.cpp -- where a dragged control would land: the one lit slot and its dashed frame,
// the chip that names it, the dim over the groups that are not the target, and the empty group's own slot.
// docs/layout/edit-layout-drop-target.md.
#include "CardLayoutOnCardEditor.h"
#include "OnCardCells.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {

constexpr double kDropFadeMs = 120.0; // the dim and the slot ease in and out like the hide area
constexpr float kDimAlpha = 0.55f;    // how far a group that is not the target gives way
constexpr float kSlotWash = 0.10f;
constexpr int kSlotGrow = 2; // the dashed frame stands this far outside the control's own cell
constexpr int kChipGap = 2;

} // namespace

// A stacked group takes a dim when it is one a control can be dropped on.
bool CardLayoutOnCardEditor::sectionTakesDims(int section) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr || section < 0 || section >= (int)body->getPlan().sections.size())
        return false;
    const auto& s = body->getPlan().sections[(size_t)section];
    return s.visible && !s.footer && s.tabGroup < 0 && !s.mode && !s.row;
}

// The group whose slot is lit: the one the dragged control would land in; none below the card (the hide area is lit
// then) and none outside a drag.
int CardLayoutOnCardEditor::litSection() const {
    if (!drag_.moving || drag_.hiding || drag_.cell < 0 || drag_.cell >= (int)cells_.size())
        return -1;
    return drag_.target;
}

int CardLayoutOnCardEditor::sectionCount() const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    return body != nullptr ? (int)body->getPlan().sections.size() : 0;
}

int CardLayoutOnCardEditor::getLitSlotCountForTest() const {
    if (!drag_.moving)
        return 0;
    if (drag_.hiding)
        return hideZone_.isActive() ? 1 : 0;
    return slot_.isEmpty() ? 0 : 1;
}

int CardLayoutOnCardEditor::getDimmedSectionCountForTest() const {
    if (dragFade_ <= 0.0f)
        return 0;
    int n = 0;
    for (int i = 0; i < sectionCount(); ++i)
        if (sectionTakesDims(i) && i != litSection())
            ++n;
    return n;
}

int CardLayoutOnCardEditor::getUndimmedSectionCountForTest() const {
    int n = 0;
    for (int i = 0; i < sectionCount(); ++i)
        if (sectionTakesDims(i) && (dragFade_ <= 0.0f || i == litSection()))
            ++n;
    return n;
}

// "Stages, line 2": the group's title (its display name when it has none) and the row the slot is on, counted
// among the group's cells as the drop would leave them. A slot on a row of its own below the others is a new line.
juce::String CardLayoutOnCardEditor::slotNameFor(int section, juce::Rectangle<int> slot) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr || section < 0 || section >= (int)body->getPlan().sections.size())
        return {};
    const auto& s = body->getPlan().sections[(size_t)section];
    CardSection named;
    named.id = s.id;
    named.title = s.title;
    std::vector<juce::Rectangle<int>> rects;
    for (int i : cellsOfSection(section))
        if (i != drag_.cell)
            rects.push_back(placedRect(drag_.placed, i, drag_.baseline[(size_t)i]));
    rects.push_back(slot);
    int line = 1;
    const auto rows = oncard::rowsOf(rects);
    for (int r = 0; r < (int)rows.size(); ++r)
        for (int index : rows[(size_t)r])
            if (index == (int)rects.size() - 1)
                line = r + 1;
    return cardSectionDisplayName(named) + ", line " + juce::String(line);
}

// The slot the drop now plans, and its chip. Called after every preview.
void CardLayoutOnCardEditor::updateDropSlot() {
    const bool laneDrag = drag_.cell >= 0 && drag_.cell < (int)cells_.size() && cells_[(size_t)drag_.cell].lane;
    const bool lit = drag_.moving && !drag_.hiding && !drag_.droppedRect.isEmpty() && !drag_.lane.nudging &&
                     (laneDrag ? drag_.lane.valid : sectionTakesDims(drag_.target));
    const auto slot = lit ? drag_.droppedRect : juce::Rectangle<int>();
    const auto name = !lit ? juce::String() : laneDrag ? drag_.lane.chip : slotNameFor(drag_.target, slot);
    if (slot != slot_ || name != slotName_) {
        slot_ = slot;
        slotName_ = name;
        fadingSlot_ = lit ? dropFrameFor(slot) : slot;
        if (lit)
            coverKey_ = cells_[(size_t)drag_.cell].key;
        placeDropChip();
        applyDropFade();
        repaint();
    }
}

// The frame is drawn exactly where the dragged control's own outline stood, which hugs the control and so keeps the
// same clear room from its neighbours' outlines as at rest. A slot of another size (a control going to a group that
// sizes it differently) takes the slot itself, a little grown.
juce::Rectangle<int> CardLayoutOnCardEditor::dropFrameFor(juce::Rectangle<int> slot) const {
    if (drag_.cell >= 0 && drag_.cell < (int)cells_.size())
        if (const auto* outline = getOutlineForTest(cells_[(size_t)drag_.cell].key);
            outline != nullptr && cells_[(size_t)drag_.cell].rect.getWidth() == slot.getWidth() &&
            cells_[(size_t)drag_.cell].rect.getHeight() == slot.getHeight()) {
            const auto area = outline->getOutlineArea().translated((float)outline->getX(), (float)outline->getY());
            return area
                .translated((float)(slot.getX() - cells_[(size_t)drag_.cell].rect.getX()),
                            (float)(slot.getY() - cells_[(size_t)drag_.cell].rect.getY()))
                .toNearestInt();
        }
    return slot.expanded(kSlotGrow);
}

// The chip sits on the slot's top edge, right-aligned, or under it when the card's top is too near; never past either
// side of the card, where it would be clipped.
void CardLayoutOnCardEditor::placeDropChip() {
    if (slot_.isEmpty())
        return;
    dropChip_.setText(slotName_);
    const auto frame = fadingSlot_;
    const int width = dropChip_.preferredWidth();
    int y = frame.getY() - CardLayoutDropChip::kHeight - kChipGap;
    if (y < cardArea().getY())
        y = frame.getBottom() + kChipGap;
    const int x = std::max(cardArea().getX() + 2, std::min(frame.getRight(), cardArea().getRight() - 2) - width);
    dropChip_.setBounds(x, y, width, CardLayoutDropChip::kHeight);
}

// The chip, the frame and the lifted control's own outline follow one fade: the frame and chip come in as the outline
// they replace goes out, and the other way round. The chip is a child kept in front, so nothing paints over it.
void CardLayoutOnCardEditor::applyDropFade() {
    const bool shown = !fadingSlot_.isEmpty() && dragFade_ > 0.0f;
    dropChip_.setAlpha(dragFade_);
    dropChip_.setVisible(shown);
    if (shown)
        dropChip_.toFront(false);
    if (auto* outline = getOutlineForTest(coverKey_))
        outline->setFrameCover(shown ? dragFade_ : 0.0f);
}

// The dim and the slot fade in when a drag begins and out when it ends or is cancelled: each thing returns the way it
// came. Reduce Motion, Animations Off and an editor not on screen land at once.
void CardLayoutOnCardEditor::showDropTarget(bool shown) {
    dragFadePump_.stop();
    dragFadeFrom_ = dragFade_;
    const float to = shown ? 1.0f : 0.0f;
    // The frame and chip stay where they were while they fade out (fadingSlot_); a new drag starts with neither.
    slot_ = {};
    slotName_ = {};
    if (shown)
        fadingSlot_ = {};
    if (prefersReducedMotion() || animationsOff() || !canAnimate() || dragFadeFrom_ == to) {
        dragFade_ = to;
        applyDropFade();
        repaint();
        return;
    }
    dragFadeTo_ = to;
    const auto start = juce::Time::getMillisecondCounterHiRes();
    dragFadePump_.run(
        kDropFadeMs,
        [this, start] {
            applyDragFadeFrame(
                (float)juce::jlimit(0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - start) / kDropFadeMs));
        },
        [this] { applyDragFadeFrame(1.0f); });
}

// The dim, the slot and its chip at progress `t` (0..1) of the fade in flight.
void CardLayoutOnCardEditor::applyDragFadeFrame(float t) {
    const float eased = dragFadeTo_ > dragFadeFrom_ ? easeOutCubic(t) : easeInCubic(t);
    dragFade_ = dragFadeFrom_ + (dragFadeTo_ - dragFadeFrom_) * eased;
    applyDropFade();
    repaint();
}

// The room a group that lost its last control keeps under its title, drawn as a quiet dashed slot with a hint.
std::vector<juce::Rectangle<int>> CardLayoutOnCardEditor::getEmptySlotsForTest() const {
    std::vector<juce::Rectangle<int>> slots;
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return slots;
    const auto g = card_->bodyGeometry();
    for (const auto& s : body->getPlan().sections)
        if (s.visible && s.isEmptyTitled())
            slots.emplace_back(g.contentX, s.cellTop, g.contentW, cardbody::kRowHeight);
    return slots;
}

void CardLayoutOnCardEditor::paintEmptySlots(juce::Graphics& g) const {
    const auto& theme = synth::theme::themeOf(*this);
    const float dashes[] = {4.0f, 3.0f};
    for (const auto& slot : getEmptySlotsForTest()) {
        const auto area = slot.toFloat().reduced(1.0f);
        juce::Path outline, dashed;
        outline.addRoundedRectangle(area, theme.metrics.cornerRadius);
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour(theme.colors.textMuted);
        g.fillPath(dashed);
        g.setFont(juce::Font(juce::FontOptions(theme.type.label)));
        g.drawText("Drop a control here", slot, juce::Justification::centred);
    }
}

void CardLayoutOnCardEditor::paintDropTarget(juce::Graphics& g) const {
    if (dragFade_ <= 0.0f)
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return;
    const int lit = litSection();
    g.setColour(theme.colors.surface.withAlpha(kDimAlpha * dragFade_));
    for (int i = 0; i < (int)body->getPlan().sections.size(); ++i)
        if (sectionTakesDims(i) && i != lit)
            g.fillRoundedRectangle(sectionArea(i).toFloat().reduced(2.0f), theme.metrics.cornerRadius);
    if (fadingSlot_.isEmpty())
        return;
    const auto frame = fadingSlot_.toFloat();
    g.setColour(theme.colors.accent.withAlpha(kSlotWash * dragFade_));
    g.fillRoundedRectangle(frame, theme.metrics.cornerRadius);
    juce::Path outline;
    outline.addRoundedRectangle(frame.reduced(0.75f), theme.metrics.cornerRadius);
    juce::Path dashed;
    const float dashes[] = {4.0f, 3.0f};
    juce::PathStrokeType(1.5f).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(theme.colors.accent.withAlpha(dragFade_));
    g.fillPath(dashed);
}

} // namespace synth::ui
