#include "UI/Layout/FollowKeyField.h"
#include "Music/SongKey.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

// U+00B7 MIDDLE DOT between the parts, as the transport bar's design writes it.
const juce::String& dot() {
    static const juce::String text = juce::String::fromUTF8(" \xc2\xb7 ");
    return text;
}

juce::String keyText(const std::optional<MusicalScale>& key, const char* none) {
    return key.has_value() ? keyDisplayName(*key) : juce::String(none);
}

} // namespace

FollowKeyField::FollowKeyField() {
    setTitle("Key");
    onOpen = [this] { openPicker(); };
    picker_.onPickOwn = [this](std::optional<MusicalScale> key) {
        if (onPickOwn)
            onPickOwn(key);
    };
    picker_.onFollow = [this] {
        if (onFollow)
            onFollow();
    };
    refreshLook();
}

FollowKeyField::~FollowKeyField() = default;

// A follower glows only when the key it plays moved under it (the song key changed, an undo put it back), never on
// its own first look or when the user switches between following and an own key.
void FollowKeyField::setState(bool following, const std::optional<MusicalScale>& songKey,
                              const std::optional<MusicalScale>& ownKey) {
    const bool glow = seeded_ && following && following_ && !sameKey(songKey, songKey_);
    const bool changed =
        !seeded_ || following != following_ || !sameKey(songKey, songKey_) || !sameKey(ownKey, ownKey_);
    seeded_ = true;
    following_ = following;
    songKey_ = songKey;
    ownKey_ = ownKey;
    if (changed)
        refreshLook();
    if (glow)
        startGlow();
}

void FollowKeyField::setWhat(const juce::String& what, const juce::String& purpose) {
    what_ = what;
    purpose_ = purpose;
    refreshLook();
}

// The text, its colour, the tooltip and what a screen reader hears all say whether the key is followed or owned.
void FollowKeyField::refreshLook() {
    setKey(following_ ? songKey_ : ownKey_);
    const auto& colours = synth::theme::themeOf(*this).colors;
    juce::String text;
    if (following_) {
        text = "Song key" + dot() + keyText(songKey_, "No key");
        setTooltip(purpose_ + (purpose_.isEmpty() ? "" : " ") +
                   "Following the song key. Click to give this its own key.");
        setTitle(what_ + ", following song key");
        setDescription("Following song key, " + keyText(songKey_, "no key"));
        setColour(juce::ComboBox::textColourId, colours.textMuted);
    } else {
        text = keyText(ownKey_, "No scale") + dot() + "own";
        setTooltip(purpose_ + (purpose_.isEmpty() ? "" : " ") + "Own key. Choose Follow song key to follow again.");
        setTitle(what_ + ", own key");
        setDescription("Own key, " + keyText(ownKey_, "no scale"));
        setColour(juce::ComboBox::textColourId, colours.textPrimary);
    }
    if (getText() != text)
        setText(text, juce::dontSendNotification);
    repaint();
}

void FollowKeyField::lookAndFeelChanged() {
    KeyField::lookAndFeelChanged();
    refreshLook();
}

void FollowKeyField::openPicker() {
    picker_.launcher = pickerLauncher;
    picker_.open(*this, {following_, songKey_, ownKey_, userScales_, what_});
}

// 300 ms from full to nothing; under reduced motion (or Off) the text just changes.
void FollowKeyField::startGlow() {
    if (prefersReducedMotion() || animationsOff())
        return;
    glow_ = 1.0f;
    glowAnim_.start(vblank_, kGlowMs, easeOutCubic, [this](float t) {
        glow_ = 1.0f - t;
        repaint();
    });
    repaint();
}

void FollowKeyField::finishGlowForTest() { glowAnim_.completeForTest(); }

void FollowKeyField::paintOverChildren(juce::Graphics& g) {
    KeyField::paintOverChildren(g);
    if (glow_ <= 0.0f)
        return;
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(accent.withAlpha(0.25f * glow_));
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(accent.withAlpha(glow_));
    g.drawRoundedRectangle(area, 4.0f, 1.5f);
}

} // namespace synth::ui
