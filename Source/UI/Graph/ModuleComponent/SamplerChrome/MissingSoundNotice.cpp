// MissingSoundNotice.cpp -- the card's "Saved with ..." strip and its search button.
#include "UI/Graph/ModuleComponent/SamplerChrome/MissingSoundNotice.h"
#include "SnippetManager/SnippetSounds.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kLabelHeight = 18;
constexpr int kButtonHeight = 22;
constexpr int kNoticePad = 2;
constexpr float kTextSize = 12.0f;

juce::StringArray missingNames(const ModuleBase& module) {
    juce::StringArray names;
    for (const auto& saved : SnippetSounds::stillMissing(module))
        names.addIfNotAlreadyThere(saved.name);
    return names;
}
} // namespace

bool syncMissingSoundNotice(std::unique_ptr<juce::Component>& slot, const ModuleBase& module, juce::Component& parent) {
    std::unique_ptr<MissingSoundNotice> notice(static_cast<MissingSoundNotice*>(slot.release()));
    const bool changed = MissingSoundNotice::sync(notice, module, parent);
    slot = std::move(notice);
    return changed;
}

int MissingSoundNotice::heightFor(const ModuleBase& module) { return missingNames(module).isEmpty() ? 0 : kHeight; }

bool MissingSoundNotice::sync(std::unique_ptr<MissingSoundNotice>& notice, const ModuleBase& module,
                              juce::Component& parent) {
    if (notice == nullptr) {
        if (missingNames(module).isEmpty())
            return false;
        notice = std::make_unique<MissingSoundNotice>(module);
        parent.addChildComponent(*notice);
        return notice->refresh(false);
    }
    return notice->refresh(true);
}

MissingSoundNotice::MissingSoundNotice(const ModuleBase& module)
    : module_(module) {
    setComponentID("missingSoundNotice");
    setTitle("Missing sound");
    label_.setJustificationType(juce::Justification::centred);
    label_.setMinimumHorizontalScale(0.8f);
    label_.setFont(juce::Font(juce::FontOptions(kTextSize)));
    label_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(label_);
    find_.setComponentID("findInSoundBrowser");
    find_.setWantsKeyboardFocus(true);
    find_.onClick = [this] { findPressed(); };
    addAndMakeVisible(find_);
    setVisible(false);
}

bool MissingSoundNotice::refresh(bool animate) {
    const auto names = missingNames(module_);
    const bool needed = !names.isEmpty();
    // The words stay as they were while the notice fades out.
    if (needed && names != names_) {
        names_ = names;
        const auto more = names_.size() > 1 ? " and " + juce::String(names_.size() - 1) + " more" : juce::String();
        label_.setText("Saved with " + names_[0] + more, juce::dontSendNotification);
        setTooltip("Saved with " + names_.joinIntoString(", "));
        setDescription(getTooltip());
        find_.setTitle("Find " + names_[0] + " in the sound browser");
        find_.setTooltip("Search the Sounds view for " + searchQuery());
    }
    const bool changed = needed != needed_;
    needed_ = needed;
    if (animate)
        fade_.setShown(needed);
    else
        fade_.snapTo(needed);
    return changed;
}

juce::String MissingSoundNotice::searchQuery() const {
    if (names_.isEmpty())
        return {};
    const auto name = names_[0];
    return name.containsChar('.') ? name.upToLastOccurrenceOf(".", false, false) : name;
}

void MissingSoundNotice::findPressed() {
    if (onFindForTest)
        onFindForTest(searchQuery());
    else if (auto* editor = findParentComponentOfClass<GraphEditor>();
             editor != nullptr && editor->drumKit.findInSounds)
        editor->drumKit.findInSounds(searchQuery());
}

void MissingSoundNotice::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.surfaceHi);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), theme.metrics.cornerRadiusSmall);
}

void MissingSoundNotice::resized() {
    auto area = getLocalBounds().reduced(kNoticePad, 0);
    area.removeFromTop(juce::jmax(0, (area.getHeight() - kLabelHeight - kButtonHeight) / 2));
    label_.setBounds(area.removeFromTop(kLabelHeight));
    const int width = juce::jmin(area.getWidth(), find_.getIdealWidth() + 2 * kTextLinkPillPadX);
    find_.setBounds(area.removeFromTop(kButtonHeight).withSizeKeepingCentre(width, kButtonHeight));
}

void MissingSoundNotice::lookAndFeelChanged() {
    label_.setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textPrimary);
}

} // namespace synth::ui
