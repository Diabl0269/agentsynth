#pragma once

#include "ToolbarAiSpark.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/IconLibrary.h"
#include "UI/Theme/Theme.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

// ToolbarButton (docs/layout/chrome.md#toolbar): one button of the top bar. A bold, multi-colour
// icon on a chip tinted with its group's colour, over a caption that is never coloured. The button
// carries the state (group, icon art, the hover / press / lit tweens); AppLookAndFeel::drawToolbarButton
// paints it. It stays a juce::DrawableButton so ToolbarComponent and the toolbar's text, title and
// tooltip code keep treating it like one, but it never uses DrawableButton's image children.
namespace synth::theme {
class AppLookAndFeel;
}

namespace synth::ui {

// The colour groups of the top bar. Feedback keeps its place beside Settings but has its own colour.
enum class ToolbarGroup { File, Edit, View, AI, Housekeeping, Feedback };

// The group's colour in `theme`: green, amber, the accent, rose, violet, green (Feedback).
juce::Colour toolbarGroupHue(const synth::theme::Theme& theme, ToolbarGroup group);

// What a lit toggle of `group` is made of: the solid chip fill (the group colour; for Edit the theme's amber fill, a
// clearer amber than the text-safe hueAmber on a light theme), the ink of the glyph on it (the theme ink that reads
// best on the fill) and the tone of the glyph's light details (the pole tips of the Snap magnet), the shade between
// ink and fill that reads against both, so the details keep their edge instead of melting into the body or the chip.
juce::Colour toolbarLitFill(const synth::theme::Theme& theme, ToolbarGroup group);
juce::Colour toolbarLitInk(const synth::theme::Theme& theme, ToolbarGroup group);
juce::Colour toolbarLitDetail(const synth::theme::Theme& theme, ToolbarGroup group);

// One moving part's hover motion, at full hover, in icon units (the 24-unit SVG grid). Rotation and
// scale turn about `pivot`, a fraction of the part's own bounds. A non-zero `overshoot` makes the
// part overshoot its full motion and settle back while the hover arrives (an ease-out-back curve).
struct ToolbarPartMotion {
    float dx = 0.0f;
    float dy = 0.0f;
    float degrees = 0.0f;
    float scale = 1.0f;
    juce::Point<float> pivot{0.5f, 0.5f};
    float overshoot = 0.0f;
};

// The hover motion of an icon's parts "mv" and "mv2"; a part an icon lacks has no motion.
std::array<ToolbarPartMotion, 2> toolbarIconMotion(synth::theme::Icon icon);

// `motion` at hover amount `t` (0..1) for a part whose icon-space bounds are `partBounds`. `arriving`
// is true while the hover is growing; only then does an overshooting motion bounce.
juce::AffineTransform toolbarPartTransform(const ToolbarPartMotion& motion, juce::Rectangle<float> partBounds, float t,
                                           bool arriving = true);

// A recoloured icon split into its static body and up to two moving parts, all in icon space.
struct ToolbarIconArt {
    std::unique_ptr<juce::Drawable> body;
    std::array<std::unique_ptr<juce::Drawable>, 2> parts;
    std::array<juce::Rectangle<float>, 2> partBounds;

    bool isValid() const noexcept { return body != nullptr; }
    // Draws body and parts through `iconToScreen`, each part moved by `partTransforms[i]` first.
    void draw(juce::Graphics& g, const juce::AffineTransform& iconToScreen,
              const std::array<juce::AffineTransform, 2>& partTransforms, float opacity) const;
};

// Splits `icon` (null allowed: an empty art) at its "mv" / "mv2" groups.
ToolbarIconArt splitToolbarIconArt(std::unique_ptr<juce::Drawable> icon);

// Where a button puts its caption: Stacked is the top bar's (caption under the chip). The Inline layouts put it to
// the chip's right and keep the button no taller than the chip; InlineCompact has the smaller chip of the mixer bar;
// InlineStrip is the smallest, for a row only 19 px tall (the dock tab strip under its resize handle).
enum class ToolbarButtonLayout { Stacked, Inline, InlineCompact, InlineStrip };

// The chip, its glyph and the inline caption's metrics for `layout`, in px.
struct ToolbarChipSpec {
    float chipWidth;
    float chipHeight;
    float chipRadius;
    float glyphSize;
    float captionSize;
    float inlineLeftInset; // before the chip, captioned
    float inlineGap;       // chip to caption
    float inlineRightPad;  // after the caption
};
ToolbarChipSpec toolbarChipSpec(ToolbarButtonLayout layout);

// The clear band an inline chip keeps inside its button on every side, so the focus ring (stroke plus gap, at most
// this much on every built-in theme) stands off the lit tile and the tile is the same size with and without focus.
// Every inline layout has it, captioned or not (the mixer bar, the transport row, the pitch grid and mod curve rows,
// the dock strip); the button is the chip plus twice this plus the ring's own 1 px inset on each side (kChipRingRoom
// * 2 + 2 = 11 px more than the chip, both ways). Stacked has none: its bar is sized by the top bar.
inline constexpr float kChipRingRoom = 4.5f;
inline constexpr int kChipRingPad = 11; // 2 * (kChipRingRoom + the ring's 1 px inset)
float toolbarChipRingRoom(ToolbarButtonLayout layout);

// How a button is coloured. Group: the group-coloured chip of the top bar, its caption beside or under it. Neutral: the
// look of the bar above the timeline and its siblings (docs/layout/chrome.md#neutral-chips): one chip holding glyph
// and caption, a ground tinted with the text colour, the accent when lit, the focus ring inside the chip.
enum class ToolbarButtonLook { Group, Neutral };

// The neutral chip's metrics for `layout`, in px. The glyph sits centred in the first `iconCell` px, so it does not
// move when the caption comes or goes.
struct NeutralChipSpec {
    float height;
    float radius;
    float iconCell; // the width of a chip without a caption
    float glyphBox; // the icons' 24-unit grid is scaled to this, which keeps their ink under 15 px
    float captionSize;
    float captionX;
    float captionRightPad;
};
NeutralChipSpec neutralChipSpec(ToolbarButtonLayout layout);

// The neutral look's colours: the ground of a chip or strip, the wash of a hovered and of a pressed one, the divider
// between two joined cells.
juce::Colour neutralGround(const synth::theme::Theme& theme);
juce::Colour neutralHover(const synth::theme::Theme& theme);
juce::Colour neutralPress(const synth::theme::Theme& theme);
juce::Colour neutralDivider(const synth::theme::Theme& theme);
// The theme ink that reads best on `fill`, and the shade between `ink` and `fill` that reads against both.
juce::Colour bestInkOn(const synth::theme::Theme& theme, juce::Colour fill);
juce::Colour detailBetween(juce::Colour ink, juce::Colour fill);

// A control that draws the key ring (KeyRing.h) on itself, eased and on its visible chip, instead of leaving it to the
// ring's owner to stroke round its bounds. KeyRing tells it when the ring is on it.
class KeyRingStop {
public:
    virtual ~KeyRingStop() = default;
    /** False: KeyRing strokes the ring round the control as it does for any other. */
    virtual bool paintsKeyRing() const = 0;
    /** The key ring came to this control or left it. Whether it shows is focusMarksShown()'s say, as for any ring. */
    virtual void setKeyRingMarked(bool marked) = 0;
};

class ToolbarButton
    : public juce::DrawableButton
    , public KeyRingStop {
public:
    /** A button with a side-menu notch paints it here: after the chip's fills and before its border and focus ring, so
     *  both run unbroken over it. */
    virtual void paintMarkUnderBorder(juce::Graphics&) const {}
    explicit ToolbarButton(const juce::String& name);
    ~ToolbarButton() override;

    // The glyph and its group; rebuilds the art from the current look-and-feel (none headless).
    void setIcon(synth::theme::Icon icon, ToolbarGroup group);
    // Rebuilds the art from the current look-and-feel's theme. Message thread only.
    void refreshArt();

    // Chooses the look (Group by default) and rebuilds the art.
    void setLook(ToolbarButtonLook look);
    ToolbarButtonLook getLook() const noexcept { return look_; }
    bool isNeutral() const noexcept { return look_ == ToolbarButtonLook::Neutral; }
    // Neutral only: one cell of a joined strip, which paints the ground and the dividers itself. With
    // `dividerAfter` the button's last pixel column is the divider's and stays clear.
    void setStripCell(bool isCell, bool dividerAfter = false);
    bool isStripCell() const noexcept { return stripCell_; }
    int getDividerRoom() const noexcept { return dividerRoom_; }
    // Neutral only: the fill while lit in place of the accent (the record button's red).
    void setLitColour(std::optional<juce::Colour> colour);
    juce::Colour getNeutralLitFill(const synth::theme::Theme& theme) const;

    // Neutral only: a button that draws its own glyph (a Path shape, a glyph that changes when lit) returns true and
    // draws it centred in `box`.
    virtual bool paintsOwnGlyph() const { return false; }
    virtual void paintOwnGlyph(juce::Graphics&, juce::Rectangle<float> /*box*/, juce::Colour /*ink*/,
                               bool /*lit*/) const {}

    // Neutral only: the ring a key ring puts on this button (KeyRing), and how far any focus ring has eased in.
    bool paintsKeyRing() const override { return isNeutral(); }
    void setKeyRingMarked(bool marked) override;
    float getRingAmount() const noexcept { return ring_.value; }
    // Points the ring's tween at what it should show now. The button does it when it paints; a strip that paints
    // before its cells asks for it first.
    void syncRing();
    // The strongest of hover, press, lit and ring: how far a neighbouring divider has faded.
    float getActivity() const noexcept;
    // Every frame of a tween and every state that lands at once, for a parent that paints from getActivity().
    std::function<void()> onStateFrame;
    // The caption is sliding in or out: lay the row out again with getEasedWidth.
    std::function<void()> onWidthChanged;
    // The width between `iconOnly` and `captioned` that the caption's slide has reached.
    int getEasedWidth(int iconOnly, int captioned) const;
    int getEasedWidth() const { return getEasedWidth(getPreferredWidthFor({}), getPreferredWidthFor(shownCaption_)); }
    float getCaptionAmount() const noexcept { return caption_.value; }
    // The caption painted now: the button's text, or the one still fading out.
    const juce::String& getShownCaption() const noexcept { return shownCaption_; }

    // Chooses where the caption sits (Stacked by default) and repaints.
    void setLayout(ToolbarButtonLayout layout);
    ToolbarButtonLayout getLayout() const noexcept { return layout_; }
    bool isInline() const noexcept { return layout_ != ToolbarButtonLayout::Stacked; }
    // Names the button: the screen-reader title is always `name`; the caption is `name` only when `captionShown`.
    void setLabel(const juce::String& name, bool captionShown);
    // The visible caption alone (empty for none); a neutral button slides it in and out.
    void setCaption(const juce::String& caption);
    // True: a wider-than-needed Inline button centres its chip and caption instead of keeping them at the left.
    void setContentCentred(bool centred);
    // How far an Inline button's chip and caption are shifted right of the left edge.
    float getInlineContentOffset() const;
    // The width an Inline layout needs for its current caption (just the chip when it has none).
    int getPreferredWidth() const;
    // The same for `caption` in place of the current one (a control whose caption changes sizes itself to its widest).
    int getPreferredWidthFor(const juce::String& caption) const;

    synth::theme::Icon getIcon() const noexcept { return icon_; }
    ToolbarGroup getGroup() const noexcept { return group_; }
    // The art drawn at rest (lit = false) and on a lit chip (lit = true); invalid until art exists.
    const ToolbarIconArt& getArt(bool lit) const noexcept { return lit ? litArt_ : restArt_; }

    // 0..1: how far the hover, press and lit tweens have gone.
    float getHoverAmount() const noexcept { return hover_.value; }
    float getPressAmount() const noexcept { return press_.value; }
    float getLitAmount() const noexcept { return lit_.value; }
    /** Neutral: toggled on but not yet doing its work (a take that waits). An edge and glyph in the lit colour stand in
     *  for the lit fill, easing like it. */
    void setWaiting(bool waiting);
    bool isWaiting() const noexcept { return waiting_; }
    float getWaitingAmount() const noexcept { return wait_.value; }
    /** Whether the button looks lit when it comes to rest. */
    bool showsLit() const { return getToggleState() && !waiting_; }

    // False under Reduce Motion: then nothing moves and only colours change.
    bool isMotionEnabled() const noexcept { return motionEnabled_; }
    // Part `index`'s hover transform in icon units right now (identity without motion).
    juce::AffineTransform getPartTransform(int index) const;
    // How far the icon is lifted right now, in px (0 without motion).
    float getIconLift() const;
    // The chip's press squash right now as x and y scale (1 without motion).
    juce::Point<float> getChipSquash() const;

    // The AI button's looping glyph: while the assistant works (setBusy) and while hovered, a pulse
    // runs along the cable and a spark blooms at the plug, 2.8 s a cycle. Never under Reduce Motion;
    // nothing runs (or repaints) otherwise.
    bool hasLoopingGlyph() const noexcept { return icon_ == synth::theme::Icon::ToggleAI; }
    // Marks the assistant as working or idle; the screen-reader description follows.
    void setBusy(bool busy);
    bool isBusy() const noexcept { return busy_; }
    // True while the loop plays (or is fading out).
    bool isLoopActive() const noexcept { return loop_.target > 0.5f || loop_.value > 0.0f; }
    // 0..1 through the current cycle, and the frame painted right now (the rest frame when idle).
    float getLoopPhase() const noexcept { return loopPhase_; }
    ToolbarAiFrame getLoopFrame() const;
    // Test seam standing in for the VBlank frames that would advance the cycle (none reach a hidden button).
    void setLoopPhaseForTest(float phase);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

protected:
    void buttonStateChanged() override;
    void lookAndFeelChanged() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;

private:
    struct Fade {
        float value = 0.0f;
        float target = 0.0f;
        AnimationDriver driver;
    };
    void retarget(Fade& fade, float target, double inMs, double outMs);
    void updateLoop();
    void startLoopCycle();
    void refreshArtIfLookChanged();
    void buildArt();
    bool artIsStale() const;
    std::array<juce::Colour, 7> artColoursNow() const;
    void buildNeutralArt(synth::theme::AppLookAndFeel& lf);
    int neutralWidthFor(const juce::String& caption) const;
    void stateFrame();
    void slideCaption(const juce::String& caption);

    synth::theme::Icon icon_ = synth::theme::Icon::kCount;
    ToolbarGroup group_ = ToolbarGroup::View;
    ToolbarButtonLayout layout_ = ToolbarButtonLayout::Stacked;
    ToolbarButtonLook look_ = ToolbarButtonLook::Group;
    bool stripCell_ = false;
    int dividerRoom_ = 0;
    bool keyRingMarked_ = false;
    std::optional<juce::Colour> litColour_;
    juce::String shownCaption_;
    bool contentCentred_ = false;
    const juce::LookAndFeel* artLookAndFeel_ = nullptr;
    std::array<juce::Colour, 7> artColours_{}; // the theme colours the art was built from
    ToolbarIconArt restArt_;
    ToolbarIconArt litArt_;
    std::array<ToolbarPartMotion, 2> motion_{};
    bool motionEnabled_ = true;

    juce::VBlankAnimatorUpdater updater_{this};
    Fade hover_;
    Fade press_;
    Fade lit_;
    Fade ring_;    // Neutral: the focus ring
    Fade wait_;    // Neutral: the waiting edge
    Fade caption_; // Neutral: the caption's slide
    Fade loop_;    // how much of the loop's keyframes show, against the glyph at rest
    AnimationDriver cycle_;
    float loopPhase_ = 0.0f;
    bool busy_ = false;
    bool waiting_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToolbarButton)
};

// The one button that switches snapping on or off, on every surface that has the switch (the timeline's transport
// bar, the curve window, the shape editor's grid rows): the Snap icon on a neutral chip, named "Snap". It carries
// only that look. Each surface sets its own layout, caption, tooltip and toggle behaviour, and keeps its own state.
class SnapToggleButton : public ToolbarButton {
public:
    SnapToggleButton()
        : ToolbarButton("Snap") {
        setLook(ToolbarButtonLook::Neutral);
        setIcon(synth::theme::Icon::ToolbarSnap, ToolbarGroup::Edit);
    }

    // The start of every Snap tooltip: "Snap to grid".
    static juce::String tooltipLead() { return "Snap to grid"; }

    JUCE_DECLARE_NON_COPYABLE(SnapToggleButton)
};

} // namespace synth::ui
