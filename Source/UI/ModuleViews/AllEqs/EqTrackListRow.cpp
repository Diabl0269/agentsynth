// EqTrackListRow.cpp -- a row's parts, words and painting.
#include "EqTrackListRow.h"
#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/SearchMatch.h"
#include "UI/Mixer/MixerEqThumbnail.h"
#include "UI/ModuleViews/EQCompare/EQCompareRow.h"
#include "UI/ModuleViews/EQCompare/EQCompareText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
using Columns = EqTrackListColumns;
constexpr int kIndent = 15;
constexpr int kDot = 8;
constexpr int kGap = 8;
constexpr int kPartGap = 4; // between the name's press area and the power button's
constexpr int kCurveWidth = 52;
constexpr int kCurveHeight = 18;
constexpr int kPowerIcon = 12;
constexpr int kBox = 17;
constexpr float kOffOpacity = 0.55f;
constexpr float kEditedFill = 0.18f;
constexpr float kHoverFill = 0.07f;
constexpr float kEditedBar = 3.0f;

juce::Point<float> tickLook(EQCompareModel::Tick tick) {
    return {tick == EQCompareModel::Tick::On ? 1.0f : 0.0f, tick == EQCompareModel::Tick::Mixed ? 1.0f : 0.0f};
}

/** "Kick EQ"; a name that is an EQ's own ("Guitar . EQ 2", "Parametric EQ") or ends in the word stays as it is. */
juce::String eqName(const EqDirectoryRow& row) {
    using Kind = EqDirectoryRow::Kind;
    const auto full = row.fullName();
    const bool named =
        row.kind == Kind::EqChild || row.kind == Kind::Unlisted || (" " + full.trimEnd()).endsWithIgnoreCase(" EQ");
    return named ? full : full + " EQ";
}

void fadeTo(FadeAmount& fade, bool shown, bool animate) {
    if (animate)
        fade.setShown(shown);
    else
        fade.snapTo(shown);
}
} // namespace

EqTickBox::EqTickBox() {
    setClickingTogglesState(false); // the model is the source of truth, see setTick()
    setToggleable(true);
}

void EqTickBox::setTick(Tick tick, juce::Colour fill, bool animate) {
    setToggleState(tick == Tick::On, juce::dontSendNotification);
    setDescription(tick == Tick::Mixed ? "Some of its tracks are compared" : "");
    if (fill != fill_) {
        fill_ = fill;
        repaint();
    }
    if (tick == tick_)
        return;
    const auto from = ease_.drawnAt(0, tickLook(tick_));
    tick_ = tick;
    if (animate)
        ease_.retarget(0, from, tickLook(tick_));
    else
        ease_.clear();
    repaint();
}

void EqTickBox::paintButton(juce::Graphics& g, bool highlighted, bool) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto box = getLocalBounds().toFloat().withSizeKeepingCentre((float)kBox, (float)kBox);
    const auto ease = ease_.drawnAt(0, tickLook(tick_));
    const float alpha = isEnabled() ? 1.0f : 0.45f;
    g.setColour((highlighted && isEnabled() ? colors.textPrimary : colors.textMuted)
                    .interpolatedWith(fill_, ease.x)
                    .withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(box.reduced(0.75f), 4.0f, 1.5f);
    if (ease.x > 0.0f) {
        g.setColour(fill_.withMultipliedAlpha(ease.x * alpha));
        g.fillRoundedRectangle(box, 4.0f);
        const auto ink = fill_.getPerceivedBrightness() > 0.5f ? colors.iconInk : colors.iconPaper;
        g.setColour(ink.withMultipliedAlpha(ease.x * alpha));
        paintTickMark(g, box.withSizeKeepingCentre(10.0f, 8.0f));
    }
    if (ease.y > 0.0f) {
        g.setColour(colors.textPrimary.withMultipliedAlpha(ease.y * alpha));
        g.fillRoundedRectangle(box.withSizeKeepingCentre(9.0f, 2.5f), 1.0f);
    }
}

EqTrackListRow::EqTrackListRow()
    : curve_(std::make_unique<MixerEqThumbnail>()) {
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    curve_->setInterceptsMouseClicks(false, false);
    curve_->setAccessible(false); // the row says what it is
    curve_->setLineStyle(true);
    curve_->onBypassedChanged = [this] {
        refreshWords();
        refreshPower();
    };
    addChildComponent(*curve_);
    const auto adopt = [this](auto& part, std::function<void()> EqTrackListRow::* action) {
        addChildComponent(part);
        part.onPress = [this] {
            if (onPress)
                onPress();
        };
        part.onStateChange = [this] { refreshHover(); };
        part.onClick = [this, action] {
            // Kept alive by a copy: the action may rebuild the list and free the row.
            if (const auto run = this->*action)
                run();
        };
    };
    curveShown_.onFrame = [this] { curve_->setAlpha(curveShown_.value()); };
    adopt(name_, &EqTrackListRow::onEdit);
    adopt(power_, &EqTrackListRow::onPower);
    adopt(add_, &EqTrackListRow::onAdd);
    adopt(box_, &EqTrackListRow::onTick);
    adopt(count_, &EqTrackListRow::onPlaces);
}

EqTrackListRow::~EqTrackListRow() { letGo(); }

// Bound with no graph on purpose: the row keeps the node, so the module is there to be let go of whatever the graph
// did.
void EqTrackListRow::bindCurve(juce::AudioProcessorGraph::Node::Ptr eq, bool animate) {
    if (eq == eq_ && eq_ != nullptr)
        return;
    letGo();
    eq_ = std::move(eq);
    if (eq_ == nullptr) {
        curveShown_.snapTo(false);
        return;
    }
    curve_->setEqProcessor(eq_->getProcessor());
    fadeTo(curveShown_, true, animate);
    curve_->setAlpha(curveShown_.value());
}

void EqTrackListRow::letGo() {
    curve_->setEqModule(nullptr);
    eq_ = nullptr;
}

bool EqTrackListRow::isEqOff() const { return eq_ != nullptr && curve_->isBypassed(); }

bool EqTrackListRow::canTakeAnEq() const { return look_.row.strip.isNotEmpty() && look_.row.eqs.empty(); }

void EqTrackListRow::setLook(const Look& look, juce::AudioProcessorGraph::Node::Ptr eq, bool animate) {
    look_ = look;
    bindCurve(std::move(eq), animate);
    curve_->setCurrent(look_.edited, animate);
    fadeTo(edited_, look_.edited, animate);

    const auto show = [animate](FadeVisibility& part, bool shown) {
        if (animate)
            part.setShown(shown);
        else
            part.snapTo(shown);
    };
    const bool title = look_.row.kind == EqDirectoryRow::Kind::UnlistedTitle;
    name_.setVisible(editsOne());
    power_.setVisible(editsOne());
    show(addShown_, canTakeAnEq());
    add_.setEnabled(look_.cannotAdd.isEmpty());
    show(boxShown_, look_.cell == Cell::Box);
    box_.setEnabled(look_.cannotCompare.isEmpty());
    const auto& colors = synth::theme::themeOf(*this).colors;
    box_.setTick(look_.tick, look_.sentence ? colors.accent : look_.row.colour, animate);
    if (look_.clashes.count > 0) // else it leaves with the number it has
        count_.setLook(look_.clashes, animate && countShown_.isShown());
    show(countShown_, look_.clashes.count > 0);
    setInterceptsMouseClicks(!title, true);
    setComponentID("allEqsRow:" + look_.row.fullName()); // test mode finds the row by it
    refreshWords();
    refreshPower();
    refreshHover();
    resized();
    repaint();
}

void EqTrackListRow::refreshWords() {
    const auto& row = look_.row;
    const auto full = row.fullName();
    setTitle(full);
    setDescription(look_.edited ? "Editing" : detail());
    name_.setTitle((look_.edited ? "Editing " : "Edit ") + full);
    name_.setTooltip(name_.getTitle());
    const auto power = (isEqOff() ? "Switch on " : "Switch off ") + eqName(row) + " for the whole song";
    power_.setTitle(power);
    power_.setTooltip(power);
    add_.setTitle("Add EQ to " + full);
    add_.setTooltip(look_.cannotAdd.isNotEmpty() ? look_.cannotAdd
                                                 : "Add a Parametric EQ at the end of this channel and edit it");
    const auto compare =
        look_.sentence ? juce::String("Compare with every track that plays at the same time")
                       : (look_.tick == EQCompareModel::Tick::On ? "Stop comparing with " : "Compare with ") + full;
    box_.setTitle(compare);
    box_.setHelpText(look_.cannotCompare);
    box_.setTooltip(look_.cannotCompare.isNotEmpty() ? look_.cannotCompare : compare);
}

void EqTrackListRow::refreshHover() {
    const bool over = isMouseOver(true);
    hover_.setShown(over);
    wash_.setShown(over && editsOne() && name_.isOver());
    refreshPower();
}

void EqTrackListRow::refreshPower() {
    powerShown_.setShown(editsOne() && (isMouseOver(true) || look_.edited || cursor_ || isEqOff()));
}

void EqTrackListRow::setCursor(bool on) {
    if (on != cursor_) {
        cursor_ = on;
        refreshPower();
    }
    repaint();
}

juce::Rectangle<int> EqTrackListRow::nameCell() const {
    return getLocalBounds().removeFromLeft(look_.sentence ? getWidth() - Columns::kTick - Columns::kCount
                                           : editsOne()   ? Columns::kEdit - Columns::kPower
                                                          : Columns::kEdit);
}

void EqTrackListRow::resized() {
    const auto cell = nameCell();
    name_.setBounds(cell.withTrimmedRight(kPartGap));
    // The same place without an EQ, where it is still fading out.
    power_.setBounds(Columns::kEdit - Columns::kPower, 0, Columns::kPower, getHeight());
    curve_->setBounds(cell.getRight() - 3 - kCurveWidth, (getHeight() - kCurveHeight) / 2, kCurveWidth, kCurveHeight);
    const int addWidth = add_.getIdealWidth();
    add_.setBounds(cell.getRight() - 9 + kTextLinkPadX - addWidth, 0, addWidth, getHeight());
    box_.setBounds(Columns::tickCentre(getWidth()) - Columns::kTick / 2, 0, Columns::kTick, getHeight());
    // A pixel off the box, so the two press areas do not touch.
    count_.setBounds(
        juce::Rectangle<int>(box_.getRight() + 1, 0, Columns::kCount - 1, getHeight())
            .withSizeKeepingCentre(Columns::kCount - 1, EqClashCount::kHeight + 2 * EqClashCount::kRingRoom));
}

juce::String EqTrackListRow::detail() const {
    if (look_.row.kind == EqDirectoryRow::Kind::Folder && look_.row.trackCount > 0)
        return trackCountText(look_.row.trackCount);
    return look_.row.eqs.size() > 1 ? juce::String((int)look_.row.eqs.size()) + " EQs" : juce::String();
}

void EqTrackListRow::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto cell = nameCell();
    if (edited_.value() > 0.0f) {
        g.setColour(colors.accent.withAlpha(kEditedFill * edited_.value()));
        g.fillRect(getLocalBounds());
        g.setColour(colors.accent.withMultipliedAlpha(edited_.value()));
        g.fillRect(getLocalBounds().toFloat().withWidth(kEditedBar));
    }
    if (wash_.value() > 0.0f) {
        g.setColour(colors.textPrimary.withAlpha(kHoverFill * wash_.value()));
        g.fillRect(cell);
    }
    paintName(g, cell);

    if (powerShown_.value() > 0.0f) {
        const auto icon = power_.getBounds().toFloat().withSizeKeepingCentre((float)kPowerIcon, (float)kPowerIcon);
        const auto ink = power_.isOver() ? colors.textPrimary : colors.accent;
        paintPowerGlyph(
            g, icon,
            ink.interpolatedWith(colors.textMuted, curve_->getDimAmount()).withMultipliedAlpha(powerShown_.value()));
    }
    if (edited_.value() > 0.0f) {
        g.setColour(colors.accent.withMultipliedAlpha(edited_.value()));
        g.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f).boldened());
        g.drawText("Editing", getLocalBounds().withTrimmedLeft(Columns::kEdit), juce::Justification::centred, false);
    }
}

void EqTrackListRow::paintName(juce::Graphics& g, juce::Rectangle<int> cell) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    using Kind = EqDirectoryRow::Kind;
    const auto& row = look_.row;
    cell.removeFromLeft(Columns::kPadLeft + kIndent * row.depth);
    if (row.kind == Kind::UnlistedTitle) {
        g.setColour(colors.textMuted);
        g.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f).boldened());
        g.drawText(row.name, cell, juce::Justification::centredLeft, true);
        return;
    }
    const float opacity = 1.0f - (1.0f - kOffOpacity) * (editsOne() ? curve_->getDimAmount() : 0.0f);
    if (!look_.sentence && row.kind != Kind::EqChild && row.kind != Kind::Unlisted) {
        g.setColour(row.colour);
        g.fillEllipse(cell.removeFromLeft(kDot).toFloat().withSizeKeepingCentre((float)kDot, (float)kDot));
        cell.removeFromLeft(kGap);
    }
    if (editsOne())
        cell.removeFromRight(3 + kCurveWidth + kGap);
    else if (canTakeAnEq())
        cell.setRight(add_.getX());
    else if (const auto words = detail(); words.isNotEmpty()) {
        const auto font = synth::theme::AppLookAndFeel::uiFont(11.0f);
        cell.removeFromRight(9);
        g.setColour(colors.textMuted);
        g.setFont(font);
        g.drawText(words, cell.removeFromRight(juce::GlyphArrangement::getStringWidthInt(font, words) + 2),
                   juce::Justification::centredRight, false);
        cell.removeFromRight(kGap);
    }
    auto font = synth::theme::AppLookAndFeel::uiFont(12.5f);
    if (look_.edited || row.kind == Kind::Folder)
        font = font.boldened();
    drawSearchHighlightedText(g, row.name, look_.query, cell, font, colors.textPrimary.withMultipliedAlpha(opacity),
                              colors.accent.withAlpha(0.28f), colors.accent);
}

void EqTrackListRow::paintOverChildren(juce::Graphics& g) {
    if (cursor_ && focusMarksShown())
        paintFocusRingAlways(g, getLocalBounds().toFloat().reduced(1.0f), *this, 3.0f);
}

void EqTrackListRow::mouseDown(const juce::MouseEvent&) {
    if (onPress)
        onPress();
}

void EqTrackListRow::mouseEnter(const juce::MouseEvent&) { refreshHover(); }
void EqTrackListRow::mouseExit(const juce::MouseEvent&) { refreshHover(); }

std::unique_ptr<juce::AccessibilityHandler> EqTrackListRow::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::listItem);
}

} // namespace synth::ui
