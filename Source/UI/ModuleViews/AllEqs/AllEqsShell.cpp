// AllEqsShell.cpp -- the window's layout: when the list has room, and what shows when there is no EQ.
#include "AllEqsShell.h"
#include "AllEqsTrackList.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/ModuleViews/EQSuggest/EQSuggestControls.h"
#include "UI/ModuleViews/EQWindow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr const char* kSettingsKey = "allEqs";
constexpr int kBarInset = EQWindow::kPad;
} // namespace

const int AllEqsShell::kMinWidth = EQWindow::kMinWidth;
const int AllEqsShell::kMinHeight =
    AllEqsToolbar::kHeight + EQSuggestControls::kBarRoom + AllEqsEditLine::kRoom + EQWindow::kMinHeight;

AllEqsShell::AllEqsShell(EqTrackListHost& host, juce::PropertiesFile* settings)
    : list_(std::make_unique<AllEqsTrackList>(host))
    , line_(host) {
    empty_.setComponentID("allEqsEmpty");
    empty_.setJustificationType(juce::Justification::centred);
    empty_.setFont(synth::theme::AppLookAndFeel::uiFont(13.0f));
    empty_.setInterceptsMouseClicks(false, false);
    addChildComponent(empty_);
    auto& suggest = toolbar_.getSuggestControls();
    addChildComponent(suggest.bar); // before the toolbar: it slides out from under it
    suggest.onBarRoomChanged = [this] { resized(); };
    pane_.setFixedWidth(AllEqsTrackList::kWidth);
    pane_.setContent(list_.get());
    list_->getFilter().addKeyListener(this);
    pane_.setPersistence(settings, kSettingsKey);
    pane_.onOccupiedWidthChanged = [this] {
        refreshEmptyText();
        resized();
        if (onListMoved)
            onListMoved();
    };
    pane_.onNeedsRoom = [this] { makeRoomForList(); };
    addChildComponent(pane_);
    line_.onMenuKey = [this](const juce::KeyPress& key) { return menuKey(key); };
    line_.fallbackFocus = [this]() -> juce::Component* { return body_ != nullptr ? &body_->getCurve() : nullptr; };
    addAndMakeVisible(line_);
    addAndMakeVisible(toolbar_);
    // Tab: the toolbar, the suggestion's row under it, the list, the line, the body. By place alone the list would cut
    // between Suggest and its row.
    toolbar_.setExplicitFocusOrder(1);
    suggest.bar.setExplicitFocusOrder(2);
    pane_.setExplicitFocusOrder(3);
    line_.setExplicitFocusOrder(4);
    setSize(kBodyWidth + (pane_.isOpen() ? AllEqsTrackList::kWidth : 0),
            kBodyHeight + AllEqsToolbar::kHeight + AllEqsEditLine::kRoom);
}

AllEqsShell::~AllEqsShell() {
    pane_.onOccupiedWidthChanged = nullptr;
    toolbar_.getSuggestControls().onBarRoomChanged = nullptr;
    list_->getFilter().removeKeyListener(this);
    detachBody();
}

void AllEqsShell::setScanning(bool scanning) {
    if (body_ != nullptr)
        body_->setScanning(scanning);
}

void AllEqsShell::detachBody() {
    list_->followCompare(nullptr); // the model is the body's
    line_.followCompare(nullptr);
    bodyShown_.reset();
    if (body_ != nullptr) {
        // The curve is what was last asked of it; the next body takes its choice from the toggle.
        toolbar_.getSpectrumToggle().setToggleState(body_->getCurve().getShowSpectrum(), juce::dontSendNotification);
        body_->unbindControls();
    }
    body_.reset();
    node_ = nullptr;
}

void AllEqsShell::setBody(std::unique_ptr<EQWindow> body, juce::AudioProcessorGraph::Node::Ptr node) {
    const bool wasEmpty = emptyShown_.progress() > 0.0f;
    detachBody();
    node_ = std::move(node);
    body_ = std::move(body);
    refreshEmptyText();
    emptyShown_.setShown(body_ == nullptr);
    auto& suggest = toolbar_.getSuggestControls();
    toolbar_.getSpectrumToggle().setEnabled(body_ != nullptr);
    if (body_ != nullptr)
        body_->bindControls(toolbar_.getSpectrumToggle(), suggest);
    suggest.button.setEnabled(body_ != nullptr && body_->getSuggest() != nullptr);
    toolbar_.getScanButton().setEnabled(body_ != nullptr);
    if (body_ == nullptr)
        return;
    if (auto* compare = body_->getCompare()) {
        list_->followCompare(&compare->getModel());
        line_.followCompare(compare->shareModel());
    }
    addAndMakeVisible(*body_);
    body_->setExplicitFocusOrder(5);
    body_->toBack(); // the list slides over it
    resized();
    if (wasEmpty) {
        bodyShown_.emplace(std::initializer_list<juce::Component*>{body_.get()});
        bodyShown_->snapTo(false);
        bodyShown_->setShown(true);
    }
}

juce::String AllEqsShell::getEmptyText() const { return body_ == nullptr ? empty_.getText() : juce::String(); }

// Kept as it was while it fades out behind a new body.
void AllEqsShell::refreshEmptyText() {
    if (body_ != nullptr)
        return;
    const char* text = "No EQ yet. Press Add EQ beside a track.";
    if (list_->getDirectory().rows.empty())
        text = "No tracks yet. Add a track, then give it an EQ here.";
    else if (!pane_.isShown())
        text = "No EQ yet. Show the track list to add one.";
    empty_.setText(text, juce::dontSendNotification);
}

// Escape ends a solo and leaves the menu open; without one the menu closes itself.
bool AllEqsShell::menuKey(const juce::KeyPress& key) {
    if (body_ == nullptr)
        return false;
    return key == juce::KeyPress::escapeKey ? body_->getCurve().keyPressed(key) : body_->keyPressed(key);
}

bool AllEqsShell::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (body_ == nullptr)
        closeHostingWindow(*this);
    else if (!body_->getCurve().keyPressed(key))
        body_->keyPressed(key);
    return true;
}

bool AllEqsShell::keyPressed(const juce::KeyPress& key, juce::Component*) { return onFilterKey && onFilterKey(key); }

// The list keeps its width, the body gets the rest and never less than it can be laid out in: while the list slides
// out of a window that has just become narrow, the body's right end is cut off instead.
void AllEqsShell::resized() {
    auto area = getLocalBounds();
    toolbar_.setBounds(area.removeFromTop(AllEqsToolbar::kHeight));
    pane_.setHasRoom(getWidth() >= AllEqsTrackList::kWidth + EQWindow::kMinWidth);
    pane_.setBounds(area.removeFromLeft(pane_.getOccupiedWidth()));
    empty_.setBounds(area);
    auto& suggest = toolbar_.getSuggestControls();
    const auto room = area.removeFromTop(suggest.barRoom());
    suggest.bar.setBounds(room.withTop(room.getBottom() - EQSuggestBar::kHeight).reduced(kBarInset, 0));
    line_.setListShown(pane_.isShown());
    line_.setBounds(
        area.removeFromTop(AllEqsEditLine::kRoom).reduced(kBarInset, 0).removeFromBottom(AllEqsEditLine::kHeight));
    if (body_ != nullptr)
        body_->setBounds(area.withWidth(juce::jmax(area.getWidth(), EQWindow::kMinWidth)));
}

// The body keeps its width as far as the display allows.
void AllEqsShell::makeRoomForList() {
    auto* window = findParentComponentOfClass<juce::ResizableWindow>();
    if (window == nullptr)
        return;
    auto bounds = window->getBounds();
    const int frame = bounds.getWidth() - getWidth();
    bounds.setWidth(frame + juce::jmax(getWidth(), EQWindow::kMinWidth) + AllEqsTrackList::kWidth);
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(window->getBounds()))
        bounds = bounds.constrainedWithin(display->userArea);
    window->setBounds(bounds);
}

} // namespace synth::ui
