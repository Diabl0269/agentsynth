#include "UI/Graph/CardWidgets/PitchKeyPill.h"
#include "Music/SongKey.h"
#include "UI/Graph/CardWidgets/PitchLandingMarks.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyPicker/FollowKeyPicker.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ReadableText.h"

namespace synth::ui {

namespace {
constexpr float kFontHeight = 10.5f;
constexpr float kRadius = PitchKeyPill::kHeight * 0.5f;
constexpr double kMotionMs = 110.0;
constexpr const char* kTip = "Pitch movement lands on the key; the knobs stay put.";

using Theme = synth::theme::AppLookAndFeel;
} // namespace

// Its tooltip opens with the key it lands on, which changes under it; the text the card and MIDI Learn set stays below.
class PitchKeyPill::Switch : public midilearn::RightClickSafeButton<juce::ToggleButton> {
public:
    juce::String getTooltip() override {
        const auto rest = juce::ToggleButton::getTooltip();
        return keyLine.isEmpty() ? rest : keyLine + " " + rest;
    }

    void paintButton(juce::Graphics& g, bool, bool) override {
        const auto& pill = *static_cast<PitchKeyPill*>(getParentComponent());
        const auto& c = synth::theme::themeOf(*this).colors;
        g.setColour(ButtonStateEase::mix(findColour(textColourId), c.bg0, pill.getFill()));
        g.setFont(Theme::uiFont(kFontHeight));
        g.drawText(pill.getWord(), getLocalBounds(), juce::Justification::centred, false);
        paintFocusRing(g, getLocalBounds().toFloat(), *this, kRadius);
    }

    juce::String keyLine;
};

class PitchKeyPill::Arrow : public juce::Button {
public:
    Arrow()
        : juce::Button("Choose key") {
        setTitle("Choose key");
    }

    void paintButton(juce::Graphics& g, bool, bool) override {
        const auto& pill = *static_cast<PitchKeyPill*>(getParentComponent());
        const auto& c = synth::theme::themeOf(*this).colors;
        const auto ink = ButtonStateEase::mix(findColour(juce::ToggleButton::textColourId), c.bg0, pill.getFill())
                             .withMultipliedAlpha(pill.getReveal());
        const auto area = getLocalBounds().toFloat();
        g.setColour(ink.withMultipliedAlpha(0.45f));
        g.fillRect(area.withWidth(1.0f).reduced(0.0f, 4.0f));
        juce::Path chevron;
        const auto centre = area.getCentre().translated(-1.0f, 0.5f);
        chevron.startNewSubPath(centre.translated(-3.0f, -1.5f));
        chevron.lineTo(centre.translated(0.0f, 1.5f));
        chevron.lineTo(centre.translated(3.0f, -1.5f));
        g.setColour(ink);
        g.strokePath(chevron, juce::PathStrokeType(1.4f));
        paintFocusRing(g, area, *this, kRadius);
    }
};

// The picker and the song key last shown; kept here so the many files that include the header need neither.
struct PitchKeyPill::Key {
    FollowKeyPicker picker;
    std::optional<MusicalScale> song;
};

PitchKeyPill::PitchKeyPill(PitchKeySwitch& pitchKey)
    : pitchKey_(pitchKey)
    , switch_(std::make_unique<Switch>())
    , arrow_(std::make_unique<Arrow>())
    , key_(std::make_unique<Key>()) {
    setComponentID("pitchKeyPill");
    switch_->setButtonText("Song key");
    switch_->setTitle("Song key");
    switch_->setTooltip(kTip);
    addAndMakeVisible(*switch_);
    addChildComponent(*arrow_);
    arrow_->onClick = [this] {
        key_->picker.open(*arrow_, {pitchKey_.followsSongKey(), key_->song, pitchKey_.getOwnKey(), {}, "Key"});
    };
    switch_->onClick = [this] { refresh(key_->song); }; // after the attachment has written the parameter
    key_->picker.onPickOwn = [this](std::optional<MusicalScale> key) {
        edit([this, key] { pitchKey_.setOwnKey(key); });
    };
    key_->picker.onFollow = [this] { edit([this] { pitchKey_.followSongKey(); }); };
}

PitchKeyPill::~PitchKeyPill() = default;

juce::ToggleButton& PitchKeyPill::getSwitch() noexcept { return *switch_; }
juce::Button& PitchKeyPill::getArrow() noexcept { return *arrow_; }
FollowKeyPicker& PitchKeyPill::getPicker() noexcept { return key_->picker; }

void PitchKeyPill::setAnchor(float anchor) {
    anchor_ = anchor;
    resized();
}

void PitchKeyPill::markLandingsOn(juce::Slider& knob) { marks_ = std::make_unique<PitchLandingMarks>(knob); }

PitchKey PitchKeyPill::landingKey() const {
    const bool lands = pitchKey_.isOn() && *pitchKey_.idleReason() == 0;
    const auto key = lands ? pitchKey_.resolvedKey(key_->song) : std::nullopt;
    return key.has_value() ? PitchKey{true, key->rootPitchClass, key->mask} : PitchKey{};
}

void PitchKeyPill::edit(const std::function<void()>& change) {
    if (recordEdit)
        recordEdit(change);
    else
        change();
    refresh(key_->song);
}

// Off, the word still says which key the switch would turn on. The arrow stays while there is no key: it is the way
// out of "No key".
void PitchKeyPill::refresh(const std::optional<MusicalScale>& songKey) {
    key_->song = songKey;
    const bool on = pitchKey_.isOn();
    const bool follows = pitchKey_.followsSongKey();
    const juce::String idle = pitchKey_.idleReason();
    const auto key = pitchKey_.resolvedKey(songKey);
    const bool lands = on && idle.isEmpty() && key.has_value();
    const juce::String word = on && !lands ? "No key" : follows ? "Song key" : "Own key";
    const auto name = key.has_value() ? keyDisplayName(*key) : juce::String(follows ? "No key" : "No scale");
    const juce::String keyLine = idle.isNotEmpty()  ? idle
                                 : !key.has_value() ? juce::String(follows ? "The song has no key." : "No key chosen.")
                                                    : name + (follows ? ", the song key." : ", its own key.");
    if (word != word_ || keyLine != switch_->keyLine) {
        word_ = word;
        switch_->keyLine = keyLine;
        switch_->setButtonText(word);
        switch_->setDescription(idle.isNotEmpty() ? idle : (follows ? "Follows the song key, " : "Own key, ") + name);
        arrow_->setTooltip(keyLine + " Click to choose a key.");
        arrow_->setDescription(name);
        repaint();
    }
    if (marks_ != nullptr)
        marks_->setShown(lands);
    moveTo({on ? 1.0f : 0.0f, lands ? 1.0f : 0.0f});
}

void PitchKeyPill::moveTo(Look target) {
    const bool first = !seeded_;
    seeded_ = true;
    if (!first && target.reveal == target_.reveal && target.fill == target_.fill)
        return;
    target_ = target;
    const double ms = motionMs(kMotionMs, 0.0);
    if (first || ms <= 0.0 || !FadeVisibility::canAnimateIn(this)) {
        motion_.stop(vblank_);
        setLook(target);
        return;
    }
    const auto from = now_;
    motion_.start(vblank_, ms, easeOutCubic, [this, from](float t) {
        setLook({lerp(from.reveal, target_.reveal, t), lerp(from.fill, target_.fill, t)});
    });
}

// The arrow takes no press and no Tab until the switch is on; it is drawn out while it leaves.
void PitchKeyPill::setLook(Look look) {
    now_ = look;
    arrow_->setVisible(look.reveal > 0.0f);
    arrow_->setEnabled(target_.reveal > 0.0f);
    resized();
    repaint();
}

juce::Rectangle<int> PitchKeyPill::getPillBounds() const {
    const int width = kSwitchWidth + juce::roundToInt((float)kArrowWidth * now_.reveal);
    const int x = juce::roundToInt((float)(getWidth() - width) * anchor_);
    return {x, (getHeight() - kHeight) / 2, width, kHeight};
}

void PitchKeyPill::resized() {
    auto pill = getPillBounds();
    switch_->setBounds(pill.removeFromLeft(kSwitchWidth));
    arrow_->setBounds(pill);
}

bool PitchKeyPill::hitTest(int x, int y) { return getPillBounds().contains(x, y); }

// One body under both halves. A lit half whose ring is showing steps in from that ring and leaves the other half whole.
void PitchKeyPill::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& c = theme.colors;
    const auto tick = switch_->findColour(juce::ToggleButton::tickColourId);
    const auto rest = synth::theme::nudgeToContrast(switch_->findColour(juce::ToggleButton::tickDisabledColourId),
                                                    {c.surface, c.bg0}, 3.0);
    const auto hover = ButtonStateEase::update(*switch_, switch_->isOver(), false).hover;
    const auto fill = ButtonStateEase::mix(c.surface, tick, now_.fill);
    const auto line = ButtonStateEase::mix(ButtonStateEase::mix(rest, tick, 0.5f * hover), tick, now_.reveal);
    const auto body = getPillBounds().toFloat().reduced(0.5f);
    const auto drawBody = [&](juce::Rectangle<float> area) {
        g.setColour(fill);
        g.fillRoundedRectangle(area, area.getHeight() * 0.5f);
        g.setColour(line);
        g.drawRoundedRectangle(area, area.getHeight() * 0.5f, theme.metrics.borderWidth);
    };
    for (const auto* half :
         {static_cast<const juce::Button*>(switch_.get()), static_cast<const juce::Button*>(arrow_.get())}) {
        const auto area = half->getBounds().toFloat();
        if (area.isEmpty())
            continue;
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(half->getBounds());
        const auto stepped = focusSteppedFill(*half, theme, area, area, now_.fill);
        drawBody(stepped == area ? body : stepped);
    }
}

} // namespace synth::ui
