// ControllerSurfaceToolbar.cpp: see the header. Detect's hint row is DetectTypeRow.

#include "UI/MidiRemote/ControllerSurface/ControllerSurfaceToolbar.h"

#include "UI/MidiRemote/Detect/DetectTypeRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

ControllerSurfaceToolbar::ControllerSurfaceToolbar()
    : typeRow_(std::make_unique<DetectTypeRow>())
    , detectHintFade_({typeRow_.get()}) {
    detectButton_.setButtonText("Detect");
    detectButton_.setComponentID("detectButton");
    detectButton_.setClickingTogglesState(true);
    detectButton_.setTooltip("Touch your controller to add its controls to the surface");
    detectButton_.onClick = [this] {
        detectOn_ = detectButton_.getToggleState();
        if (detectOn_)
            typeRow_->setType({});
        resized();
        repaint();
        if (onDetectToggled)
            onDetectToggled(detectOn_);
    };
    addAndMakeVisible(detectButton_);

    assignButton_.setButtonText("Assign...");
    assignButton_.setComponentID("assignButton");
    assignButton_.setTooltip("Choose what the selected control drives");
    assignButton_.setTriggeredByPopupMenuClicks(true);
    assignButton_.onClick = [this] {
        if (onAssignRequested)
            onAssignRequested(assignButton_);
    };
    addAndMakeVisible(assignButton_);

    templatesButton_.setButtonText(juce::String::fromUTF8("Templates \xe2\x96\xbe"));
    templatesButton_.setComponentID("templatesButton");
    templatesButton_.setTooltip("Start from a generic layout");
    templatesButton_.setTriggeredByPopupMenuClicks(true);
    templatesButton_.onClick = [this] {
        if (onTemplatesRequested)
            onTemplatesRequested(templatesButton_);
    };
    addAndMakeVisible(templatesButton_);

    moreButton_.setButtonText("...");
    moreButton_.setComponentID("moreButton");
    moreButton_.setTooltip("Import or export this controller");
    moreButton_.setTriggeredByPopupMenuClicks(true);
    moreButton_.onClick = [this] {
        if (onMoreRequested)
            onMoreRequested(moreButton_);
    };
    addAndMakeVisible(moreButton_);

    addChildComponent(*typeRow_);

    undoHintLabel_.setComponentID("undoHintLabel");
    undoHintLabel_.setFont(juce::Font(juce::FontOptions(11.0f)));
    undoHintLabel_.setJustificationType(juce::Justification::centredRight);
    undoHintLabel_.setMinimumHorizontalScale(0.7f);
    undoHintLabel_.setInterceptsMouseClicks(false, false);
    addChildComponent(undoHintLabel_);

    portHintLabel_.setComponentID("portHintLabel");
    portHintLabel_.setFont(juce::Font(juce::FontOptions(11.0f)));
    portHintLabel_.setMinimumHorizontalScale(0.8f);
    portHintLabel_.setInterceptsMouseClicks(false, false);
    addChildComponent(portHintLabel_);

    portFixButton_.setButtonText("Switch port");
    portFixButton_.setComponentID("portFixButton");
    portFixButton_.setTitle("Switch to the controller's DAW port");
    portFixButton_.setTooltip("Listen on the port this controller's template needs");
    portFixButton_.onClick = [this] {
        if (onPortFixRequested)
            onPortFixRequested();
    };
    addChildComponent(portFixButton_);

    // Tab goes from Detect to its type chooser, then on along the button row.
    detectButton_.setExplicitFocusOrder(1);
    typeRow_->setExplicitFocusOrder(2);
    assignButton_.setExplicitFocusOrder(3);
    templatesButton_.setExplicitFocusOrder(4);
    moreButton_.setExplicitFocusOrder(5);
    portFixButton_.setExplicitFocusOrder(6);

    detectHintFade_.onFrame = [this] { relayoutForHintFade(); };
    portFade_.onFrame = [this] { relayoutForHintFade(); };

    setProfileSelected(false);
    setControlSelected(false);
}

void ControllerSurfaceToolbar::relayoutForHintFade() {
    resized();
    repaint();
    if (onPreferredHeightChanged)
        onPreferredHeightChanged();
}

ControllerSurfaceToolbar::~ControllerSurfaceToolbar() = default;

void ControllerSurfaceToolbar::setProfileSelected(bool selected) {
    detectButton_.setEnabled(selected);
    templatesButton_.setEnabled(selected);
    moreButton_.setEnabled(true); // Import needs no selection; the menu greys Export itself
    if (!selected && detectOn_)
        setDetectOn(false);
}

void ControllerSurfaceToolbar::setControlSelected(bool selected) { assignButton_.setEnabled(selected); }

// A Mackie Control profile's layout is fixed by the protocol, so Learn, Detect and Templates have
// nothing to act on. The buttons keep their slots (resized() lays them out regardless), so More does
// not jump sideways when the selection moves between a generic and a protocol controller.
void ControllerSurfaceToolbar::setLearnShown(bool shown) {
    if (!shown && detectOn_)
        setDetectOn(false);
    detectButton_.setVisible(shown);
    assignButton_.setVisible(shown);
    templatesButton_.setVisible(shown);
}

void ControllerSurfaceToolbar::setDetectOn(bool on) {
    detectOn_ = on;
    if (on)
        typeRow_->setType({});
    else if (typeRow_->hasKeyboardFocus(true))
        detectButton_.grabKeyboardFocus(); // the chooser is about to leave
    detectButton_.setToggleState(on, juce::dontSendNotification);
    detectHintFade_.setShown(on);
    resized();
    repaint();
}

// Called on every focus change and every history change, so it must stay cheap: an unchanged
// text touches nothing (Source/UI/CLAUDE.md's repaint-only-on-change rule). The cue sits in the
// button row's leftover width, so showing it never changes getPreferredHeight() and never makes
// the panel re-layout the surface underneath.
void ControllerSurfaceToolbar::setUndoHint(const juce::String& text) {
    if (text == getUndoHint())
        return;
    // A cleared cue keeps its words while it fades out.
    if (text.isNotEmpty())
        undoHintLabel_.setText(text, juce::dontSendNotification);
    undoFade_.setShown(text.isNotEmpty());
    if (text.isEmpty() && !undoFade_.isFading())
        undoHintLabel_.setText({}, juce::dontSendNotification);
}

// Unlike setUndoHint/setDetectOn's hint row, this one has no other exception to Source/UI/CLAUDE.md's
// no-unconditional-repaint rule to share layout with -- it gets its own full-width row, so a change
// here (unlike the undo cue, which just repaints leftover space in the existing row) changes
// getPreferredHeight() and needs the same "caller re-layouts" contract setDetectOn() already has
// (see MidiRemotePanelHandshake.cpp's refreshPortHint()).
void ControllerSurfaceToolbar::setPortHint(const juce::String& text) {
    if (text == getPortHint())
        return;
    applyWarningColour();
    // A cleared warning keeps its words while its row fades out and shrinks away.
    if (text.isNotEmpty())
        portHintLabel_.setText(text, juce::dontSendNotification);
    portFade_.setShown(text.isNotEmpty());
    portFixButton_.setVisible(portFixAvailable_ && text.isNotEmpty());
    if (text.isEmpty() && !portFade_.isFading())
        portHintLabel_.setText({}, juce::dontSendNotification);
    resized();
    repaint();
}

void ControllerSurfaceToolbar::applyWarningColour() {
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        portHintLabel_.setColour(juce::Label::textColourId, lf->getTheme().colors.warning);
}

void ControllerSurfaceToolbar::lookAndFeelChanged() { applyWarningColour(); }

void ControllerSurfaceToolbar::setPortFixAvailable(bool available) {
    portFixAvailable_ = available;
    portFixButton_.setVisible(available && portFade_.isShown());
    resized();
}

int ControllerSurfaceToolbar::getPreferredHeight() const noexcept {
    return kRowHeight + juce::roundToInt((float)kHintHeight * portFade_.progress()) +
           juce::roundToInt((float)kHintHeight * detectHintFade_.progress());
}

void ControllerSurfaceToolbar::resized() {
    auto bounds = getLocalBounds();
    auto row = bounds.removeFromTop(kRowHeight).reduced(6, 3);
    // The right end is claimed first, so at a narrow width it is the left buttons that give way, never this one.
    if (dockBack_ != nullptr) {
        dockBack_->setBounds(row.removeFromRight(DockBackSlot::kButtonWidth));
        row.removeFromRight(4);
    }
    detectButton_.setBounds(row.removeFromLeft(72));
    row.removeFromLeft(6);
    assignButton_.setBounds(row.removeFromLeft(84));
    row.removeFromLeft(6);
    templatesButton_.setBounds(row.removeFromLeft(110));
    row.removeFromLeft(6);
    moreButton_.setBounds(row.removeFromLeft(40));
    row.removeFromLeft(8);
    undoHintLabel_.setBounds(row);
    // The labels keep their full height; the toolbar's own bounds clip them while their row is still growing.
    auto hintRow = bounds.withHeight(kHintHeight).reduced(8, 0);
    portFixButton_.setBounds(
        hintRow.removeFromRight(kPortFixWidth).withSizeKeepingCentre(kPortFixWidth, kRowHeight - 6));
    hintRow.removeFromRight(6);
    portHintLabel_.setBounds(portFixButton_.isVisible() ? hintRow
                                                        : hintRow.withWidth(hintRow.getWidth() + kPortFixWidth + 6));
    bounds.removeFromTop(juce::roundToInt((float)kHintHeight * portFade_.progress()));
    typeRow_->setBounds(bounds.getX(), bounds.getY(), bounds.getWidth(), kHintHeight);
}

void ControllerSurfaceToolbar::paint(juce::Graphics& g) {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    g.fillAll(lf != nullptr ? lf->getTheme().colors.surface : juce::Colours::black);
}

} // namespace synth::ui
