#include "AllEqsToolbar.h"

#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/ModuleViews/EQSuggest/EQSuggestControls.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kSuggestHeight = 24;
constexpr int kSeparatorHeight = 18;
constexpr int kSeparatorRoom = 13; // the line and the space on each side of it
} // namespace

AllEqsToolbar::AllEqsToolbar(SidePane& list)
    : spectrum_(CardIconToggle::Glyph::spectrum, actiontext::kShowSpectrum, actiontext::kShowSpectrumEqTip)
    , suggest_(std::make_unique<EQSuggestControls>()) {
    listButton_.setComponentID("allEqsListButton");
    listButton_.setLayout(ToolbarButtonLayout::InlineCompact);
    listButton_.setWords("Track list", "Hide the track list", "Show the track list",
                         "Shows or hides the list of tracks and their EQs");
    listButton_.bind(&list);
    listButton_.onWidthChanged = [this] { resized(); };
    addAndMakeVisible(listButton_);
    spectrum_.setComponentID("eqSpectrum");
    spectrum_.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(spectrum_);
    addAndMakeVisible(suggest_->button);
}

AllEqsToolbar::~AllEqsToolbar() = default;

void AllEqsToolbar::resized() {
    const bool compact = getWidth() < kCaptionFrom;
    listButton_.setCaption(compact ? juce::String() : listButton_.getTitle());
    listButton_.setBounds(kPad, 0, listButton_.getEasedWidth(), getHeight() - 1);
    suggest_->button.setCompact(compact);
    auto right = getLocalBounds().withTrimmedBottom(1).reduced(kPad, 0);
    const int suggestWidth = compact ? EQSuggestButton::compactWidth() : EQSuggestButton::idealWidth();
    suggest_->button.setBounds(right.removeFromRight(suggestWidth).withSizeKeepingCentre(suggestWidth, kSuggestHeight));
    separator_ = right.removeFromRight(kSeparatorRoom).withSizeKeepingCentre(1, kSeparatorHeight);
    const int chip = CardIconToggle::kSize + 2 * kCardChipRoom;
    spectrum_.setBounds(right.removeFromRight(chip).withSizeKeepingCentre(chip, chip));
}

void AllEqsToolbar::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.fillAll(colors.bg0);
    g.setColour(colors.border);
    g.fillRect(getLocalBounds().removeFromBottom(1));
    g.fillRect(separator_);
}

} // namespace synth::ui
