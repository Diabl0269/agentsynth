#include "UI/Timeline/MakeASoundPanel.h"

#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr float kTileCorner = 8.0f;
constexpr int kButtonHeight = 26;

using Kind = synth::makeasound::Kind;

constexpr Kind kTileOrder[] = {Kind::Grains, Kind::Looped, Kind::Slices, Kind::NewClip};

juce::String blurbFor(Kind kind) {
    switch (kind) {
    case Kind::Grains:
        return "A cloud of tiny grains drifts through your clip. Hold a key.";
    case Kind::Looped:
        return "Your clip loops on every key, so you can play it as notes.";
    case Kind::Slices:
        return "One piece per key, and a clip that plays them back.";
    case Kind::NewClip:
        return "The sound as one clip on a new audio track.";
    }
    return {};
}

juce::String tileId(Kind kind) {
    switch (kind) {
    case Kind::Grains:
        return "makeASoundGrains";
    case Kind::Looped:
        return "makeASoundLooped";
    case Kind::Slices:
        return "makeASoundSlices";
    case Kind::NewClip:
        return "makeASoundNewClip";
    }
    return {};
}
} // namespace

MakeASoundTile::MakeASoundTile(synth::makeasound::Kind kind, const juce::String& blurb)
    : kind_(kind)
    , title_(synth::makeasound::title(kind))
    , blurb_(blurb) {
    setComponentID(tileId(kind));
    setWantsKeyboardFocus(true);
    setTitle(title_);
    listen_.setComponentID(getComponentID() + "Listen");
    create_.setComponentID(getComponentID() + "Create");
    listen_.setTitle("Listen to " + title_);
    create_.setTitle("Create " + title_);
    setButtonTooltip(listen_, kind == Kind::NewClip  ? "Hear the clip first"
                              : kind == Kind::Slices ? "Hear the slices in order"
                                                     : "Hear it for a few notes first");
    setButtonTooltip(create_, "Make a track with it");
    for (auto* button : {&listen_, &create_}) {
        button->setWantsKeyboardFocus(true);
        addAndMakeVisible(*button);
    }
    listen_.onClick = [this] {
        if (onListen)
            onListen();
    };
    create_.onClick = [this] {
        if (onCreate)
            onCreate();
    };
    setReady(false);
}

void MakeASoundTile::setReady(bool ready) {
    listen_.setEnabled(ready);
    create_.setEnabled(ready);
}

void MakeASoundTile::lookAndFeelChanged() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    for (auto* button : {&listen_, &create_})
        synth::theme::applyChipStyle(*button, colours, {colours.surface});
}

void MakeASoundTile::resized() {
    auto area = getLocalBounds().reduced(kPad);
    auto row = area.removeFromBottom(kButtonHeight);
    listen_.setBounds(row.removeFromLeft((row.getWidth() - kPad) / 2));
    row.removeFromLeft(kPad);
    create_.setBounds(row);
}

void MakeASoundTile::paint(juce::Graphics& g) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(colours.surfaceHi);
    g.fillRoundedRectangle(bounds, kTileCorner);
    g.setColour(colours.border);
    g.drawRoundedRectangle(bounds, kTileCorner, 1.0f);

    auto text = getLocalBounds().reduced(kPad);
    g.setColour(colours.textPrimary);
    g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    g.drawText(title_, text.removeFromTop(20), juce::Justification::centredLeft, true);
    text.removeFromTop(4);
    g.setColour(colours.textMuted);
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    g.drawFittedText(blurb_, text.withTrimmedBottom(kButtonHeight + kPad), juce::Justification::topLeft, 3,
                     1.0f); // wraps rather than squeezing
}

void MakeASoundTile::paintOverChildren(juce::Graphics& g) {
    paintFocusRing(g, getLocalBounds().toFloat(), *this, kTileCorner);
}

bool MakeASoundTile::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::spaceKey) && !key.getModifiers().isAnyModifierKeyDown()) {
        if (listen_.isEnabled() && onListen)
            onListen();
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey) && !key.getModifiers().isAnyModifierKeyDown()) {
        if (create_.isEnabled() && onCreate)
            onCreate();
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::rightKey)) {
        if (onMove)
            onMove(key.isKeyCode(juce::KeyPress::leftKey) ? -1 : 1);
        return true;
    }
    return false;
}

MakeASoundPanel::MakeASoundPanel(juce::String sentence)
    : sentence_(std::move(sentence)) {
    setComponentID("makeASoundPanel");
    setTitle("Make a sound");
    setDescription(sentence_);
    setFocusContainerType(juce::Component::FocusContainerType::keyboardFocusContainer);
    for (const auto kind : kTileOrder) {
        auto tile = std::make_unique<MakeASoundTile>(kind, blurbFor(kind));
        auto* raw = tile.get();
        raw->onListen = [this, kind] {
            if (onListen)
                onListen(kind);
        };
        raw->onCreate = [this, kind] {
            if (onCreate)
                onCreate(kind);
        };
        raw->onMove = [this, raw](int direction) { moveFrom(*raw, direction); };
        addAndMakeVisible(*raw);
        tiles_.push_back(std::move(tile));
    }
    status_ = "Preparing the sound...";
    const int count = (int)tiles_.size();
    setSize(kPad * (count + 1) + kTileWidth * count,
            kPad * 4 + kSentenceHeight + MakeASoundTile::kHeight + kStatusHeight);
}

MakeASoundPanel::~MakeASoundPanel() {
    if (onClosing)
        onClosing();
}

void MakeASoundPanel::onPopoverCancel() {
    if (onClosing)
        onClosing();
}

void MakeASoundPanel::setReady(bool ready, const juce::String& message) {
    ready_ = ready;
    for (auto& tile : tiles_)
        tile->setReady(ready);
    status_ = message.isNotEmpty() ? message
              : ready              ? "Listen plays the instruments on C3, E3 and G3."
                                   : "Preparing the sound...";
    repaint();
}

MakeASoundTile* MakeASoundPanel::tile(synth::makeasound::Kind kind) {
    for (auto& each : tiles_)
        if (each->kind() == kind)
            return each.get();
    return nullptr;
}

void MakeASoundPanel::focusFirstTile() {
    if (!tiles_.empty())
        tiles_.front()->grabKeyboardFocus();
}

void MakeASoundPanel::moveFrom(MakeASoundTile& from, int direction) {
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].get() == &from) {
            const auto next = std::clamp((int)i + direction, 0, (int)tiles_.size() - 1);
            lastMovedTo_ = next;
            tiles_[(size_t)next]->grabKeyboardFocus();
            return;
        }
}

void MakeASoundPanel::resized() {
    auto area = getLocalBounds().reduced(kPad);
    area.removeFromTop(kSentenceHeight + kPad); // the sentence and the status line, painted by paint()
    area.removeFromBottom(kStatusHeight + kPad);
    for (auto& tile : tiles_) {
        tile->setBounds(area.removeFromLeft(kTileWidth));
        area.removeFromLeft(kPad);
    }
}

void MakeASoundPanel::paint(juce::Graphics& g) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    const auto area = getLocalBounds().reduced(kPad);
    const auto status = area.withTop(area.getBottom() - kStatusHeight);
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    g.setColour(colours.textPrimary);
    g.drawFittedText(sentence_, area.withHeight(kSentenceHeight), juce::Justification::centredLeft, 1);
    g.setColour(colours.textMuted);
    g.drawText(status_, status, juce::Justification::centredLeft, true);
}

} // namespace synth::ui
