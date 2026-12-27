// Concern: the header cell of a take lane (TakeLaneParts.h): its look, its name editor and what it reports.
#include "UI/Timeline/TakeLanes/TakeLaneParts.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/DrawnMuted.h"
#include <algorithm>
#include <utility>

namespace synth::ui {

TakeSoloButton::TakeSoloButton()
    : juce::TextButton("S") {
    setComponentID("takeSoloButton");
    setClickingTogglesState(false); // the doc is the truth; the lane sets the state
    setToggleable(true);            // so the screen reader says on or off
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false); // a click never pulls the keys off the row
}

// Return and Space press at once, like the Takes button: juce::Button posts Return's click to the message queue and
// has no Space handling.
bool TakeSoloButton::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::spaceKey)) {
        if (isEnabled() && onClick)
            onClick();
        return true;
    }
    return juce::TextButton::keyPressed(key);
}

void TakeSoloButton::focusGained(FocusChangeType type) {
    juce::TextButton::focusGained(type);
    if (onFocused)
        onFocused();
}

TakeHeader::TakeHeader()
    : heightHandle_(EdgeResizeHandle::Axis::Vertical)
    , colourGlide_(std::make_unique<RestoredColourGlide>(*this)) {
    setComponentID("takeLaneHeader");
    colourGlide_->setOnDirty([this](juce::Rectangle<int>) {
        colourName();
        repaint();
    });
    addAndMakeVisible(name_);
    name_.setComponentID("takeLaneName");
    name_.setEditable(false, true, false);
    name_.setWantsKeyboardFocus(false); // the cell is the stop; Rename opens the editor from it
    name_.setFont(juce::Font(juce::FontOptions(12.0f)));
    name_.setBorderSize({});
    name_.setMinimumHorizontalScale(1.0f);
    name_.addMouseListener(this, false); // a press on the name is a press on the cell
    name_.onTextChange = [this] {
        const auto typed = name_.getText().trim();
        name_.setText(content_.label, juce::dontSendNotification); // the doc's answer sets the new one
        if (typed.isNotEmpty() && typed != content_.label && onRenamed)
            onRenamed(typed);
    };
    addAndMakeVisible(solo_);
    solo_.onClick = [this] {
        if (onSolo)
            onSolo();
    };
    addAndMakeVisible(heightHandle_);
    heightHandle_.setComponentID("takeLaneHeightHandle");
    heightHandle_.setTitle("Take lane height");
    heightHandle_.setTooltip("Drag to make every take lane of this track taller or shorter, double-click for the "
                             "default height");
    setWantsKeyboardFocus(true);
}

TakeHeader::~TakeHeader() { name_.removeMouseListener(this); }

juce::Colour TakeHeader::drawnColour() const { return colourGlide_->drawn(kTrackKey, content_.trackColour); }

void TakeHeader::setContent(const Content& content) {
    // The bar and the name fade as the lane starts or stops playing.
    if (content.playing != content_.playing && content_.label.isNotEmpty()) {
        colourGlide_->note(kBarKey, restingBarColour(content_), restingBarColour(content), true);
        colourGlide_->note(kNameKey, restingNameColour(content_.playing), restingNameColour(content.playing), true);
    }
    // A mute eases, any other change lands.
    noteTrackColour(*colourGlide_, kTrackKey, content_.trackColour, content.trackColour, false);
    content_ = content;
    if (!name_.isBeingEdited())
        name_.setText(content.label, juce::dontSendNotification);
    name_.setEditable(false, !content.empty, false);
    name_.setTooltip(content.tooltip);
    solo_.setVisible(!content.empty);
    setTitle(content.title);
    setTooltip(content.tooltip);
    lookAndFeelChanged(); // the lane may be built before it has a parent, so its colours are set whenever it is told
    repaint();
}

void TakeHeader::setSolo(bool soloed, const juce::String& title, const juce::String& tooltip) {
    solo_.setToggleState(soloed, juce::dontSendNotification);
    solo_.setTitle(title);
    solo_.setTooltip(tooltip);
}

bool TakeHeader::beginRename() {
    if (content_.empty)
        return false;
    name_.showEditor();
    return true;
}

// The same on-fill and ink the track header's S takes from the theme.
void TakeHeader::lookAndFeelChanged() {
    const auto& colors = synth::theme::themeOf(*this).colors;
    solo_.setColour(juce::TextButton::buttonOnColourId, colors.trackSoloOn);
    solo_.setColour(juce::TextButton::textColourOnId, colors.bg0);
    colourName();
}

juce::Colour TakeHeader::restingBarColour(const Content& content) const {
    return colourGlide_->drawn(kTrackKey, content.trackColour).withAlpha(content.playing ? 1.0f : 0.35f);
}

juce::Colour TakeHeader::restingNameColour(bool playing) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    return playing ? colors.textPrimary : colors.textMuted;
}

void TakeHeader::colourName() {
    name_.setColour(juce::Label::textColourId, colourGlide_->drawn(kNameKey, restingNameColour(content_.playing)));
}

void TakeHeader::resized() {
    const int h = std::min(18, std::max(0, getHeight() - 6));
    solo_.setBounds(juce::Rectangle<int>(kSoloWidth, h).withCentre({getWidth() - 4 - kSoloWidth / 2, getHeight() / 2}));
    name_.setBounds(getLocalBounds()
                        .withTrimmedLeft(26)
                        .withTrimmedRight(content_.empty ? 4 : kSoloWidth + 8)
                        .withSizeKeepingCentre(std::max(0, getWidth() - 26 - (content_.empty ? 4 : kSoloWidth + 8)),
                                               std::min(getHeight(), 20)));
    constexpr int kEdge = 5;
    heightHandle_.setBounds(0, getHeight() - kEdge, getWidth(), kEdge);
}

void TakeHeader::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme.colors.bg1);
    g.fillRect(bounds);
    g.setColour(theme.colors.border);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, (float)getWidth());
    if (!content_.empty) {
        g.setColour(colourGlide_->drawn(kBarKey, restingBarColour(content_)));
        g.fillRoundedRectangle(
            juce::Rectangle<float>(4.0f, bounds.getHeight() - 10.0f).withCentre({16.0f, bounds.getCentreY()}), 2.0f);
    }
    paintFocusRing(g, bounds, *this);
}

// The press takes the keys first, so a menu it opens acts on the lane the person sees focused.
void TakeHeader::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    if (onFocused)
        onFocused(); // also when it already had the keys, or cannot take them off screen
    if (e.mods.isPopupMenu()) {
        if (onMenu)
            onMenu();
        return;
    }
    pressed_ = !content_.empty && e.mods.isLeftButtonDown();
    if (pressed_ && onDragPress)
        onDragPress(e.getScreenPosition().y);
}

void TakeHeader::mouseDrag(const juce::MouseEvent& e) {
    if (pressed_ && onDragMove)
        onDragMove(e.getScreenPosition().y);
}

void TakeHeader::mouseUp(const juce::MouseEvent&) {
    if (std::exchange(pressed_, false) && onDragRelease)
        onDragRelease();
}

bool TakeHeader::keyPressed(const juce::KeyPress& key) {
    const auto handler = onKey; // a copy: the key may delete this cell
    return handler && handler(key);
}

void TakeHeader::focusGained(FocusChangeType) {
    repaint();
    if (onFocused)
        onFocused();
}

void TakeHeader::focusLost(FocusChangeType) { repaint(); }

} // namespace synth::ui
