// StepGridTools.cpp -- the tools row: nine chip buttons with a drawn icon and an optional label. The look is the
// shared chip (paintChip); icons are paths, so they draw the same in a headless build.
#include "StepGridTools.h"
#include "UI/Layout/DragChipImage.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/HearNotes.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <utility>

namespace synth::ui {

using Tool = StepGridTools::Tool;

namespace {

constexpr float kFontHeight = 11.0f;
constexpr int kPadding = 8;
constexpr int kIconSize = 10;
constexpr int kIconGap = 4;
constexpr int kButtonGap = 4;
constexpr int kDragStartPx = 6;

struct ToolInfo {
    const char* label; ///< Empty = icon only.
    const char* tooltip;
};

const ToolInfo& infoOf(Tool tool) {
    static const ToolInfo kInfo[StepGridTools::kToolCount] = {
        {"Randomize", "Randomize notes in the scale"},
        {"", "Shift pattern one step left"},
        {"", "Shift pattern one step right"},
        {"Reverse", "Reverse pattern"},
        {"Double", "Copy the steps into a pattern twice as long"},
        {"", "Move every note up one scale note"},
        {"", "Move every note down one scale note"},
        {"Fit to scale", "Rewrite the notes into the scale"},
        {"Put in the song", "Copy the pattern to a clip at the playhead, or drag this to a place on a track"},
    };
    return kInfo[(int)tool];
}

void strokeArrow(juce::Path& p, juce::Rectangle<float> r, bool toRight) {
    const float y = r.getCentreY();
    const float tip = toRight ? r.getRight() : r.getX();
    const float tail = toRight ? r.getX() : r.getRight();
    const float head = toRight ? -3.0f : 3.0f;
    p.startNewSubPath(tail, y);
    p.lineTo(tip, y);
    p.startNewSubPath(tip + head, y - 3.0f);
    p.lineTo(tip, y);
    p.lineTo(tip + head, y + 3.0f);
}

// Draws the tool's icon in `area` (a kIconSize square).
void paintIcon(juce::Graphics& g, Tool tool, juce::Rectangle<float> area, juce::Colour colour) {
    g.setColour(colour);
    const auto c = area.getCentre();
    juce::Path path;
    switch (tool) {
    case Tool::Randomize: {
        const auto die = area.reduced(0.5f);
        g.drawRoundedRectangle(die, 2.0f, 1.2f);
        for (const float offset : {-2.4f, 0.0f, 2.4f})
            g.fillEllipse(c.x + offset - 1.0f, c.y + offset - 1.0f, 2.0f, 2.0f);
        return;
    }
    case Tool::ShiftLeft:
    case Tool::ShiftRight:
        strokeArrow(path, area, tool == Tool::ShiftRight);
        g.strokePath(path, juce::PathStrokeType(1.2f));
        return;
    case Tool::Up:
    case Tool::Down:
        strokeArrow(path, area, tool == Tool::Down);
        path.applyTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::halfPi, c.x, c.y));
        g.strokePath(path, juce::PathStrokeType(1.2f));
        return;
    case Tool::Reverse:
        strokeArrow(path, area.withTrimmedBottom(5.0f), true);
        strokeArrow(path, area.withTrimmedTop(5.0f), false);
        g.strokePath(path, juce::PathStrokeType(1.2f));
        return;
    case Tool::Double:
        g.setFont(theme::AppLookAndFeel::uiSemiBoldFont(kFontHeight));
        g.drawText("x2", area.expanded(3.0f, 0.0f), juce::Justification::centred);
        return;
    case Tool::FitToScale: {
        // A sharp sign: two slanted verticals, two horizontals.
        for (const float dx : {-1.8f, 1.8f}) {
            path.startNewSubPath(c.x + dx + 0.8f, area.getY() + 0.5f);
            path.lineTo(c.x + dx - 0.8f, area.getBottom() - 0.5f);
        }
        for (const float dy : {-1.8f, 1.8f}) {
            path.startNewSubPath(area.getX() + 0.5f, c.y + dy + 0.7f);
            path.lineTo(area.getRight() - 0.5f, c.y + dy - 0.7f);
        }
        g.strokePath(path, juce::PathStrokeType(1.2f));
        return;
    }
    case Tool::PutInSong: // an arrow down onto a clip
        strokeArrow(path, area.withTrimmedRight(4.0f), true);
        path.applyTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::halfPi, c.x - 2.0f, c.y)
                                .translated(2.0f, -2.0f));
        g.strokePath(path, juce::PathStrokeType(1.2f));
        g.drawRoundedRectangle(area.removeFromBottom(3.0f).reduced(0.5f, 0.0f), 1.0f, 1.2f);
        return;
    }
}

} // namespace

// One chip: fill and border from the theme's chip, the icon in the muted ink, the label in the primary ink, the
// shared focus ring.
class StepGridTools::ToolButton : public juce::Button {
public:
    explicit ToolButton(Tool tool)
        : juce::Button(infoOf(tool).label)
        , tool_(tool) {
        const juce::String tip = infoOf(tool).tooltip;
        setTitle(tip);
        setTooltip(tip);
        setWantsKeyboardFocus(true);
        if (tool == Tool::PutInSong)
            setComponentID("putInSong");
    }

    std::function<juce::var()> dragPayload;

    Tool tool() const noexcept { return tool_; }

    int preferredWidth() const {
        const juce::String label = getButtonText();
        if (label.isEmpty())
            return 2 * kPadding + kIconSize + 2;
        return 2 * kPadding + kIconSize + kIconGap + theme::AppLookAndFeel::uiTextWidth(label, kFontHeight);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        dragged_ = false;
        juce::Button::mouseDown(e);
    }

    // Past a few pixels the press is a drag: the button comes up and its release does nothing. The drag's picture takes
    // the keyboard while it is up, so Esc ends it; the button takes the keys back when it is gone.
    void mouseDrag(const juce::MouseEvent& e) override {
        if (dragged_)
            return;
        auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this);
        if (!dragPayload || container == nullptr || !isEnabled() || !e.mods.isLeftButtonDown() ||
            e.getDistanceFromDragStart() < kDragStartPx) {
            juce::Button::mouseDrag(e);
            return;
        }
        dragged_ = true;
        setState(buttonNormal);
        showDragCursor(*this);
        container->startDragging(dragPayload(), this, makeDragChipImage(*this, infoOf(tool_).label),
                                 true); // the canvas can be in a window of its own
    }

    void mouseUp(const juce::MouseEvent& e) override {
        if (!std::exchange(dragged_, false)) {
            juce::Button::mouseUp(e);
            return;
        }
        endDragCursor(*this);
        setState(buttonNormal);
        juce::MessageManager::callAsync([self = juce::Component::SafePointer<ToolButton>(this)] {
            const auto* focused = juce::Component::getCurrentlyFocusedComponent();
            if (self != nullptr && self->isShowing() && (focused == nullptr || focused->isParentOf(self)))
                self->grabKeyboardFocus();
        });
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const auto& look = theme::themeOf(*this);
        const float alpha = isEnabled() ? 1.0f : theme::AppLookAndFeel::kDisabledControlAlpha;
        theme::ChipState state;
        state.hovered = highlighted && isEnabled();
        state.down = down && isEnabled();
        state.raised = true;
        {
            juce::Graphics::ScopedSaveState save(g);
            g.setOpacity(alpha);
            theme::paintChip(g, getLocalBounds().toFloat(), look, state);
            const juce::String label = getButtonText();
            const int contentWidth =
                label.isEmpty() ? kIconSize
                                : kIconSize + kIconGap + theme::AppLookAndFeel::uiTextWidth(label, kFontHeight);
            const float left = (float)(getWidth() - contentWidth) * 0.5f;
            const juce::Rectangle<float> icon(left, ((float)getHeight() - (float)kIconSize) * 0.5f, (float)kIconSize,
                                              (float)kIconSize);
            paintIcon(g, tool_, icon, look.colors.textMuted.withMultipliedAlpha(alpha));
            if (label.isNotEmpty()) {
                g.setColour(look.colors.textPrimary.withMultipliedAlpha(alpha));
                g.setFont(theme::AppLookAndFeel::uiFont(kFontHeight));
                g.drawText(label,
                           juce::Rectangle<float>(icon.getRight() + (float)kIconGap, 0.0f,
                                                  (float)contentWidth - (float)kIconSize - (float)kIconGap + 2.0f,
                                                  (float)getHeight()),
                           juce::Justification::centredLeft);
            }
        }
        paintFocusRing(g, getLocalBounds().toFloat(), *this, look.metrics.cornerRadiusSmall);
    }

private:
    Tool tool_;
    bool dragged_ = false;
};

StepGridTools::StepGridTools() {
    setTitle("Pattern tools");
    hearNotes_ = std::make_unique<HearNotes>("stepGridHearNotes");
    addAndMakeVisible(hearNotes_->button());
    for (int i = 0; i < kToolCount; ++i) {
        const auto tool = (Tool)i;
        buttons_[(size_t)i] = std::make_unique<ToolButton>(tool);
        auto& button = *buttons_[(size_t)i];
        button.onClick = [this, tool] {
            if (onTool)
                onTool(tool);
        };
        addAndMakeVisible(button);
    }
}

StepGridTools::~StepGridTools() = default;

juce::Button& StepGridTools::getButton(Tool tool) noexcept { return *buttons_[(size_t)tool]; }

const juce::Button& StepGridTools::getButton(Tool tool) const noexcept { return *buttons_[(size_t)tool]; }

juce::String StepGridTools::tooltipFor(Tool tool) { return infoOf(tool).tooltip; }

std::unique_ptr<juce::Button> StepGridTools::makeButton(Tool tool) { return std::make_unique<ToolButton>(tool); }

int StepGridTools::buttonWidth(const juce::Button& button) {
    const auto* tool = dynamic_cast<const ToolButton*>(&button);
    return tool != nullptr ? tool->preferredWidth() : button.getWidth();
}

void StepGridTools::setLabelShown(juce::Button& button, bool shown) {
    if (const auto* tool = dynamic_cast<const ToolButton*>(&button))
        button.setButtonText(shown ? infoOf(tool->tool()).label : "");
}

void StepGridTools::setDragPayload(juce::Button& button, std::function<juce::var()> payload) {
    if (auto* tool = dynamic_cast<ToolButton*>(&button))
        tool->dragPayload = std::move(payload);
}

void StepGridTools::setHearNotesSettings(juce::ApplicationProperties* settings) { hearNotes_->setSettings(settings); }

void StepGridTools::setAvailability(bool canDouble, bool canFit, bool hasNotes) {
    getButton(Tool::Double).setEnabled(canDouble);
    getButton(Tool::FitToScale).setEnabled(canFit);
    auto& putInSong = getButton(Tool::PutInSong);
    if (putInSong.isEnabled() == hasNotes)
        return;
    putInSong.setEnabled(hasNotes);
    putInSong.setTooltip(hasNotes ? tooltipFor(Tool::PutInSong) : juce::String("Add a note first"));
}

// One centred group, vertically centred in the row, 4 px apart: Hear notes first, then the tools in order. A group
// wider than the row shows Reverse, then Double, as icons; one that is still wider starts at 0 (the right end clips) so
// buttons never overlap.
void StepGridTools::resized() {
    for (const auto tool : {Tool::Reverse, Tool::Double})
        setLabelShown(getButton(tool), true);
    const auto widthNow = [this] {
        int total = kButtonHeight;
        for (const auto& button : buttons_)
            total += kButtonGap + button->preferredWidth();
        return total;
    };
    for (const auto tool : {Tool::Reverse, Tool::Double})
        if (widthNow() > getWidth())
            setLabelShown(getButton(tool), false);
    const int total = widthNow();
    int x = juce::jmax(0, (getWidth() - total) / 2);
    const int y = (getHeight() - kButtonHeight) / 2;
    hearNotes_->button().setBounds(x, y, kButtonHeight, kButtonHeight);
    x += kButtonHeight + kButtonGap;
    for (auto& button : buttons_) {
        const int width = button->preferredWidth();
        button->setBounds(x, y, width, kButtonHeight);
        x += width + kButtonGap;
    }
}

} // namespace synth::ui
