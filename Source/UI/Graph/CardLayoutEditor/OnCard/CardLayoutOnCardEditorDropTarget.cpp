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
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr || section < 0 || section >= (int)body->getPlan().sections.size())
        return false;
    const auto& s = body->getPlan().sections[(size_t)section];
    return s.visible && !s.inBand && !s.footer && s.tabGroup < 0 && !s.mode && (!s.row || s.flows());
}

// The group whose slot is lit: the one the dragged control would land in; none below the card (the hide area is lit
// then) and none outside a drag.
int CardLayoutOnCardEditor::litSection() const {
    if (!drag_.moving || drag_.hiding || drag_.cell < 0 || drag_.cell >= (int)cells_.size())
        return -1;
    return drag_.target;
}

int CardLayoutOnCardEditor::sectionCount() const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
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

// "Stages": the group's title (its display name when it has none). No row number: a control is placed by eye, and the
// lit slot shows where.
juce::String CardLayoutOnCardEditor::slotNameFor(int section) const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr || section < 0 || section >= (int)body->getPlan().sections.size())
        return {};
    const auto& s = body->getPlan().sections[(size_t)section];
    CardSection named;
    named.id = s.id;
    named.title = s.title;
    return cardSectionDisplayName(named);
}

// The slot the drop now plans, and its chip. Called after every preview.
void CardLayoutOnCardEditor::updateDropSlot() {
    const bool laneDrag = drag_.cell >= 0 && drag_.cell < (int)cells_.size() && cells_[(size_t)drag_.cell].lane;
    const bool lit = drag_.moving && !drag_.hiding && !drag_.droppedRect.isEmpty() && !drag_.lane.nudging &&
                     (laneDrag ? drag_.lane.valid : sectionTakesDims(drag_.target));
    const auto slot = lit ? drag_.droppedRect : juce::Rectangle<int>();
    const auto name = !lit ? juce::String() : laneDrag ? drag_.lane.chip : slotNameFor(drag_.target);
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
            const auto area =
                outline->getOutlineArea().translated((float)outline->getX(), (float)(outline->getY() - kTabRoom));
            return area
                .translated((float)(slot.getX() - cells_[(size_t)drag_.cell].rect.getX()),
                            (float)(slot.getY() - cells_[(size_t)drag_.cell].rect.getY()))
                .toNearestInt();
        }
    return slot.expanded(kSlotGrow);
}

// The value box and caption words of every control but the held one, where the preview is taking them.
std::vector<juce::Rectangle<int>> CardLayoutOnCardEditor::readoutRects() const {
    std::vector<juce::Rectangle<int>> out;
    for (int i = 0; i < (int)cells_.size(); ++i) {
        if (i == drag_.cell)
            continue;
        const auto& cell = cells_[(size_t)i];
        const auto at = (i < (int)drag_.shown.size() ? drag_.shown[(size_t)i] : cell.rect).getPosition();
        // A knob or fader draws in less than its bounds; a pill or a box is its own value from edge to edge.
        const bool slider = dynamic_cast<juce::Slider*>(cell.widget.getComponent()) != nullptr;
        for (const auto& part : {slider ? cell.widgetInk : cell.widgetRel.toFloat(), cell.captionText})
            if (!part.isEmpty())
                out.push_back(part.translated((float)at.x, (float)at.y).getSmallestIntegerContainer());
    }
    return out;
}

// The chip wants the slot's top edge, right-aligned, or under it when the card's top is too near; it moves to the
// nearest place from there that hides no other control's value or caption, and never past either side of the card.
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
    auto taken = readoutRects();
    const auto readouts = taken;
    taken.push_back(frame);
    const auto area = cardArea().reduced(2, 0);
    const auto spot = CardLayoutDropChip::clearSpot({x, y, width, CardLayoutDropChip::kHeight}, area, taken);
    dropChip_.setCoversControl(
        std::any_of(readouts.begin(), readouts.end(), [&spot](const auto& box) { return box.intersects(spot); }));
    dropChip_.setBounds(toOverlay(spot));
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
    dragFadePump_.runElapsed(
        kDropFadeMs,
        [this](double elapsed) { applyDragFadeFrame((float)juce::jlimit(0.0, 1.0, elapsed / kDropFadeMs)); },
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
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr)
        return slots;
    const auto g = surface()->bodyGeometry();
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
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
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
