#pragma once

#include "UI/Layout/DragCursor.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/HelperTooltip.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Mixer/MixerHeader/MixerColourDot.h"
#include "UI/Mixer/MixerHeader/MixerIconButton.h"
#include "UI/Mixer/MixerHeader/PluginOffBadge.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TrackShowModuleButton.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

// MixerColumnHeader.h (docs/mixer/panel.md#what-the-mixer-shows): the colour dot + name label +
// click-to-select-macro row shared by MixerColumnComponent, MixerDirectColumn and
// MixerMasterColumn, so the three column kinds don't triplicate the same paint code (root
// CLAUDE.md's "extract a real collaborator class" preference over copy-pasted paint()). Small
// enough to stay header-only, same as the plan's own budget for this file.
//
// Two real buttons sit in the row: the colour dot at the left (click, Return or Space opens the colour picker,
// docs/mixer/panel.md#the-colour-dot) and, only on a channel something plays into, the sources badge at the right
// of the name (hover shows who plays into it, docs/mixer/panel.md#the-sources-badge). Both are Tab stops with a
// screen-reader name and a tooltip. A third, on every channel and Master header, is the target button of the
// timeline's track headers, "Edit on canvas", in the "show" icon column (docs/mixer/edit-on-canvas.md).
//
// The name is also double-click-to-rename in place -- nameLabel_ reuses the exact
// juce::Label(false, true, false) + onTextChange pattern TimelineTrackHeaderComponent::nameLabel_
// already established (Source/UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.cpp), not a bespoke
// text editor, so the two only "double-click a name to rename it" surfaces in the app behave alike. Same accepted
// trade-off that file's own comment documents: a click landing ON the label is consumed by it (never reaches mouseUp()
// below), so onHeaderClicked's "select on canvas" only fires for a click elsewhere in the header. What committing a
// rename actually MEANS (rename the boxing macro, or the strip's own persisted name) is MixerColumnComponent's call,
// via onNameEdited -- this class only hosts the edit gesture.

namespace synth::ui {

class RestoredColourGlide;
class IconButton;

/** The painted arrow and sender count of a header's "receives sends" badge; the header's own words describe it. */
class MixerReceivesBadge : public juce::Component {
public:
    MixerReceivesBadge() {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void paint(juce::Graphics& g) override;
    int count = 0; // the last non-zero sender count, so a fade-out still has it to draw
};

class MixerColumnHeader
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    MixerColumnHeader();
    ~MixerColumnHeader() override; // out of line: RestoredColourGlide is incomplete here

    /** An unset (default-constructed, alpha 0) colour shows no dot -- Master and Direct have no colour of their own
     *  and show their kind mark in its place instead (docs/mixer/panel.md#what-the-mixer-shows). */
    void setColour(juce::Colour colour, bool restored = false);
    /** Dims the dot and stripe while the column's M is lit or ringed; the change eases. */
    void setMuteDimmed(bool dimmed);

    /** What a header with no colour shows in the dot's place: a speaker on Master, a cable on Direct. A painted label
     *  in text grey, not a button: no click, no Tab stop; the column's own name already says what it is. */
    enum class KindMark { None, Master, Direct };
    void setKindMark(KindMark mark) {
        if (kindMark_ == mark)
            return;
        kindMark_ = mark;
        repaint();
    }
    KindMark getKindMark() const noexcept { return kindMark_; }
    /** Where the kind mark is painted; empty when none shows. */
    juce::Rectangle<int> getKindMarkBoundsForTest() const {
        return kindMarkShown() ? layoutSlots().dot : juce::Rectangle<int>();
    }

    /** Whether clicking the dot opens a colour picker. A channel with no track or macro to recolour keeps the dot as
     *  a plain swatch: it still paints and is still named, but takes no click and no focus. */
    void setColourEditable(bool editable, const juce::String& shortcut = {}) {
        colourDot_.setEnabled(editable);
        colourDot_.setWantsKeyboardFocus(editable);
        colourDot_.setTooltip(editable ? formatShortcutHint("Change this channel's colour", shortcut)
                                       : "This channel's colour (nothing here to recolour)");
    }

    /** Where the picker opens, for a click and for the colour key alike. */
    juce::Rectangle<int> getColourDotScreenBounds() const { return colourDot_.getScreenBounds(); }

    /** Fires when the dot is clicked or activated from the keyboard, with the dot's screen bounds (where the picker
     *  opens). Left null for Direct/Master, which have no colour. */
    std::function<void(juce::Rectangle<int>)> onColourClicked;

    /** The names of what plays into this channel, comma-joined (a feeding track, or a bus's feeding strips); empty
     *  hides the sources badge. */
    void setSources(const juce::String& sources) {
        if (sources_ == sources)
            return;
        sources_ = sources;
        const auto words = sources_.isEmpty() ? juce::String() : "Plays into this channel: " + sources_;
        sourcesButton_.setTitle(words);
        sourcesButton_.setDescription(words);
        sourcesButton_.setTooltip(words);
        sourcesFade_.setShown(sources_.isNotEmpty());
        badgesChanged();
    }
    juce::String getSources() const { return sources_; }

    /** The plugins on this channel that were switched off after a crash (their card titles); empty hides the badge.
     *  The same badge, words and fade as the track header's (PluginOffBadge). `snap`: land at once, for a column
     *  built with the panel rather than one whose plugin just changed. */
    void setPluginsOff(const juce::StringArray& titles, bool snap = false) { pluginOffBadge_.setPlugins(titles, snap); }
    /** Fires when the badge is pressed or activated from the keyboard: shows the switched-off plugin's card. */
    std::function<void()> onPluginOffClicked;
    PluginOffBadge& getPluginOffBadge() noexcept { return pluginOffBadge_; }

    /** Fires when the "Edit on canvas" button is clicked or activated from the keyboard. */
    std::function<void()> onEditOnCanvasClicked;

    /** Whether the "Edit on canvas" button shows; off for Direct, which has nothing on the canvas. */
    void setEditOnCanvasShown(bool shown) {
        if (editOnCanvasButton_.isVisible() == shown)
            return;
        editOnCanvasButton_.setVisible(shown);
        resized();
        repaint();
    }

    /** Test seams: the real buttons, so a test drives them through the clicks and keys a live press produces. */
    TrackShowModuleButton& getEditOnCanvasButtonForTest() noexcept { return editOnCanvasButton_; }
    MixerColourDot& getColourDotForTest() noexcept { return colourDot_; }
    MixerIconButton& getSourcesButtonForTest() noexcept { return sourcesButton_; }
    /** Where the link glyph is painted; empty when none shows. */
    juce::Rectangle<int> getLinkBadgeBoundsForTest() const {
        return linkedBadgeVisible_ && !busBadgeVisible_ ? layoutSlots().badge : juce::Rectangle<int>();
    }

    // Named setDisplayName/getDisplayName, not setName/getName -- juce::Component already declares
    // a virtual setName()/getName() pair for its OWN (debug/accessibility) component name, and
    // shadowing it with an unrelated meaning is exactly the kind of trap
    // -Winconsistent-missing-override exists to catch.
    void setDisplayName(const juce::String& name) {
        if (name_ == name)
            return;
        name_ = name;
        // dontSendNotification -- an externally-driven refresh (a rebuild, or restoring the
        // pre-edit name after a refused rename) must never re-fire onTextChange/onNameEdited; only
        // the user's own edit does that, from the constructor's lambda above.
        nameLabel_.setText(name_, juce::dontSendNotification);
        nameLabel_.setTitle(name_ + " name");
        colourDot_.setTitle(name_ + " colour");
        refreshEditOnCanvasTexts();
    }
    juce::String getDisplayName() const { return name_; }

    /** An undo or redo renamed the strip (this header is the new column's, already showing the new name): the old name
     *  fades out as the new one fades in. A fade, so it also runs under Reduce Motion (shorter); Animations Off and a
     *  header that is not on screen show the new name at once. */
    void glideNameFrom(const juce::String& oldName) {
        nameGlide_.stop(nameVblank_);
        nameFrom_ = {};
        nameLabel_.setAlpha(1.0f);
        if (oldName == name_ || oldName.isEmpty() || animationsOff() || !(isShowing() || nameGlideForced_))
            return;
        nameFrom_ = oldName;
        nameMix_ = 0.0f;
        nameLabel_.setAlpha(0.0f);
        nameGlide_.start(
            nameVblank_, motionMs(FadeVisibility::kFadeInMs, FadeVisibility::kReducedMs), [](float t) { return t; },
            [this](float t) {
                nameMix_ = t;
                nameLabel_.setAlpha(t);
                repaint();
            },
            [this] {
                nameFrom_ = {};
                nameLabel_.setAlpha(1.0f);
                repaint();
            });
        repaint();
    }
    bool isNameGlideRunningForTest() const noexcept { return nameFrom_.isNotEmpty(); }
    float getNameGlideMixForTest() const noexcept { return nameFrom_.isNotEmpty() ? nameMix_ : 1.0f; }
    void forceNameGlideForTest(bool force) noexcept { nameGlideForced_ = force; }
    void stepNameGlideForTest(double ms) { nameGlide_.stepForTest(ms); }

    /** Fires with whatever text the user left in the label when an inline rename ends (Return, or
     *  focus lost while editing) -- MixerColumnComponent decides what that MEANS (see the class
     *  comment) and, if it refuses the edit, calls restoreDisplayName() below to put the label's
     *  text back to the last committed name; this class never reverts on its own. Left null (the
     *  default) for a header nothing can rename (Direct/Master today). */
    std::function<void(juce::String)> onNameEdited;

    /** Puts the label's text back to the last name setDisplayName() actually committed, discarding
     *  whatever the user just typed -- the refusal half of onNameEdited's contract (a macro commit
     *  left empty, or a column with no strip/macro behind it at all). Unlike setDisplayName(), this
     *  always writes the label even when it already reads the same text, since the whole point is
     *  undoing a live edit the label is still showing. */
    void restoreDisplayName() { nameLabel_.setText(name_, juce::dontSendNotification); }

    /** docs/mixer/mixer.md#channels-follow-audio-not-tracks: a small link glyph in the right icon column when this
     * strip is linked to a track; `trackName` names it in the tooltip/AX text (empty reads "Linked to a track"). */
    void setLinkedTrack(bool linked, const juce::String& trackName) {
        if (linkedBadgeVisible_ == linked && linkedTrackName_ == trackName)
            return;
        linkedBadgeVisible_ = linked;
        linkedTrackName_ = trackName;
        badgesChanged();
    }

    /** A "BUS" tag in the right icon column when this column is a group/send bus -- a bus has no track
     * to link to, so the two are mutually exclusive by construction (see docs/mixer/sends-and-buses.md). */
    void setBusBadgeVisible(bool visible) {
        if (busBadgeVisible_ == visible)
            return;
        busBadgeVisible_ = visible;
        badgesChanged();
    }

    /** The strips sending into this track channel (docs/mixer/sends-and-buses.md): a compact arrow + count
     *  badge when non-empty. Coexists with the link glyph -- receiving a send never unlinks a track channel. */
    void setReceivesFrom(const juce::StringArray& sources) {
        if (receivesFrom_ == sources)
            return;
        receivesFrom_ = sources;
        if (!sources.isEmpty())
            receivesBadge_.count = sources.size();
        receivesBadge_.repaint();
        receivesFade_.setShown(!sources.isEmpty());
        badgesChanged();
    }
    int getReceivesCount() const noexcept { return receivesFrom_.size(); }

    /** Channel link (docs/mixer/channel-link.md): the lit link chip beside the badges, naming the other strips linked
     *  with this one in its tooltip; empty hides it with the app's soft fade. Pressing it unlinks this strip. */
    void setLinkedWith(const juce::StringArray& otherNames);
    bool isLinkChipShown() const { return linkFade_->isShown(); }
    /** The key that links and unlinks, named in the chip's tooltip ("" names none). */
    void setLinkShortcutText(const juce::String& keys);
    IconButton& getLinkChipForTest() noexcept;
    juce::StringArray getLinkedWith() const { return linkedWith_; }
    /** Fires when the chip is pressed or activated from the keyboard. */
    std::function<void()> onLinkChipClicked;

    /** For a header that replaces one in a rebuild, once on screen: fades each badge from what the old one showed. */
    void fadeBadgesFrom(bool hadSources, int receivesCount, bool hadLink = false);
    MixerReceivesBadge& getReceivesBadgeForTest() noexcept { return receivesBadge_; }

    /** Whether double-click-to-rename is armed at all. Direct and Master have no
     *  ChannelStripModule name (Direct has no node; Master is a MasterModule) for a rename to write
     *  to, so MixerDirectColumn/MixerMasterColumn turn this off right after their fixed
     *  setDisplayName() call -- true (the default) is MixerColumnComponent's every Strip/Bus
     *  column. Also gates the tooltip -- VoiceOver reads a juce::TooltipClient's tooltip as
     *  the label's accessible help text, so a disabled column must never still offer "Double-click
     *  to rename" (Direct/Master's AX help previously said so even though the label ignores the
     *  gesture). */
    void setRenameEnabled(bool enabled) {
        nameLabel_.setEditable(false, enabled, false);
        nameLabel_.setTooltip(enabled ? "Double-click to rename this channel" : juce::String());
    }

    /** Opens the inline name editor, as a double-click does (Rename key); false when this header cannot be renamed. */
    bool beginNameEdit() {
        if (!nameLabel_.isEditableOnDoubleClick())
            return false;
        nameLabel_.showEditor();
        return true;
    }

    /** Test seam: the real juce::Label a double-click opens an editor on -- a test drives it with
     *  Label's own mouseDoubleClick()/showEditor()/getCurrentTextEditor()/hideEditor(), exactly the
     *  gestures a live double-click and Return key produce, rather than calling setDisplayName()
     *  and skipping the edit gesture entirely. */
    juce::Label& getNameLabelForTest() noexcept { return nameLabel_; }

    /** Fires on a click anywhere in the header background -- docs/mixer/panel.md#what-the-mixer-shows's "clicking a
     * column selects its macro on the canvas". Left null (the default) for Direct/Master, which have no macro of their
     * own to select. */
    std::function<void()> onHeaderClicked;

    /** Fires on a right-click release over the header (docs/mixer/panel.md#side-pane-zones-and-visibility's pin menu).
     * Left null, a right-click behaves like any other click. */
    std::function<void(const juce::MouseEvent&)> onContextMenu;

    juce::Colour getColour() const noexcept { return colour_; }
    /** The colour the dot and the stripe are drawn in now: trails getColour() while an undo or a pick eases. */
    juce::Colour getDrawnColour() const;
    /** A header built during a restore to replace one drawn at `from` eases from there. */
    void glideColourFrom(juce::Colour from);
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }

    void paint(juce::Graphics& g) override {
        const auto surface = synth::theme::themeOf(*this).colors.surfaceHi;
        const auto text = synth::theme::themeOf(*this).colors.textPrimary;
        const auto accent = synth::theme::themeOf(*this).colors.accent;

        g.setColour(surface);
        g.fillRect(getLocalBounds());

        // a 2px stripe in the same colour across the top edge, so the channel's track colour reads at a glance
        // even when the small dot is skimmed past (Cubase-style).
        if (colour_.getAlpha() > 0) {
            g.setColour(getDrawnColour());
            g.fillRect(getLocalBounds().removeFromTop(2));
        }

        const auto slots = layoutSlots();
        if (kindMarkShown())
            paintKindMark(g, slots.dot, text.withAlpha(0.7f)); // the BUS tag's ink: a label
        if (busBadgeVisible_) {
            g.setColour(text.withAlpha(0.7f));
            g.setFont(juce::Font(juce::FontOptions(9.0f))); // small enough to clear both edges of its column
            g.drawText("BUS", slots.badge, juce::Justification::centred, false);
        } else if (linkedBadgeVisible_) {
            paintLinkGlyph(g, slots.badge.toFloat(), accent);
        }
        // The name itself is nameLabel_ (a real child component, so double-click can turn it into a
        // live text editor) -- resized() positions it over exactly this same reduction of bounds
        // (layoutSlots() below), so the two must stay in step; nothing else is drawn into it here.
        if (nameFrom_.isNotEmpty()) {
            g.setColour(text.withMultipliedAlpha(1.0f - nameMix_));
            g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
            g.drawText(nameFrom_, slots.name, juce::Justification::centredLeft, true);
        }
        nameLabel_.setColour(juce::Label::textColourId, text);
        nameLabel_.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    }

    void resized() override;

    /** Drag-to-reorder hooks. All unset (Direct, Master, a pinned column) leaves the header a plain
     *  click target. `onRelease` returns true when the gesture was a drag, which swallows the click.
     *  `isDragging` says whether the press has become a real drag, for the cursor. */
    struct ReorderHooks {
        std::function<void(const juce::MouseEvent&)> onGrab;
        std::function<void(const juce::MouseEvent&)> onDrag;
        std::function<bool(const juce::MouseEvent&)> onRelease;
        std::function<bool()> isDragging;
    };
    ReorderHooks reorderHooks;

    void mouseDown(const juce::MouseEvent& e) override {
        if (reorderHooks.onGrab && !e.mods.isPopupMenu())
            reorderHooks.onGrab(e);
    }
    // The normal arrow on hover and press; the grab hand only once the press is a real drag.
    void mouseDrag(const juce::MouseEvent& e) override {
        if (reorderHooks.onDrag && !e.mods.isPopupMenu())
            reorderHooks.onDrag(e);
        followDragCursor(*this, reorderHooks.isDragging && reorderHooks.isDragging());
    }

    // A press that never travels is a click. Deliberately not gated on juce::MouseEvent::
    // mouseWasClicked(), which reads the real MouseInputSource's own press-tracking state rather
    // than this event's own fields, and so does not answer correctly for a synthetic event built
    // by hand (a real test's mouseDown()/mouseUp() pair, not a live press) the way it does for a
    // genuine user gesture. A click that lands on the name label is that label's own (double-click
    // to rename), so only the header background selects the column.
    void mouseUp(const juce::MouseEvent& e) override {
        endDragCursor(*this);
        if (e.mods.isPopupMenu() && onContextMenu) {
            const auto menu = onContextMenu; // the pick may rebuild, and destroy, this header
            menu(e);
            return;
        }
        if (reorderHooks.onRelease) {
            const auto release = reorderHooks.onRelease; // the hook may rebuild, and destroy, this header
            if (release(e))
                return;
        }
        if (e.eventComponent != &nameLabel_ && onHeaderClicked)
            onHeaderClicked();
    }

private:
    // Where every part of the row sits; painting and child placement both read it, so they cannot drift apart.
    struct Slots {
        juce::Rectangle<int> dot, name, editOnCanvas, badge, receives, sources, pluginOff, link;
    };
    Slots layoutSlots() const;

    // The screen-reader name and the tooltip follow the channel's name, like the colour dot's title.
    void refreshEditOnCanvasTexts() {
        const juce::String name = name_.isNotEmpty() ? name_ : juce::String("channel");
        editOnCanvasButton_.setTexts("Edit " + name + " on canvas",
                                     "Edit " + name +
                                         " on the canvas: selects its cards there and brings them into view");
    }

    // The badges in words: the header's tooltip and its accessible description, one string so the
    // two can never disagree. Empty when no badge shows.
    juce::String badgeText() const {
        juce::StringArray parts;
        if (busBadgeVisible_)
            parts.add("Bus");
        else if (linkedBadgeVisible_)
            parts.add(linkedTrackName_.isNotEmpty() ? "Linked to track " + linkedTrackName_ : "Linked to a track");
        if (!receivesFrom_.isEmpty())
            parts.add("Receives sends from: " + receivesFrom_.joinIntoString(", "));
        if (sources_.isNotEmpty())
            parts.add("Plays into this channel: " + sources_);
        return parts.joinIntoString(". ");
    }

    void badgesChanged() {
        const auto words = badgeText();
        setTooltip(words);
        setDescription(words);
        resized(); // a badge claims space out of the name's bounds too -- see setColour()'s own comment
        repaint();
    }

    // Two interlocking chain links, centred in `area`.
    static void paintLinkGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) {
        const auto centre = area.getCentre();
        const juce::Rectangle<float> link(0.0f, 0.0f, 7.0f, 4.5f);
        g.setColour(colour);
        g.drawRoundedRectangle(link.withCentre(centre.translated(-2.5f, 0.0f)), 2.2f, 1.2f);
        g.drawRoundedRectangle(link.withCentre(centre.translated(2.5f, 0.0f)), 2.2f, 1.2f);
    }

    static constexpr int kLinkBadgeWidth = 16;
    static constexpr int kReceivesBadgeWidth = 22;
    static constexpr int kSourcesBadgeWidth = 16;
    static constexpr int kLinkChipWidth = 18;
    // The least that is not touching, and the design system's space unit a caption keeps to its control (the same
    // values as MixerSectionLayout's, which this header leaves out to keep its reach small).
    static constexpr int kPartGap = 1;
    static constexpr int kCaptionGap = 6;
    static constexpr int kInset = 4;           // left, top and bottom; the right edge belongs to the icon columns
    static constexpr int kDotButtonWidth = 16; // the painted dot is 10 px wide, centred, so the target is larger

    void paintKindMark(juce::Graphics& g, juce::Rectangle<int> area, juce::Colour ink) const;
    bool kindMarkShown() const noexcept { return kindMark_ != KindMark::None && colour_.getAlpha() == 0; }

    juce::Colour colour_; // alpha 0 by default -- see setColour()
    bool muteDimmed_ = false;
    juce::Colour shownColour() const;
    KindMark kindMark_ = KindMark::None;
    std::unique_ptr<RestoredColourGlide> colourGlide_;
    juce::String name_;
    // The old name while an undo's rename cross-fade runs (empty otherwise), and how far along it is.
    juce::String nameFrom_;
    float nameMix_ = 1.0f;
    bool nameGlideForced_ = false;
    juce::VBlankAnimatorUpdater nameVblank_{this};
    AnimationDriver nameGlide_;
    CursorDelegatingLabel nameLabel_; // The name itself -- see the class comment's rename design
    bool linkedBadgeVisible_ = false;
    juce::String linkedTrackName_;
    bool busBadgeVisible_ = false;
    juce::StringArray receivesFrom_;
    juce::String sources_;
    MixerColourDot colourDot_;
    MixerIconButton sourcesButton_{"mixerSourcesBadge"};
    TrackShowModuleButton editOnCanvasButton_;
    FadeVisibility colourDotFade_{&colourDot_}; // the dot and the badge fade as a colour or sources appear
    FadeVisibility sourcesFade_{&sourcesButton_};
    MixerReceivesBadge receivesBadge_;
    FadeVisibility receivesFade_{&receivesBadge_};
    PluginOffBadge pluginOffBadge_;
    juce::StringArray linkedWith_;
    juce::String linkShortcut_;
    void refreshLinkChipTexts();
    std::unique_ptr<IconButton> linkChip_; // made in the .cpp so this header need not reach IconGlyphs.h
    std::unique_ptr<FadeVisibility> linkFade_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerColumnHeader)
};

} // namespace synth::ui
