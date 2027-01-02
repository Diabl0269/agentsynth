// Concern: the Hardware card's Port row: its list, its choice as one undo step, and its status words.
#include "UI/ModuleViews/HardwarePort/HardwarePortView.h"

#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ReadableText.h"

namespace synth::ui {

namespace {
constexpr int kStatusHeight = cardbody::kCaptionBoxHeight;
constexpr int kStatusGap = cardbody::kCaptionGap;
} // namespace

void HardwarePortView::PortBox::showPopup() {
    if (beforeUse)
        beforeUse();
    juce::ComboBox::showPopup();
}

void HardwarePortView::PortBox::resized() {
    juce::ComboBox::resized();
    keepTextWidth();
}

void HardwarePortView::PortBox::lookAndFeelChanged() {
    juce::ComboBox::lookAndFeelChanged();
    keepTextWidth();
}

void HardwarePortView::PortBox::keepTextWidth() {
    for (auto* child : getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            label->setMinimumHorizontalScale(1.0f);
}

bool HardwarePortView::PortBox::keyPressed(const juce::KeyPress& key) {
    const bool steps = key == juce::KeyPress::upKey || key == juce::KeyPress::downKey ||
                       key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey;
    if (steps && beforeUse)
        beforeUse();
    return juce::ComboBox::keyPressed(key);
}

HardwarePortView::HardwarePortView(HardwareModule& module)
    : module_(&module) {
    caption_.setText("Port", juce::dontSendNotification);
    // Centred over the combo, as the Channel caption under it is.
    const juce::BorderSize<int> inset(1, cardbody::kCaptionSideInset, 1, cardbody::kCaptionSideInset);
    for (auto* label : {&caption_, &status_}) {
        label->setJustificationType(juce::Justification::centred);
        label->setBorderSize(inset);
    }
    status_.setComponentID("hardwarePortStatus");
    box_.setComponentID("Port");
    box_.setTitle("Port");
    box_.beforeUse = [this] { rebuild(); };
    box_.onChange = [this] { choose(); };
    addAndMakeVisible(caption_);
    addAndMakeVisible(box_);
    addAndMakeVisible(status_);
    module.portChanges().addChangeListener(this);
    rebuild();
}

HardwarePortView::~HardwarePortView() {
    if (module_ != nullptr)
        module_->portChanges().removeChangeListener(this);
}

void HardwarePortView::setHooks(Hooks hooks) {
    hooks_ = std::move(hooks);
    rebuild();
}

int HardwarePortView::preferredHeight() noexcept {
    return cardbody::kLabelHeight + cardbody::kRowHeight + kStatusGap + kStatusHeight;
}

void HardwarePortView::resized() {
    auto area = getLocalBounds();
    caption_.setBounds(area.removeFromTop(cardbody::kCaptionBoxHeight));
    area.removeFromTop(cardbody::kCaptionGap);
    box_.setBounds(area.removeFromTop(cardbody::kRowHeight).reduced(cardbody::kCaptionSideInset, 0));
    area.removeFromTop(kStatusGap);
    status_.setBounds(area.removeFromTop(kStatusHeight));
}

void HardwarePortView::lookAndFeelChanged() {
    const auto& colors = theme::themeOf(*this).colors;
    status_.setColour(juce::Label::textColourId,
                      theme::nudgeToReadable(colors.textMuted, {colors.surface, colors.surfaceHi}));
}

void HardwarePortView::parentHierarchyChanged() { lookAndFeelChanged(); }

// With the list open its item ids must not move under the pointer; it is read again the next time it opens.
void HardwarePortView::changeListenerCallback(juce::ChangeBroadcaster*) {
    if (box_.isPopupActive())
        updateStatus();
    else
        rebuild();
}

void HardwarePortView::rebuild() {
    if (module_ == nullptr)
        return;
    const auto saved = module_->getPort();
    const auto offered = hooks_.ports ? hooks_.ports() : std::vector<synth::MidiPortRef>();
    const auto found = saved.isEmpty() ? std::nullopt : synth::resolveMidiPort(offered, saved);

    entries_ = {synth::MidiPortRef()};
    juce::StringArray names{"No port"};
    int selected = 1;
    for (const auto& port : offered) {
        entries_.push_back(port);
        names.add(port.name);
        if (found.has_value() && *found == port)
            selected = (int)entries_.size();
    }
    if (!saved.isEmpty() && !found.has_value()) {
        entries_.push_back(saved);
        names.add(saved.name + " (not connected)");
        selected = (int)entries_.size();
    }

    box_.clear(juce::dontSendNotification);
    box_.addItemList(names, 1);
    box_.setSelectedId(selected, juce::dontSendNotification);
    box_.setTooltip(saved.isEmpty() ? juce::String("The MIDI output that plays your synth")
                                    : "The MIDI output that plays your synth: " + saved.name);
    updateStatus();
}

void HardwarePortView::updateStatus() {
    if (module_ == nullptr)
        return;
    const auto port = module_->getPort();
    const auto status = module_->getPortStatus();
    juce::String text;
    auto why = synth::whyMidiPortIsBlocked(port.name);
    const bool nothingToChoose = entries_.size() <= 1; // only "No port"
    if (hooks_.inPlugin) {
        // Whatever port a project from the app has saved.
        text = "Works in the standalone app only";
        why = "The Hardware module plays your synth in the standalone app, not in a plugin.";
    } else if (nothingToChoose && hooks_.ports) {
        text = "No MIDI outputs found";
        why = "No MIDI outputs found. Connect your synth or MIDI interface and switch it on.";
    } else if (port.isEmpty())
        text = "Choose your synth's port";
    else if (status == HardwareModule::PortStatus::Connected)
        text = "Connected";
    else if (status == HardwareModule::PortStatus::NotConnected)
        text = synth::isEditorOnlyMidiPort(port.name) ? "Kept for the synth's editor" : "Not connected";
    // A port just chosen has no status until the engine has opened it: say nothing rather than guess.
    status_.setText(text, juce::dontSendNotification);
    status_.setTooltip(why);
}

void HardwarePortView::choose() {
    const int index = box_.getSelectedId() - 1;
    if (module_ == nullptr || index < 0 || index >= (int)entries_.size())
        return;
    const auto chosen = entries_[(std::size_t)index];
    if (chosen == module_->getPort())
        return;
    const auto before = module_->getExtraState();
    module_->setPort(chosen);
    if (hooks_.recordEdit)
        hooks_.recordEdit(before, module_->getExtraState());
    rebuild();
}

} // namespace synth::ui
