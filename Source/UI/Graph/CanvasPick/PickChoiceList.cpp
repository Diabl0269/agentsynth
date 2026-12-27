// PickChoiceList.cpp -- the list's rows, keys and its growing out of the pointer.

#include "PickChoiceList.h"

#include "UI/Graph/ModDot/ModDotPalette.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {
constexpr int kMargin = synth::theme::kPopoverShadowReach;
constexpr int kOffsetX = 5, kOffsetY = 18; // from the pointer to the panel's corner
constexpr int kRowPad = 8, kGap = 8, kDot = 9;
constexpr float kPanelRadius = 8.0f, kRowRadius = 5.0f;
constexpr float kFont = 12.0f;
constexpr float kGrowFrom = 0.9f; // the size it grows from, about the corner by the pointer
} // namespace

class PickChoiceList::Row final : public juce::Button {
public:
    Row(PickChoiceList& owner, int index, const PickChoice& choice)
        : juce::Button(choice.name)
        , owner_(owner)
        , index_(index)
        , connected_(choice.connected) {
        setTitle(connected_ ? choice.name + ", connected" : choice.name);
        setTooltip(connected_ ? "Already connected" : "Connect " + choice.name);
        setComponentID("pickChoice:" + choice.name);
        setEnabled(!connected_);
        setWantsKeyboardFocus(false); // the list holds the keys and moves the highlight
        setMouseClickGrabsKeyboardFocus(false);
        onClick = [this] { owner_.choose(index_); };
    }

    void mouseEnter(const juce::MouseEvent& e) override {
        juce::Button::mouseEnter(e);
        if (!connected_)
            owner_.highlight(index_);
    }

    void paintButton(juce::Graphics& g, bool, bool) override {
        const auto p = modDotPaletteFor(*this);
        const auto area = getLocalBounds().toFloat();
        if (owner_.highlighted_ == index_) {
            g.setColour(p.accent.withAlpha(0.2f));
            g.fillRoundedRectangle(area, kRowRadius);
            g.setColour(p.accent);
            g.drawRoundedRectangle(area.reduced(0.75f), kRowRadius, 1.5f);
        }
        auto r = getLocalBounds().reduced(kRowPad, 0);
        g.setColour(connected_ ? p.disabled : p.accent);
        g.fillEllipse(r.removeFromLeft(kDot).withSizeKeepingCentre(kDot, kDot).toFloat());
        r.removeFromLeft(kGap);
        g.setFont(juce::Font(juce::FontOptions(kFont)));
        if (connected_) {
            g.setColour(p.muted);
            g.drawText("Connected", r.removeFromRight(64), juce::Justification::centredRight, false);
        }
        g.setColour(connected_ ? p.muted : p.text);
        g.drawText(getButtonText(), r, juce::Justification::centredLeft, true);
    }

private:
    PickChoiceList& owner_;
    const int index_;
    const bool connected_;
};

PickChoiceList::PickChoiceList(const juce::String& header, std::vector<PickChoice> choices)
    : header_(header)
    , choices_(std::move(choices)) {
    setComponentID("pickChoiceList");
    setTitle(header_);
    setWantsKeyboardFocus(true);
    synth::theme::markPopoverSurface(*this);
    viewport_.setViewedComponent(&holder_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(8);
    viewport_.setWantsKeyboardFocus(false);
    addAndMakeVisible(viewport_);
    for (int i = 0; i < (int)choices_.size(); ++i) {
        rows_.push_back(std::make_unique<Row>(*this, i, choices_[(size_t)i]));
        holder_.addAndMakeVisible(*rows_.back());
    }
    fade_.onFrame = [this] { applyFrame(); };
}

PickChoiceList::~PickChoiceList() {
    if (listening_)
        juce::Desktop::getInstance().removeGlobalMouseListener(this);
}

juce::Button& PickChoiceList::row(int index) { return *rows_[(size_t)index]; }

juce::Rectangle<int> PickChoiceList::panelArea() const { return getLocalBounds().reduced(kMargin); }

void PickChoiceList::showAt(juce::Component& parent, juce::Point<int> at, bool closeOnPressOutside) {
    returnFocus_ = juce::Component::getCurrentlyFocusedComponent();
    parent.addAndMakeVisible(*this);
    const int full = 2 * kPad + kRowHeight * (1 + (int)rows_.size());
    const auto panel =
        juce::Rectangle<int>(at.x + kOffsetX, at.y + kOffsetY, kWidth, juce::jmin(full, parent.getHeight()))
            .constrainedWithin(parent.getLocalBounds());
    setBounds(panel.expanded(kMargin));
    toFront(false);
    fade_.setShown(true);
    applyFrame();
    step(-1, 1);
    grabKeyboardFocus();
    if (closeOnPressOutside && !listening_) {
        juce::Desktop::getInstance().addGlobalMouseListener(this);
        listening_ = true;
    }
}

// Grows out of the corner by the pointer as it fades in, and back into it; Reduce Motion is the fade alone.
void PickChoiceList::applyFrame() {
    const float v = fade_.value();
    setAlpha(v);
    if (prefersReducedMotion() || v >= 1.0f) {
        setTransform({});
        return;
    }
    const auto corner = (getPosition() + panelArea().getPosition()).toFloat();
    const float scale = kGrowFrom + (1.0f - kGrowFrom) * v;
    setTransform(juce::AffineTransform::scale(scale, scale, corner.x, corner.y));
}

void PickChoiceList::dismiss() {
    if (closing_)
        return;
    closing_ = true;
    setInterceptsMouseClicks(false, false);
    if (hasKeyboardFocus(true)) {
        if (returnFocus_ != nullptr && returnFocus_->isShowing())
            returnFocus_->grabKeyboardFocus();
        else
            giveAwayKeyboardFocus();
    }
    const auto leave = [this] {
        if (auto* parent = getParentComponent())
            parent->removeChildComponent(this);
    };
    fade_.onSettled = leave;
    fade_.setShown(false);
    if (!fade_.isFading())
        leave();
}

void PickChoiceList::highlight(int index) {
    if (highlighted_ == index)
        return;
    highlighted_ = index;
    for (auto& r : rows_)
        r->repaint();
    if (index < 0)
        return;
    const auto area = rows_[(size_t)index]->getBounds();
    const auto view = viewport_.getViewArea();
    if (area.getY() < view.getY())
        viewport_.setViewPosition(0, area.getY());
    else if (area.getBottom() > view.getBottom())
        viewport_.setViewPosition(0, area.getBottom() - view.getHeight());
}

// The next row that can be chosen, `direction` from `from`; stays put at the ends.
void PickChoiceList::step(int from, int direction) {
    for (int i = from + direction; i >= 0 && i < (int)choices_.size(); i += direction)
        if (!choices_[(size_t)i].connected) {
            highlight(i);
            juce::AccessibilityHandler::postAnnouncement(choices_[(size_t)i].name,
                                                         juce::AccessibilityHandler::AnnouncementPriority::medium);
            return;
        }
}

void PickChoiceList::choose(int index) {
    if (closing_ || index < 0 || index >= (int)choices_.size() || choices_[(size_t)index].connected)
        return;
    const auto pick = onPick; // the pick may end whatever owns this list
    dismiss();
    if (pick)
        pick(index);
}

bool PickChoiceList::handleKey(const juce::KeyPress& key) {
    if (closing_)
        return false;
    if (key == juce::KeyPress::escapeKey)
        dismiss();
    else if (key.isKeyCode(juce::KeyPress::upKey))
        step(highlighted_ < 0 ? (int)choices_.size() : highlighted_, -1);
    else if (key.isKeyCode(juce::KeyPress::downKey))
        step(highlighted_, 1);
    else if (key.isKeyCode(juce::KeyPress::homeKey))
        step(-1, 1);
    else if (key.isKeyCode(juce::KeyPress::endKey))
        step((int)choices_.size(), -1);
    else if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey)
        choose(highlighted_);
    else
        // Left, Right, Tab and the page keys would walk the canvas behind the list; a shortcut goes on to the app.
        return !key.getModifiers().isAnyModifierKeyDown() &&
               (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::rightKey) ||
                key.isKeyCode(juce::KeyPress::tabKey) || key.isKeyCode(juce::KeyPress::pageUpKey) ||
                key.isKeyCode(juce::KeyPress::pageDownKey));
    return true;
}

bool PickChoiceList::hitTest(int x, int y) { return panelArea().contains(x, y); }

void PickChoiceList::mouseDown(const juce::MouseEvent& e) {
    if (listening_ && e.eventComponent != nullptr && e.eventComponent != this && !isParentOf(e.eventComponent))
        dismiss();
}

void PickChoiceList::resized() {
    shadow_ = {};
    auto area = panelArea().reduced(kPad);
    area.removeFromTop(kRowHeight);
    viewport_.setBounds(area);
    const int content = kRowHeight * (int)rows_.size();
    const int width = area.getWidth() - (content > area.getHeight() ? viewport_.getScrollBarThickness() : 0);
    holder_.setSize(width, content);
    for (int i = 0; i < (int)rows_.size(); ++i)
        rows_[(size_t)i]->setBounds(0, i * kRowHeight, width, kRowHeight);
}

void PickChoiceList::paint(juce::Graphics& g) {
    juce::Path outline;
    outline.addRoundedRectangle(panelArea().toFloat(), kPanelRadius);
    if (shadow_.isNull()) { // kept: the grow repaints the list every frame
        shadow_ = juce::Image(juce::Image::ARGB, juce::jmax(1, getWidth()), juce::jmax(1, getHeight()), true);
        juce::Graphics sg(shadow_);
        synth::theme::drawPopoverShadow(sg, outline);
    }
    g.drawImageAt(shadow_, 0, 0);
    synth::theme::paintPopoverPanel(g, outline, synth::theme::themeOf(*this));
    g.setColour(modDotPaletteFor(*this).text);
    g.setFont(juce::Font(juce::FontOptions(kFont, juce::Font::bold)));
    g.drawText(header_, panelArea().reduced(kPad).removeFromTop(kRowHeight).reduced(kRowPad, 0),
               juce::Justification::centredLeft, true);
}

} // namespace synth::ui
