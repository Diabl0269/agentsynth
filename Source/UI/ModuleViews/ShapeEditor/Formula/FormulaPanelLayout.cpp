// FormulaPanelLayout.cpp -- where the "Draw or type" box's parts are, small and grown, and how it moves between the
// two: every part glides from its small place to its big one, and what only the big editor has fades in where it stays.
#include "FormulaPanel.h"
#include "FormulaPanelTable.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"

namespace synth::ui {

namespace {

constexpr int kPad = 10;
constexpr int kGap = 8;
constexpr int kTitleHeight = 18;
constexpr int kPenHeight = 24;
constexpr int kPictureHeight = 120;
constexpr int kHintHeight = 13;
constexpr int kButtonHeight = 22;
constexpr int kUseWidth = 108;

constexpr int kBigPad = 14;
constexpr int kLeftWidth = 214;   // the wavetable's left column
constexpr int kScreenMargin = 70; // the call-out's arrow and shadow, and air

int fieldWidthFor(int panelWidth, bool grown, bool table) {
    return panelWidth - (grown ? 2 * kBigPad + (table ? kLeftWidth + 2 * kGap : 0) : 2 * kPad);
}

} // namespace

juce::Point<int> FormulaPanel::smallSize() const {
    return {kWidth, kHeight + fieldHeight_ - FormulaField::kOneLineHeight};
}

juce::Point<int> FormulaPanel::bigSize() const {
    const juce::Point<int> wanted =
        setup_.target == FormulaTarget::Wavetable ? juce::Point<int>{900, 550} : juce::Point<int>{700, 385};
    return room_.isOrigin() ? wanted
                            : juce::Point<int>{juce::jmax(kWidth, juce::jmin(wanted.x, room_.x)),
                                               juce::jmax(kHeight, juce::jmin(wanted.y, room_.y))};
}

juce::Point<int> FormulaPanel::largestSize() const { return bigSize(); }

void FormulaPanel::setGrown(bool grown) {
    if (grown == grown_)
        return;
    read();
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds())) {
        const auto screen = display->userBounds.toNearestInt();
        room_ = {screen.getWidth() - kScreenMargin, screen.getHeight() - kScreenMargin};
    }
    grown_ = grown;
    if (grown && setup_.target == FormulaTarget::Wavetable) {
        buildTable();
        sketch_.showFrames();
    }
    grow_.setName(grown ? "Back to the small box" : "Grow");
    grow_.setTitle(grow_.getName());
    grow_.setIcon(boxGlyphPath(grown ? BoxGlyph::shrink : BoxGlyph::grow));
    setButtonTooltip(grow_, grown ? "Shrink this editor to the small box" : "Open the big editor");
    show(From::elsewhere);
    fitField();
    glideTo(grown ? 1.0f : 0.0f, fieldHeightWanted_, motionMs(kGrowMs, 0.0));
}

// The box follows the text's lines from where it is now, so typing on never jumps; at once when motion is off or it is
// not on screen yet. The height is asked at the width the field will have.
void FormulaPanel::fitField(bool atOnce) {
    const int width = fieldWidthFor(grown_ ? bigSize().x : kWidth, grown_, setup_.target == FormulaTarget::Wavetable);
    const auto bounds = field_.getBounds();
    field_.setPrefix(grown_ ? 1.0f : 0.0f);
    field_.setSize(width, juce::jmax(FormulaField::kOneLineHeight, bounds.getHeight()));
    const int wanted = field_.idealHeight();
    field_.setPrefix(grownShown_);
    field_.setBounds(bounds);
    if (wanted == fieldHeightWanted_ && !atOnce)
        return;
    fieldHeightWanted_ = wanted;
    glideTo(grown_ ? 1.0f : 0.0f, wanted, atOnce ? 0.0 : motionMs(kFitMs, 0.0));
}

void FormulaPanel::glideTo(float grown, int fieldHeight, double ms) {
    const auto land = [this, grown, fieldHeight] {
        grownShown_ = grown;
        fieldHeight_ = fieldHeight;
        placeAll();
    };
    if (ms <= 0.0 || !isShowing()) {
        size_.stop();
        land();
        return;
    }
    if (!vblank_.has_value())
        vblank_.emplace(this);
    // A glide that is still growing the box keeps its pace when the field's lines change under it.
    if (grownShown_ != grown)
        ms = juce::jmax(ms, kGrowMs);
    size_.start(
        *vblank_, ms, easeOutCubic,
        [this, grown, fieldHeight, grownFrom = grownShown_, heightFrom = (float)fieldHeight_](float t) {
            grownShown_ = lerp(grownFrom, grown, t);
            fieldHeight_ = juce::roundToInt(lerp(heightFrom, (float)fieldHeight, t));
            placeAll();
        },
        land);
}

// A size that did not change still moves the parts inside it.
void FormulaPanel::placeAll() {
    const auto small = smallSize().toFloat(), big = bigSize().toFloat();
    const auto size = small + (big - small) * grownShown_;
    const juce::Rectangle<int> wanted(juce::roundToInt(size.x), juce::roundToInt(size.y));
    if (getLocalBounds() == wanted)
        resized();
    else
        setSize(wanted.getWidth(), wanted.getHeight());
}

void FormulaPanel::addSmallSlots(std::vector<Slot>& slots) const {
    auto area = juce::Rectangle<int>(smallSize().x, smallSize().y).reduced(kPad);
    const auto place = [&slots](const juce::Component& part, juce::Rectangle<int> bounds) {
        for (auto& slot : slots)
            if (slot.part == &part)
                slot.small = bounds;
    };
    auto top = area.removeFromTop(kTitleHeight);
    place(grow_, top.removeFromRight(22));
    top.removeFromRight(kGap);
    place(snap_, top.removeFromRight(22));
    place(title_, top);
    area.removeFromTop(kGap);
    place(pens_, area.removeFromTop(kPenHeight));
    area.removeFromTop(kGap);
    place(picture_, area.removeFromTop(kPictureHeight));
    area.removeFromTop(kGap);
    place(field_, area.removeFromTop(fieldHeight_));
    area.removeFromTop(kGap);
    place(hint_, area.removeFromTop(kHintHeight));
    area.removeFromTop(kGap);
    auto buttons = area.removeFromTop(kButtonHeight);
    place(examples_, buttons.removeFromLeft(80));
    place(use_, buttons.removeFromRight(kUseWidth));
    place(cancel_, buttons.removeFromRight(0)); // opens up between its neighbours as they part
    buttons.removeFromRight(kGap);
    place(save_, buttons.removeFromRight(56));
}

std::vector<FormulaPanel::Slot> FormulaPanel::slotsFor() {
    std::vector<Slot> slots;
    const auto add = [&slots](juce::Component& part, juce::Rectangle<int> bounds, bool onlyBig = false) {
        slots.push_back({&part, bounds, bounds, onlyBig});
    };
    auto area = juce::Rectangle<int>(bigSize().x, bigSize().y).reduced(kBigPad);
    auto top = area.removeFromTop(kTitleHeight);
    add(grow_, top.removeFromRight(22));
    add(title_, top.removeFromLeft(82));
    add(place_, top, true);
    area.removeFromTop(kGap);
    if (table_ != nullptr) {
        const auto left = area.removeFromLeft(kLeftWidth);
        area.removeFromLeft(2 * kGap);
        placeTable(slots, left, area);
    }
    auto pens = area.removeFromTop(kPenHeight);
    if (table_ != nullptr) {
        slots.push_back({&table_->change, {}, pens.removeFromRight(150), true});
        slots.back().small = slots.back().big;
        pens.removeFromRight(kGap);
        add(table_->changeLabel, pens.removeFromRight(46), true);
        pens.removeFromRight(kGap);
    }
    add(grid_, pens.removeFromRight(96), true);
    pens.removeFromRight(4);
    add(snap_, pens.removeFromRight(22));
    pens.removeFromRight(kGap);
    add(pens_, pens.removeFromLeft(juce::jmin(280, pens.getWidth())));
    area.removeFromTop(kGap);

    auto buttons = area.removeFromBottom(kButtonHeight + 2);
    add(examples_, buttons.removeFromLeft(84));
    if (table_ != nullptr) {
        buttons.removeFromLeft(kGap);
        add(table_->load, buttons.removeFromLeft(104), true);
    }
    add(use_, buttons.removeFromRight(kUseWidth + 6));
    buttons.removeFromRight(kGap);
    add(cancel_, buttons.removeFromRight(64), true);
    buttons.removeFromRight(kGap);
    add(save_, buttons.removeFromRight(60));
    area.removeFromBottom(kGap);
    add(hint_, area.removeFromBottom(kHintHeight));
    area.removeFromBottom(kGap);
    add(field_, area.removeFromBottom(fieldHeight_));
    area.removeFromBottom(kGap);
    if (table_ != nullptr) {
        add(table_->harmonics, area.removeFromBottom(juce::jmin(84, area.getHeight() / 3)), true);
        area.removeFromBottom(4);
        auto head = area.removeFromBottom(20);
        add(table_->harmonicsLabel, head.removeFromLeft(80), true);
        add(table_->levelOrPhase, head.removeFromRight(130), true);
        area.removeFromBottom(kGap);
    }
    add(picture_, area);
    // A part only the big box has keeps its distance from the right edge while the box grows, or it would show cut off.
    for (auto& slot : slots)
        if (slot.onlyBig && slot.big.getX() >= smallSize().x)
            slot.small = slot.big.translated(smallSize().x - bigSize().x, 0);
    addSmallSlots(slots);
    return slots;
}

void FormulaPanel::resized() {
    field_.setPrefix(grownShown_);
    for (const auto& slot : slotsFor()) {
        slot.part->setBounds(AnimationDriver::lerpBounds(slot.small, slot.big, grownShown_));
        if (slot.onlyBig) {
            slot.part->setAlpha(grownShown_);
            slot.part->setVisible(grownShown_ > 0.0f);
        }
    }
}

// The box opens with the keys in the formula. A call-out becomes the key window a moment after it is shown.
void FormulaPanel::parentHierarchyChanged() {
    if (!tookKeys_ && getParentComponent() != nullptr)
        takeKeysOnce();
}

void FormulaPanel::takeKeysOnce() {
    const juce::Component::SafePointer<FormulaPanel> safe(this);
    juce::MessageManager::callAsync([safe] {
        if (safe == nullptr || safe->tookKeys_ || !safe->isShowing())
            return;
        safe->tookKeys_ = true;
        safe->field_.grabKeyboardFocus();
        safe->field_.selectAll(); // typing starts a new formula, an arrow key edits this one
    });
}

} // namespace synth::ui
