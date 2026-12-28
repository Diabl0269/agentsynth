// AllEqsShell.cpp -- the window's layout: when the list has room, and what shows when there is no EQ.
#include "AllEqsShell.h"
#include "AllEqsTrackList.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/ModuleViews/EQWindow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr const char* kSettingsKey = "allEqs";
constexpr int kToolbarPad = 8;
} // namespace

const int AllEqsShell::kMinWidth = EQWindow::kMinWidth;
const int AllEqsShell::kMinHeight = EQWindow::kMinHeight + AllEqsToolbar::kHeight;

AllEqsToolbar::AllEqsToolbar(SidePane& list) {
    listButton_.setComponentID("allEqsListButton");
    listButton_.setLayout(ToolbarButtonLayout::InlineCompact);
    listButton_.setWords("Track list", "Hide the track list", "Show the track list",
                         "Shows or hides the list of tracks and their EQs");
    listButton_.bind(&list);
    listButton_.onWidthChanged = [this] { resized(); };
    addAndMakeVisible(listButton_);
}

void AllEqsToolbar::resized() {
    listButton_.setCaption(getWidth() < kCaptionFrom ? juce::String() : listButton_.getTitle());
    listButton_.setBounds(kToolbarPad, 0, listButton_.getEasedWidth(), getHeight() - 1);
}

void AllEqsToolbar::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.fillAll(colors.bg0);
    g.setColour(colors.border);
    g.fillRect(getLocalBounds().removeFromBottom(1));
}

AllEqsShell::AllEqsShell(EqTrackListHost& host, juce::PropertiesFile* settings)
    : list_(std::make_unique<AllEqsTrackList>(host)) {
    empty_.setComponentID("allEqsEmpty");
    empty_.setJustificationType(juce::Justification::centred);
    empty_.setFont(synth::theme::AppLookAndFeel::uiFont(13.0f));
    empty_.setInterceptsMouseClicks(false, false);
    addChildComponent(empty_);
    pane_.setFixedWidth(AllEqsTrackList::kWidth);
    pane_.setContent(list_.get());
    pane_.setPersistence(settings, kSettingsKey);
    pane_.onOccupiedWidthChanged = [this] {
        refreshEmptyText();
        resized();
    };
    pane_.onNeedsRoom = [this] { makeRoomForList(); };
    addChildComponent(pane_);
    addAndMakeVisible(toolbar_);
    setSize(kBodyWidth + (pane_.isOpen() ? AllEqsTrackList::kWidth : 0), kBodyHeight + AllEqsToolbar::kHeight);
}

AllEqsShell::~AllEqsShell() {
    pane_.onOccupiedWidthChanged = nullptr;
    setBody(nullptr, nullptr);
}

void AllEqsShell::setBody(std::unique_ptr<EQWindow> body, juce::AudioProcessorGraph::Node::Ptr node) {
    const bool wasEmpty = emptyShown_.progress() > 0.0f;
    list_->followCompare(nullptr); // the model is the body's
    bodyShown_.reset();
    body_.reset();
    node_ = std::move(node);
    body_ = std::move(body);
    refreshEmptyText();
    emptyShown_.setShown(body_ == nullptr);
    if (body_ == nullptr)
        return;
    if (auto* compare = body_->getCompare())
        list_->followCompare(&compare->getModel());
    addAndMakeVisible(*body_);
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
    if (body_ == nullptr)
        empty_.setText(pane_.isShown() ? "No EQ yet. Press Add EQ beside a track."
                                       : "No EQ yet. Show the track list to add one.",
                       juce::dontSendNotification);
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

// The list keeps its width, the body gets the rest and never less than it can be laid out in: while the list slides
// out of a window that has just become narrow, the body's right end is cut off instead.
void AllEqsShell::resized() {
    auto area = getLocalBounds();
    toolbar_.setBounds(area.removeFromTop(AllEqsToolbar::kHeight));
    pane_.setHasRoom(getWidth() >= AllEqsTrackList::kWidth + EQWindow::kMinWidth);
    pane_.setBounds(area.removeFromLeft(pane_.getOccupiedWidth()));
    empty_.setBounds(area);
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
