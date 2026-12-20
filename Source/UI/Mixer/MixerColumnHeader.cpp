// MixerColumnHeader.cpp -- the constructor and destructor of MixerColumnHeader.h, out of line so the header does not
// pull RestoredColourGlide.h into every file that shows a mixer column.
#include "UI/Mixer/MixerColumnHeader.h"
#include "UI/Layout/IconButton.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Mixer/MixerIconColumns.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Timeline/TrackColour.h"

namespace synth::ui {

MixerColumnHeader::MixerColumnHeader() {
    colourGlide_ = std::make_unique<RestoredColourGlide>(*this);
    setInterceptsMouseClicks(true, false);
    addAndMakeVisible(nameLabel_);
    nameLabel_.setComponentID("mixerColumnHeaderName");
    nameLabel_.setJustificationType(juce::Justification::centredLeft);
    nameLabel_.setMinimumHorizontalScale(1.0f);
    // setRenameEnabled(true) below is what actually arms editing AND the tooltip/AX
    // help text together -- see that method's own comment for why the two must never diverge.
    setRenameEnabled(true);
    // The name label swallows the mouse, but the whole header is the drag handle of a reorderable
    // column -- so the header listens to the label's events too (see mouseDown() below).
    nameLabel_.addMouseListener(this, false);
    nameLabel_.setCursorSource(this);
    addAndMakeVisible(colourDot_);
    colourDotFade_.setShown(false); // faded in once setColour() gives it a colour
    colourDot_.onClick = [this] {
        if (colourDot_.consumeDragFlag())
            return; // the release of a header drag, not a click
        if (onColourClicked)
            onColourClicked(colourDot_.getScreenBounds());
    };
    colourDot_.dragForwarding = {[this](const juce::MouseEvent& e) { mouseDown(e.getEventRelativeTo(this)); },
                                 [this](const juce::MouseEvent& e) { mouseDrag(e.getEventRelativeTo(this)); },
                                 [this](const juce::MouseEvent& e) {
                                     mouseUp(e.getEventRelativeTo(this)); // may rebuild, and destroy, this header
                                     return true;
                                 },
                                 [this] { return reorderHooks.isDragging && reorderHooks.isDragging(); }};
    setColourEditable(false);
    colourGlide_->setOnDirty([this](juce::Rectangle<int>) {
        colourDot_.setColour(getDrawnColour());
        repaint();
    });

    addChildComponent(sourcesButton_);
    sourcesButton_.setIcon(synth::theme::Icon::MixerSources);
    sourcesButton_.setComponentID("mixerSourcesBadge");
    // A helper tip: it says who plays into the channel, which nothing else on screen does, so it keeps showing
    // when Preferences > "Show info tooltips" is off (docs/layout/animation.md#tooltips).
    synth::ui::markHelperTooltip(sourcesButton_);
    // Mostly information (its words are the tooltip and the screen-reader text); activating it selects the
    // channel on the canvas, the same as a click anywhere else on the header.
    sourcesButton_.onClick = [this] {
        if (onHeaderClicked)
            onHeaderClicked();
    };

    // The lit link chip (docs/mixer/channel-link.md): present only while this strip is in a link group; a Tab stop that
    // unlinks on Return or Space. Its tooltip is a helper tip (it says what nothing else on screen says).
    linkChip_ = std::make_unique<IconButton>("mixerLinkChip", synth::theme::Glyph::Link, IconButton::Style::Pill);
    linkFade_ = std::make_unique<FadeVisibility>(std::vector<juce::Component*>{linkChip_.get()});
    addChildComponent(*linkChip_);
    linkChip_->setComponentID("mixerLinkChip");
    linkChip_->setToggleState(true, juce::dontSendNotification);
    synth::ui::markHelperTooltip(*linkChip_);
    linkFade_->setShown(false);
    linkChip_->onClick = [this] {
        if (onLinkChipClicked)
            onLinkChipClicked();
    };

    addChildComponent(receivesBadge_);
    sourcesFade_.onFrame = receivesFade_.onFrame = linkFade_->onFrame = [this] {
        resized();
        repaint();
    };

    addChildComponent(pluginOffBadge_);
    pluginOffBadge_.setComponentID("mixerPluginOffBadge");
    pluginOffBadge_.onClick = [this] {
        if (onPluginOffClicked)
            onPluginOffClicked();
    };
    pluginOffBadge_.setOnFade([this] { resized(); });

    addAndMakeVisible(editOnCanvasButton_);
    editOnCanvasButton_.setComponentID("mixerEditOnCanvas");
    editOnCanvasButton_.onClick = [this] {
        if (onEditOnCanvasClicked)
            onEditOnCanvasClicked();
    };
    refreshEditOnCanvasTexts();

    // Keyboard and screen-reader order. Pinned, because "Edit on canvas" stands to the right of the plugin-off and
    // sources buttons (its icon column) and is still reached before them.
    int order = 0;
    for (juce::Component* part :
         {static_cast<juce::Component*>(&colourDot_), static_cast<juce::Component*>(&nameLabel_),
          static_cast<juce::Component*>(&editOnCanvasButton_), static_cast<juce::Component*>(linkChip_.get()),
          static_cast<juce::Component*>(&pluginOffBadge_), static_cast<juce::Component*>(&sourcesButton_)})
        part->setExplicitFocusOrder(++order);

    nameLabel_.onTextChange = [this] {
        // name_ deliberately NOT updated here -- it stays the last value an external
        // setDisplayName() committed until either a rebuild calls setDisplayName() again with
        // whatever the edit actually produced, or the edit is refused and restoreDisplayName()
        // below puts the label's own text back to it. Firing onNameEdited with the label's live
        // text (not name_) is what lets the handler tell "edited to X" apart from "still Y".
        if (onNameEdited)
            onNameEdited(nameLabel_.getText());
    };
}

MixerColumnHeader::~MixerColumnHeader() = default;

// Left to right: the colour dot (or, on Master and Direct, their kind mark), the name, the badges (plugin-off, sources,
// receives), then the two icon columns the rows below use (MixerIconColumns.h): "Edit on canvas" in the show column
// and, in the right one, the link glyph or a bus's BUS tag (a bus has no track, so never both). Both columns are held
// whenever the button shows, so neither icon moves as a badge comes or goes; a badge only takes width from the name.
MixerColumnHeader::Slots MixerColumnHeader::layoutSlots() const {
    Slots slots;
    auto bounds = getLocalBounds().reduced(0, kInset).withTrimmedLeft(kInset);
    // Held on every header, coloured or not, so every column's name starts at the same x.
    slots.dot = bounds.removeFromLeft(kDotButtonWidth);
    const bool linked = linkedBadgeVisible_ && !busBadgeVisible_;
    const bool canEdit = editOnCanvasButton_.isVisible();
    if (canEdit || linked || busBadgeVisible_) {
        const auto column = bounds.removeFromRight(mixer_columns::kToggleColumnWidth);
        if (busBadgeVisible_)
            slots.badge = column;
        else if (linked)
            slots.badge = column.withSizeKeepingCentre(kLinkBadgeWidth, column.getHeight());
    }
    if (canEdit)
        slots.editOnCanvas = bounds.removeFromRight(mixer_columns::kShowColumnWidth);

    // Each badge opens and closes its slot with its fade, the way the track header's plugin-off badge does.
    const auto opened = [](int width, float progress) {
        return juce::roundToInt(static_cast<float>(width) * progress);
    };
    const int receivesWidth = opened(kReceivesBadgeWidth, receivesFade_.progress());
    const int sourcesWidth = opened(kSourcesBadgeWidth, sourcesFade_.progress());
    const int pluginOffWidth = opened(kSourcesBadgeWidth, pluginOffBadge_.progress());
    const int linkWidth = opened(kLinkChipWidth, linkFade_->progress());
    const bool hasBadges = receivesWidth > 0 || sourcesWidth > 0 || pluginOffWidth > 0 || linkWidth > 0;
    if (canEdit && hasBadges)
        bounds.removeFromRight(kPartGap);
    if (receivesWidth > 0)
        slots.receives = bounds.removeFromRight(receivesWidth);
    if (sourcesWidth > 0)
        slots.sources = bounds.removeFromRight(sourcesWidth);
    if (pluginOffWidth > 0)
        slots.pluginOff = bounds.removeFromRight(pluginOffWidth);
    if (linkWidth > 0)
        slots.link = bounds.removeFromRight(linkWidth);

    // The name keeps off the dot (a part gap: the dot's click target is wider than the 10 px it paints) and
    // a caption gap off the first thing to its right.
    bounds.removeFromLeft(kPartGap);
    if (canEdit || linked || busBadgeVisible_ || hasBadges)
        bounds.removeFromRight(kCaptionGap);
    slots.name = bounds;
    return slots;
}

// A small right-pointing arrow (audio arriving) followed by the sender count.
void MixerReceivesBadge::paint(juce::Graphics& g) {
    auto badge = getLocalBounds().toFloat();
    const auto arrow = badge.removeFromLeft(9.0f);
    g.setColour(synth::theme::themeOf(*this).colors.textPrimary.withAlpha(0.7f));
    g.drawArrow({arrow.getX(), arrow.getCentreY(), arrow.getRight(), arrow.getCentreY()}, 1.2f, 5.0f, 4.0f);
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText(juce::String(count), badge, juce::Justification::centred, false);
}

// A send change rebuilds the column, so the header that holds the new badges was never on screen with the old ones:
// each fade is first put where the replaced header was, then run to what this one holds. FadeVisibility lands at once
// under Animations Off.
void MixerColumnHeader::fadeBadgesFrom(bool hadSources, int receivesCount, bool hadLink) {
    if (receivesFrom_.isEmpty())
        receivesBadge_.count = receivesCount;
    sourcesFade_.snapTo(hadSources);
    sourcesFade_.setShown(sources_.isNotEmpty());
    receivesFade_.snapTo(receivesCount > 0);
    receivesFade_.setShown(!receivesFrom_.isEmpty());
    linkFade_->snapTo(hadLink);
    linkFade_->setShown(!linkedWith_.isEmpty());
    resized();
    repaint();
}

// The words stay while the chip fades out, so the last tooltip never flashes empty.
void MixerColumnHeader::setLinkedWith(const juce::StringArray& otherNames) {
    if (linkedWith_ == otherNames)
        return;
    linkedWith_ = otherNames;
    if (!otherNames.isEmpty())
        refreshLinkChipTexts();
    linkFade_->setShown(!otherNames.isEmpty());
    resized();
    repaint();
}

void MixerColumnHeader::setLinkShortcutText(const juce::String& keys) {
    if (linkShortcut_ == keys)
        return;
    linkShortcut_ = keys;
    if (!linkedWith_.isEmpty())
        refreshLinkChipTexts();
}

void MixerColumnHeader::refreshLinkChipTexts() {
    const auto name = name_.isNotEmpty() ? name_ : juce::String("channel");
    const auto others = linkedWith_.joinIntoString(", ");
    const auto words = "Linked with " + others + ": faders, mute and solo move together. Press to unlink " + name;
    linkChip_->setTitle(name + " linked with " + others);
    linkChip_->setDescription(words);
    linkChip_->setTooltip(formatShortcutHint(words, linkShortcut_));
}

void MixerColumnHeader::setColour(juce::Colour colour, bool restored) {
    if (colour_ == colour)
        return;
    // The dot's slot is always held (layoutSlots()), but a kind mark gives way to a colour, so lay out and
    // repaint. An undo or redo (`restored`) eases a colour change between two visible colours; any other
    // change lands at once.
    const auto was = shownColour();
    colour_ = colour;
    const auto now = shownColour();
    colourGlide_->note(0, was, now, restored && was.getAlpha() > 0 && now.getAlpha() > 0);
    colourDot_.setColour(getDrawnColour());
    colourDotFade_.setShown(colour.getAlpha() > 0);
    resized();
    repaint();
}

// Master's speaker is the Audio Output card's; Direct's cable says audio patched straight through.
void MixerColumnHeader::paintKindMark(juce::Graphics& g, juce::Rectangle<int> area, juce::Colour ink) const {
    synth::theme::paintGlyph(g,
                             kindMark_ == KindMark::Master ? synth::theme::Glyph::Speaker : synth::theme::Glyph::Cable,
                             area.toFloat(), ink);
}

juce::Colour MixerColumnHeader::getDrawnColour() const { return colourGlide_->drawn(0, shownColour()); }

void MixerColumnHeader::glideColourFrom(juce::Colour from) { colourGlide_->glideFrom(0, from, shownColour()); }

// The track rows' mute treatment (TrackColour.h), so a muted channel reads as its muted track does. A mute always
// eases (DrawnMuted.h): it is never a one-frame switch.
juce::Colour MixerColumnHeader::shownColour() const {
    return muteDimmed_ && colour_.getAlpha() > 0 ? synth::ui::dimmedForMute(colour_) : colour_;
}

void MixerColumnHeader::setMuteDimmed(bool dimmed) {
    if (muteDimmed_ == dimmed)
        return;
    const auto was = shownColour();
    muteDimmed_ = dimmed;
    colourGlide_->note(0, was, shownColour(), colour_.getAlpha() > 0);
    colourDot_.setColour(getDrawnColour());
    repaint();
}

void MixerColumnHeader::resized() {
    const auto slots = layoutSlots();
    colourDot_.setBounds(slots.dot);
    sourcesButton_.setBounds(slots.sources);
    receivesBadge_.setBounds(slots.receives);
    pluginOffBadge_.setBounds(slots.pluginOff);
    linkChip_->setBounds(slots.link);
    editOnCanvasButton_.setBounds(slots.editOnCanvas);
    nameLabel_.setBounds(slots.name);
}

IconButton& MixerColumnHeader::getLinkChipForTest() noexcept { return *linkChip_; }

} // namespace synth::ui
