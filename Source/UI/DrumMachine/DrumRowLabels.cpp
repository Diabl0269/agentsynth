// DrumRowLabels: the drum machine's row names with their Mute and Solo toggles. The component only draws and reports
// toggles; DrumMachineComponent owns the state (it lives on the clip) and pushes it back through setRows.

#include "DrumRowLabels.h"
#include "UI/Layout/HitLight.h"

#include "Modules/DrumKit/DrumKitPads.h"
#include "Modules/DrumKit/DrumPadHits.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kDotDiameter = 8;
constexpr int kDotLeft = 8;
constexpr int kToggleWidth = 20;
constexpr int kToggleGap = 2;
constexpr int kRightPad = 4;
constexpr float kDimmedAlpha = 0.45f;
constexpr int kNameLeft = kDotLeft + kDotDiameter + 6;
constexpr int kNameInset = 4;  // the focus ring clears the first letter
constexpr int kNameRowGap = 1; // the name buttons of two rows never touch

// The drum's name as a button: it draws the text itself (accent colour while selected) and the focus ring.
class NameButton : public juce::Button {
public:
    explicit NameButton(const juce::String& text)
        : juce::Button(text) {
        setClickingTogglesState(false);
        setMouseClickGrabsKeyboardFocus(false);
    }

    float alpha = 1.0f;
    std::function<void()> onPress;
    std::function<void(juce::Point<int>)> onContextMenu;

    // A right-click opens the row's menu instead of pressing the button (which would select the row).
    void mouseDown(const juce::MouseEvent& e) override {
        if (onPress)
            onPress();
        if (!e.mods.isPopupMenu())
            juce::Button::mouseDown(e);
        else if (onContextMenu)
            onContextMenu(e.getScreenPosition());
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!e.mods.isPopupMenu())
            juce::Button::mouseUp(e);
    }

    void paintButton(juce::Graphics& g, bool, bool) override {
        const auto& theme = synth::theme::themeOf(*this);
        g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
        g.setColour((getToggleState() ? theme.colors.accent : theme.colors.textPrimary).withAlpha(alpha));
        g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(kNameInset), juce::Justification::centredLeft,
                   true);
        if (hasKeyboardFocus(false))
            paintFocusRing(g, getLocalBounds().toFloat(), *this, theme.metrics.cornerRadiusSmall);
    }
};
// A one-pixel, click-through child, so test mode can read the light without this header carrying its interface.
class RowLightsState
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit RowLightsState(const DrumRowLabels& labels)
        : labels_(labels) {
        setComponentID("drumRowLights");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override { labels_.addTestModeState(into); }

private:
    const DrumRowLabels& labels_;
};

} // namespace

DrumRowLabels::DrumRowLabels()
    : lights_(std::make_unique<HitLights>(*this))
    , testState_(std::make_unique<RowLightsState>(*this)) {
    addAndMakeVisible(*testState_);
    testState_->setBounds(0, 0, 1, 1);
    lights_->read = [this](const HitLights::Emit& emit) {
        // Every pad, shown or not, so a pad shown again does not light for hits struck while it was hidden.
        if (padHits_)
            for (int pad = 0; pad < synth::drums::kMaxPads; ++pad)
                emit(pad, padHits_(pad));
    };
    lights_->onChanged = [this](int pad) {
        for (const auto& [index, note] : padNotes_)
            if (index == pad)
                for (const auto& row : rows_)
                    if (row.lane.pitch == note)
                        repaint(0, row.top, getWidth(), row.height);
    };
}

DrumRowLabels::~DrumRowLabels() = default;

// The rows are rebuilt on every kit read, so only another kit counts as new: its counters are old news.
void DrumRowLabels::setKit(const KitRows* kit) {
    const void* source = kit != nullptr ? kit->hitSource : nullptr;
    const bool changed = source != hitSource_;
    hitSource_ = source;
    padHits_ = kit != nullptr ? kit->padHits : nullptr;
    padNotes_.clear();
    if (kit != nullptr)
        for (const auto& pad : kit->pads)
            if (pad.shown)
                padNotes_.emplace_back(pad.index, pad.note);
    if (changed) {
        lights_->rebaseline();
        repaint();
    }
}

float DrumRowLabels::lightLevel(int pitch) const {
    float level = 0.0f;
    for (const auto& [pad, note] : padNotes_)
        if (note == pitch)
            level = std::max(level, lights_->level(pad));
    return level;
}

void DrumRowLabels::addTestModeState(juce::DynamicObject& into) const {
    juce::StringArray lit, hits;
    for (const auto& row : rows_)
        if (lightLevel(row.lane.pitch) > 0.0f)
            lit.add(juce::String(row.lane.pitch));
    for (const auto& [pad, note] : padNotes_)
        if (const auto count = padHits_ ? synth::drums::padHitCount(padHits_(pad)) : 0u; count > 0)
            hits.add(juce::String(note) + ":" + juce::String(count));
    into.setProperty("litRows", lit.joinIntoString(","));
    into.setProperty("rowHits", hits.joinIntoString(","));
}

void DrumRowLabels::nameToggles(Controls& controls, const juce::String& name) {
    controls.mute->setTitle("Mute " + name);
    controls.mute->setTooltip("Mute " + name + ": silence this drum without deleting its hits");
    controls.solo->setTitle("Solo " + name);
    controls.solo->setTooltip("Solo " + name + ": hear only the soloed drums");
}

DrumRowLabels::Controls& DrumRowLabels::controlsFor(const DrumLane& lane) {
    auto& controls = controls_[lane.pitch];
    if (controls.mute != nullptr)
        return controls;

    controls.mute = std::make_unique<juce::TextButton>("M");
    controls.solo = std::make_unique<juce::TextButton>("S");
    controls.name = std::make_unique<NameButton>(lane.name);
    addChildComponent(*controls.name);
    const int pitch = lane.pitch;
    controls.name->setComponentID("drumRowName" + juce::String(pitch));
    controls.name->setTitle(lane.name + " row");
    static_cast<NameButton&>(*controls.name).onPress = [this, pitch] {
        if (onRowPressed)
            onRowPressed(pitch);
    };
    static_cast<NameButton&>(*controls.name).onContextMenu = [this, pitch](juce::Point<int> p) {
        if (onRowContextMenu)
            onRowContextMenu(pitch, p);
    };
    controls.name->onClick = [this, pitch] {
        if (onRowClicked)
            onRowClicked(pitch);
    };
    for (auto* button : {controls.mute.get(), controls.solo.get()}) {
        button->setClickingTogglesState(true);
        button->setMouseClickGrabsKeyboardFocus(false);
        addChildComponent(*button);
    }
    controls.mute->setComponentID("drumRowMute" + juce::String(pitch));
    controls.mute->onClick = [this, pitch] {
        if (onMuteToggled)
            onMuteToggled(pitch, controls_[pitch].mute->getToggleState());
    };
    controls.solo->setComponentID("drumRowSolo" + juce::String(pitch));
    controls.solo->onClick = [this, pitch] {
        if (onSoloToggled)
            onSoloToggled(pitch, controls_[pitch].solo->getToggleState());
    };
    nameToggles(controls, lane.name);
    applyThemeColours();
    return controls;
}

void DrumRowLabels::setRows(std::vector<Row> rows) {
    rows_ = std::move(rows);
    for (const auto& row : rows_) {
        auto& controls = controlsFor(row.lane);
        controls.mute->setToggleState(row.muted, juce::dontSendNotification);
        controls.solo->setToggleState(row.soloed, juce::dontSendNotification);
        controls.name->setToggleState(row.selected, juce::dontSendNotification);
        controls.name->setButtonText(row.lane.name); // a pad takes its sound's name when the sound is swapped
        nameToggles(controls, row.lane.name);
        controls.name->setTitle(row.lane.name + " row" + row.detail);
        controls.name->setTooltip("Select " + row.lane.name.substring(0, 24) +
                                  ". Right-click or Shift+F10: its length and swing");
        controls.name->setDescription("The lanes under the grid edit this drum's hits");
        static_cast<NameButton&>(*controls.name).alpha = (row.dimmed ? kDimmedAlpha : 1.0f) * row.alpha;
    }
    // A row that is gone takes its buttons with it, so the Tab order never holds a hidden drum.
    for (auto it = controls_.begin(); it != controls_.end();) {
        const bool kept =
            std::any_of(rows_.begin(), rows_.end(), [&](const Row& r) { return r.lane.pitch == it->first; });
        it = kept ? std::next(it) : controls_.erase(it);
    }
    layoutControls();
    repaint();
}

juce::Button* DrumRowLabels::getMuteButton(int pitch) const {
    const auto it = controls_.find(pitch);
    return it == controls_.end() ? nullptr : it->second.mute.get();
}

juce::Button* DrumRowLabels::getSoloButton(int pitch) const {
    const auto it = controls_.find(pitch);
    return it == controls_.end() ? nullptr : it->second.solo.get();
}

juce::Button* DrumRowLabels::getNameButton(int pitch) const {
    const auto it = controls_.find(pitch);
    return it == controls_.end() ? nullptr : it->second.name.get();
}

std::optional<DrumRowLabels::ControlRef> DrumRowLabels::controlOf(const juce::Component* component) const {
    for (const auto& [pitch, controls] : controls_)
        for (int column = 0; column < 3; ++column)
            if (component != nullptr && getControl(pitch, column) == component)
                return ControlRef{pitch, column};
    return std::nullopt;
}

juce::Button* DrumRowLabels::getControl(int pitch, int column) const {
    return column == 0 ? getNameButton(pitch) : column == 1 ? getMuteButton(pitch) : getSoloButton(pitch);
}

void DrumRowLabels::layoutControls() {
    for (const auto& row : rows_) {
        auto& controls = controls_[row.lane.pitch];
        // A row mid-grow or mid-shrink has no room for buttons yet; they appear once it is whole.
        const bool whole = row.height >= 20 && row.alpha >= 0.999f;
        auto strip = juce::Rectangle<int>(0, row.top, getWidth(), row.height).withTrimmedRight(kRightPad);
        const int h = juce::jmin(18, row.height);
        const auto solo = strip.removeFromRight(kToggleWidth).withSizeKeepingCentre(kToggleWidth, h);
        strip.removeFromRight(kToggleGap);
        const auto mute = strip.removeFromRight(kToggleWidth).withSizeKeepingCentre(kToggleWidth, h);
        controls.mute->setBounds(mute);
        controls.solo->setBounds(solo);
        controls.mute->setVisible(whole);
        controls.solo->setVisible(whole);
        const auto nameArea = juce::Rectangle<int>(0, row.top, getWidth(), row.height)
                                  .withTrimmedLeft(kNameLeft - kNameInset)
                                  .withTrimmedRight(2 * kToggleWidth + kToggleGap + kRightPad + 2)
                                  .withTrimmedBottom(kNameRowGap);
        controls.name->setBounds(nameArea);
        controls.name->setVisible(row.height > 0);
    }
}

void DrumRowLabels::resized() { layoutControls(); }

void DrumRowLabels::applyThemeColours() {
    const auto& c = synth::theme::themeOf(*this).colors;
    for (auto& [pitch, controls] : controls_) {
        controls.mute->setColour(juce::TextButton::buttonOnColourId, c.trackMuteOn);
        controls.mute->setColour(juce::TextButton::textColourOnId, c.bg0);
        controls.solo->setColour(juce::TextButton::buttonOnColourId, c.trackSoloOn);
        controls.solo->setColour(juce::TextButton::textColourOnId, c.bg0);
    }
}

void DrumRowLabels::lookAndFeelChanged() { applyThemeColours(); }

void DrumRowLabels::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.fillAll(theme.colors.surface);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
    for (const auto& row : rows_) {
        if (row.height <= 0)
            continue;
        const auto bounds = juce::Rectangle<int>(0, row.top, getWidth(), row.height);
        const float alpha = (row.dimmed ? kDimmedAlpha : 1.0f) * row.alpha;
        const auto dot = juce::Rectangle<float>((float)kDotLeft, (float)bounds.getCentreY() - kDotDiameter * 0.5f,
                                                (float)kDotDiameter, (float)kDotDiameter);
        if (const float lit = lightLevel(row.lane.pitch) * alpha; lit > 0.0f) {
            // The selected row's name is drawn in the accent, and its focus ring is accent too.
            const auto words = row.selected ? theme.colors.accent : theme.colors.textPrimary;
            paintHitLight(g, bounds.toFloat().reduced(1.0f), theme.metrics.cornerRadiusSmall, theme.colors.surface,
                          row.lane.colour, {words, theme.colors.textPrimary}, lit);
            g.setColour(theme.colors.surface);
            g.fillEllipse(dot.expanded(1.5f));
        }
        g.setColour(row.lane.colour.withAlpha(alpha));
        g.fillEllipse(dot);
    }
    g.setColour(theme.colors.border);
    g.drawVerticalLine(getWidth() - 1, 0.0f, (float)getHeight());
}

} // namespace synth::ui
