#include "DrawShapeFlyout.h"

#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeIcons.h"

namespace synth::ui {

// Concern: the flyout's rows, its keyboard and the pick/close path.

class DrawShapeFlyout::Row
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    /** No shape is the Select row: the plain cursor, with the toolbar's Select glyph. */
    Row(std::optional<DrawShape> shape, bool isCurrent, juce::String hint, std::function<void()> onPick,
        std::function<void()> onFocus)
        : shape_(shape)
        , current_(isCurrent)
        , hint_(std::move(hint))
        , onPick_(std::move(onPick))
        , onFocus_(std::move(onFocus)) {
        const juce::String title = shape ? juce::String(drawShapeName(*shape)) + " shape" : juce::String("Select tool");
        setComponentID(shape ? "timelineShapeRow" + juce::String(drawShapeName(*shape))
                             : juce::String("shapeToolRowSelect"));
        setTitle(title);
        setTooltip(formatShortcutHint(title, hint_));
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    const juce::String& getHint() const noexcept { return hint_; }
    void setCurrent(bool current) {
        current_ = current;
        repaint();
    }
    float getHoverForTest() const noexcept { return hover_.value(); }

    void paint(juce::Graphics& g) override {
        const auto& theme = synth::theme::themeOf(*this);
        const auto ink = theme.colors.textPrimary;
        const auto muted = theme.colors.textMuted;
        const auto accent = theme.colors.accent;
        const auto bounds = getLocalBounds().toFloat().reduced(2.0f, 1.0f);
        if (hover_.value() > 0.0f) {
            g.setColour(ink.withAlpha(0.08f * hover_.value()));
            g.fillRoundedRectangle(bounds, 4.0f);
        }
        if (current_) {
            g.setColour(accent.withAlpha(0.22f));
            g.fillRoundedRectangle(bounds, 4.0f);
        }
        auto inner = getLocalBounds().reduced(10, 0);
        paintIcon(g, inner.removeFromLeft(20).toFloat(), ink);
        inner.removeFromLeft(8);
        g.setFont(juce::Font(juce::FontOptions(theme.type.uiFamily, theme.type.label + 1.0f, juce::Font::plain)));
        g.setColour(ink);
        g.drawText(shape_ ? drawShapeName(*shape_) : "Select", inner, juce::Justification::centredLeft, false);
        g.setColour(current_ ? ink : muted); // muted ink on the lit row's tint falls under 4.5:1
        g.drawText(hint_, inner, juce::Justification::centredRight, false);
        paintFocusRing(g, getLocalBounds().toFloat().reduced(1.0f), *this, 4.0f);
    }

    void mouseEnter(const juce::MouseEvent&) override { hover_.setShown(true); }
    void mouseExit(const juce::MouseEvent&) override { hover_.setShown(false); }
    void mouseUp(const juce::MouseEvent& e) override {
        if (getLocalBounds().contains(e.getPosition()) && e.getDistanceFromDragStart() < 6 && onPick_)
            onPick_();
    }
    void focusGained(FocusChangeType) override {
        if (onFocus_)
            onFocus_();
        repaint();
    }
    void focusLost(FocusChangeType) override { repaint(); }

private:
    void paintIcon(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink) {
        if (shape_) {
            paintDrawShapeIcon(g, *shape_, area.withSizeKeepingCentre(20.0f, 20.0f), ink);
            return;
        }
        // The arrow the timeline's Select button draws, already tinted for the theme.
        if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
            if (auto icon = lf->getIcon(synth::theme::Icon::ToolSelect))
                icon->drawWithin(g, area.withSizeKeepingCentre(16.0f, 16.0f), juce::RectanglePlacement::centred, 1.0f);
    }

    std::optional<DrawShape> shape_;
    bool current_;
    juce::String hint_;
    std::function<void()> onPick_;
    std::function<void()> onFocus_;
    FadeAmount hover_{*this};
};

DrawShapeFlyout::DrawShapeFlyout(DrawShape current, HintFn hintFor, std::function<void(DrawShape)> onPick)
    : current_(current)
    , focused_(current)
    , onPick_(std::move(onPick)) {
    setTitle("Draw shapes");
    setComponentID("timelineShapeFlyout");
    for (auto shape : kAllDrawShapes) {
        auto row = std::make_unique<Row>(
            shape, shape == current, hintFor ? hintFor(shape) : juce::String(), [this, shape] { pick(shape); },
            [this, shape] {
                focused_ = shape;
                selectFocused_ = false;
            });
        addAndMakeVisible(*row);
        rows_[(std::size_t)shape] = std::move(row);
    }
    setSize(kWidth, kRowHeight * (int)kAllDrawShapes.size());
}

DrawShapeFlyout::~DrawShapeFlyout() = default;

void DrawShapeFlyout::setSelectRow(SelectRow row) {
    select_ = std::move(row);
    selectRow_ = std::make_unique<Row>(
        std::nullopt, select_.current, select_.hint, [this] { pickSelect(); }, [this] { selectFocused_ = true; });
    addAndMakeVisible(*selectRow_);
    if (select_.current) // only one row is lit, and Select is it
        rows_[(std::size_t)current_]->setCurrent(false);
    setSize(kWidth, kRowHeight * numRows());
}

juce::Component* DrawShapeFlyout::getSelectRow() const noexcept { return selectRow_.get(); }

int DrawShapeFlyout::numRows() const noexcept { return (int)kAllDrawShapes.size() + (selectRow_ != nullptr ? 1 : 0); }

int DrawShapeFlyout::focusedIndex() const noexcept {
    if (selectRow_ == nullptr)
        return (int)focused_;
    return selectFocused_ ? 0 : (int)focused_ + 1;
}

DrawShapeFlyout::Row* DrawShapeFlyout::rowAt(int index) const noexcept {
    if (selectRow_ != nullptr && index-- == 0)
        return selectRow_.get();
    return rows_[(std::size_t)index].get();
}

juce::Component* DrawShapeFlyout::getRow(DrawShape shape) const noexcept { return rows_[(std::size_t)shape].get(); }

juce::String DrawShapeFlyout::getRowTooltip(DrawShape shape) const { return rows_[(std::size_t)shape]->getTooltip(); }

// The panel the rows sit on, from theme tokens like the other popovers' panels (KeyPicker, ModMatrixPicker). It is the
// opaque window colour, not `surface`: Neon's surface is translucent and the call-out's own dark bubble would show
// through it,, which made the rows unreadable in the light theme.
void DrawShapeFlyout::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bounds = getLocalBounds().toFloat();
    const float radius = theme.metrics.cornerRadius;
    g.setColour(synth::theme::windowBackgroundFor(theme));
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(theme.colors.border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), radius, 1.0f);
}

void DrawShapeFlyout::resized() {
    auto area = getLocalBounds();
    if (selectRow_ != nullptr)
        selectRow_->setBounds(area.removeFromTop(kRowHeight));
    for (auto shape : kAllDrawShapes)
        rows_[(std::size_t)shape]->setBounds(area.removeFromTop(kRowHeight));
}

// Closes first (the fade, then the real close a turn later; at once headless), then reports the pick, so the pick
// can never act on a half-closed popup. The callback is copied out because a synchronous close can free this.
void DrawShapeFlyout::pick(DrawShape shape) {
    auto callback = onPick_;
    closeHostingWindow(*this);
    if (callback)
        callback(shape);
}

void DrawShapeFlyout::pickSelect() {
    if (selectRow_ == nullptr)
        return;
    auto callback = select_.onPick;
    closeHostingWindow(*this);
    if (callback)
        callback();
}

void DrawShapeFlyout::pickFocused() {
    if (selectFocused_)
        pickSelect();
    else
        pick(focused_);
}

bool DrawShapeFlyout::pickAtScreenPoint(juce::Point<int> screenPoint) {
    if (selectRow_ != nullptr && selectRow_->getScreenBounds().contains(screenPoint)) {
        pickSelect();
        return true;
    }
    for (auto shape : kAllDrawShapes) {
        if (rows_[(std::size_t)shape]->getScreenBounds().contains(screenPoint)) {
            pick(shape);
            return true;
        }
    }
    return false;
}

void DrawShapeFlyout::moveFocus(int index) {
    const int count = numRows();
    index = (index % count + count) % count;
    const int offset = selectRow_ != nullptr ? 1 : 0;
    selectFocused_ = index < offset;
    if (!selectFocused_)
        focused_ = kAllDrawShapes[(std::size_t)(index - offset)];
    rowAt(index)->grabKeyboardFocus();
    repaint();
}

// A Shift+digit chord, as a keyboard delivers it: the digit itself, or the shifted symbol macOS reports for it.
static bool isShiftDigitChord(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    if (!mods.isShiftDown() || mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        return false;
    const int code = key.getKeyCode();
    const int typed = (int)key.getTextCharacter();
    return (code >= '0' && code <= '9') || (typed >= '0' && typed <= '9') ||
           juce::String("!@#$%^&*()").containsChar((juce::juce_wchar)code);
}

// Decided: while the flyout is open, a chord that matches a draw shape's shortcut (the hint on its row) picks that
// shape through pick(), the one close path; any other Shift+digit chord is consumed and closes through the same
// closeHostingWindow, so the menu is never left open ignoring keys, and the panel's bare-digit tool change never also
// runs.
bool DrawShapeFlyout::keyPressed(const juce::KeyPress& key) {
    const int index = focusedIndex();
    if (key == juce::KeyPress::downKey)
        moveFocus(index + 1);
    else if (key == juce::KeyPress::upKey)
        moveFocus(index - 1);
    else if (key == juce::KeyPress::homeKey)
        moveFocus(0);
    else if (key == juce::KeyPress::endKey)
        moveFocus(numRows() - 1);
    else if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey)
        pickFocused();
    else if (selectRow_ != nullptr && select_.matches && select_.matches(key))
        pickSelect();
    else if (const auto shape = shapeForKey_ ? shapeForKey_(key) : std::nullopt; shape.has_value())
        pick(*shape);
    else if (isShiftDigitChord(key))
        closeHostingWindow(*this);
    else
        return false;
    return true;
}

// Once the callout is showing, keyboard focus lands on the current shape's row. It uses
// current_, not focused_: the callout first hands focus to the top row, which overwrites focused_.
void DrawShapeFlyout::parentHierarchyChanged() {
    if (findParentComponentOfClass<juce::CallOutBox>() == nullptr)
        return;
    juce::Component::SafePointer<DrawShapeFlyout> safe(this);
    juce::MessageManager::callAsync([safe] {
        if (safe != nullptr)
            safe->moveFocus((int)safe->current_ + (safe->selectRow_ != nullptr ? 1 : 0));
    });
}

namespace test_hooks {
std::function<void(std::unique_ptr<DrawShapeFlyout>)>& drawShapeFlyoutHookForTest() {
    static std::function<void(std::unique_ptr<DrawShapeFlyout>)> hook;
    return hook;
}
} // namespace test_hooks

} // namespace synth::ui
