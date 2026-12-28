#include "FittingKeysList.h"

#include "Music/SongKey.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/Suggested.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kLabelHeight = 16;
constexpr int kRowHeight = 20;
constexpr int kButtonHeight = 22;
constexpr int kGap = 2;

bool sameRows(const std::vector<FittingKey>& a, const std::vector<FittingKey>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
        return synth::sameKey(x.key, y.key) && x.fitting == y.fitting && x.total == y.total;
    });
}
} // namespace

class FittingKeysList::Row final : public juce::Button {
public:
    explicit Row(const FittingKey& key)
        : juce::Button(synth::keyDisplayName(key.key))
        , fit_(juce::String(key.fitting) + " of " + juce::String(key.total) + " fit") {
        setTitle(getName() + ", " + fit_);
        setTooltip("Make " + getName() + " this clip's key: " + fit_);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (!key.isKeyCode(juce::KeyPress::returnKey))
            return false; // Space stays the transport's
        if (onClick)
            onClick();
        return true;
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const auto& theme = synth::theme::themeOf(*this);
        const auto& c = theme.colors;
        const auto bounds = getLocalBounds().toFloat();
        const float radius = theme.metrics.cornerRadiusSmall;
        if (getToggleState() || highlighted || down) {
            g.setColour(c.accent.withAlpha(getToggleState() ? 0.24f : (down ? 0.18f : 0.12f)));
            g.fillRoundedRectangle(bounds, radius);
        }
        auto text = getLocalBounds().reduced(6, 0);
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        g.setColour(c.textMuted);
        g.drawText(fit_, text, juce::Justification::centredRight, false);
        g.setColour(c.textPrimary);
        g.drawText(getName(), text.withTrimmedRight(56), juce::Justification::centredLeft, true);
        paintFocusRing(g, bounds, *this, radius);
    }

private:
    juce::String fit_;
};

FittingKeysList::FittingKeysList() {
    setComponentID("scaleAssistFittingKeys");
    setTitle("Keys that fit these notes");
    addAndMakeVisible(useForSong_);
    useForSong_.setComponentID("scaleAssistUseForSongButton");
    useForSong_.setTooltip("Also make the marked key the song's key");
    useForSong_.onClick = [this] {
        if (const int chosen = chosenIndex(); chosen >= 0 && onUseForSong)
            onUseForSong(synth::MusicalScale(keys_[(std::size_t)chosen].key)); // a copy: the list may change under it
    };
}

FittingKeysList::~FittingKeysList() = default;

void FittingKeysList::setKeys(std::vector<FittingKey> keys) {
    if (sameRows(keys, keys_))
        return;
    keys_ = std::move(keys);
    rows_.clear();
    for (const auto& key : keys_) {
        auto row = std::make_unique<Row>(key);
        row->setComponentID("scaleAssistFittingKey" + juce::String((int)rows_.size()));
        row->onClick = [this, scale = key.key] {
            const auto picked = scale;
            if (onPick)
                onPick(picked);
        };
        addAndMakeVisible(*row);
        rows_.push_back(std::move(row));
    }
    setPicked(picked_);
    resized();
    repaint();
}

int FittingKeysList::chosenIndex() const {
    for (std::size_t i = 0; i < keys_.size(); ++i)
        if (picked_.has_value() && synth::sameKey(*picked_, keys_[i].key))
            return (int)i;
    return keys_.empty() ? -1 : 0;
}

void FittingKeysList::setPicked(const std::optional<synth::MusicalScale>& key) {
    picked_ = key;
    const int chosen = chosenIndex();
    for (std::size_t i = 0; i < rows_.size(); ++i)
        rows_[i]->setToggleState((int)i == chosen, juce::dontSendNotification);
}

int FittingKeysList::naturalHeight() const {
    return kLabelHeight + kGap + (int)rows_.size() * kRowHeight + kGap + kButtonHeight;
}

juce::Button& FittingKeysList::rowForTest(int index) { return *rows_[(std::size_t)index]; }

void FittingKeysList::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    auto label = getLocalBounds().removeFromTop(kLabelHeight);
    g.setColour(c.accent);
    g.fillEllipse(juce::Rectangle<float>(kSuggestedDotSize, kSuggestedDotSize)
                      .withPosition(1.0f, (float)label.getCentreY() - kSuggestedDotSize * 0.5f));
    g.setColour(c.textPrimary);
    g.setFont(juce::Font(juce::FontOptions(11.5f)));
    g.drawText("Keys that fit these notes", label.withTrimmedLeft(12), juce::Justification::centredLeft, true);
}

void FittingKeysList::resized() {
    int y = kLabelHeight + kGap;
    for (auto& row : rows_) {
        row->setBounds(0, y, getWidth(), kRowHeight);
        y += kRowHeight;
    }
    useForSong_.setBounds(0, y + kGap, getWidth(), kButtonHeight);
}

} // namespace synth::ui
