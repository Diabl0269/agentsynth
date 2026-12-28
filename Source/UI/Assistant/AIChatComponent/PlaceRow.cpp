#include "PlaceRow.h"
#include "EffectMark.h"
#include "SegmentLook.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReadOnlyTextValue.h"
#include "UI/Layout/ReducedMotion.h"
#include <cmath>

namespace synth {

namespace {

using planplace::Choice;

constexpr int kLineGap = 4;   // the lines sit close to the segments they explain
constexpr int kEffectGap = 4; // between two effects
constexpr int kTextInset = effectmark::kSize + 6;
constexpr int kSegmentPad = 8;
constexpr int kNameHeight = 16;
constexpr float kLineFont = 12.0f;
constexpr int kNameRoom = 48; // the least room a track's name keeps in the Merge segment

juce::TextLayout layoutLine(const juce::String& text, juce::Colour colour, int width) {
    juce::AttributedString s;
    s.append(text, juce::Font(kLineFont), colour);
    s.setWordWrap(juce::AttributedString::byWord);
    juce::TextLayout layout;
    layout.createLayout(s, (float)juce::jmax(20, width));
    return layout;
}

int textWidth(const juce::String& text) {
    return juce::GlyphArrangement::getStringWidthInt(segments::font(true), text);
}

} // namespace

PlaceRow::PlaceRow() {
    setComponentID("placeRow");
    setTitle("Place");
    setWantsKeyboardFocus(true);
    setVisible(false);
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) { addTestModeState(into); });
    for (auto& h : hover_)
        h = std::make_unique<synth::ui::FadeAmount>(*this);
    controls_.snapTo(true);
    controls_.onFrame = [this] { changed(); };
    fade_.setFadeOutMs(kMoveMs); // it folds away the way it came
    fade_.onFrame = [this] { changed(); };
}

PlaceRow::~PlaceRow() { slideDriver_.stop(updater_); }

void PlaceRow::show(const PlaceState* state, bool animate) {
    const bool resting = state != nullptr && !state->resting.empty();
    const bool wanted = state != nullptr && (state->asks || resting);
    const bool move = animate && synth::ui::FadeVisibility::canAnimateIn(getParentComponent());
    if (wanted) {
        const auto& option = state->options[(size_t)state->choice];
        const auto& lines = resting ? state->resting : option.lines;
        const bool differs = lines != lines_ || state->choice != choice_;
        if (!resting)
            options_ = state->options;
        if (differs) {
            slideDriver_.stop(updater_);
            previousChoice_ = choice_;
            previousLines_ = lines_;
            choice_ = state->choice;
            lines_ = lines;
            slide_ = 1.0f;
            if (move && fade_.isShown()) {
                slide_ = 0.0f;
                slideDriver_.start(
                    updater_, synth::ui::motionMs(kMoveMs, synth::ui::FadeVisibility::kReducedMs),
                    synth::ui::easeOutCubic,
                    [this](float t) {
                        slide_ = t;
                        changed();
                    },
                    [this] {
                        slide_ = 1.0f;
                        changed();
                    });
            }
        }
        if (move && fade_.isShown())
            controls_.setShown(!resting);
        else
            controls_.snapTo(!resting);
        setWantsKeyboardFocus(!resting && pickable_);
        describe();
    }
    if (move)
        fade_.setShown(wanted);
    else
        fade_.snapTo(wanted);
    changed();
}

void PlaceRow::setPickable(bool pickable) {
    if (pickable == pickable_)
        return;
    pickable_ = pickable;
    setWantsKeyboardFocus(pickable && controls_.isShown());
    repaint();
}

void PlaceRow::stepSlideForTest(float t) {
    if (!slideDriver_.isRunning())
        return;
    if (t >= 1.0f)
        slideDriver_.stop(updater_);
    slide_ = juce::jlimit(0.0f, 1.0f, t);
    changed();
}

void PlaceRow::changed() {
    repaint();
    if (onHeightChanged)
        onHeightChanged();
}

// One row beside its name; in a narrow chat the name moves above, and then Merge, whose word carries a track's name,
// takes a row of its own.
PlaceRow::Segments PlaceRow::segments(int width) const {
    using namespace synth::segments;
    Segments s;
    const auto need = [this](Choice c) { return textWidth(options_[(size_t)c].label) + 2 * kSegmentPad; };
    const int fresh = need(Choice::newTrack), replace = need(Choice::replace);
    const int merge = need(Choice::merge);
    const int mergeLeast = juce::jmin(merge, textWidth("Merge into ") + kNameRoom + 2 * kSegmentPad);
    const auto oneRow = [&](int left, int room, int y) {
        const int extra = juce::jmax(0, room - 2 * kSegmentGap - fresh - replace - merge) / 3;
        s.at[0] = {left, y, fresh + extra, kRowHeight};
        s.at[1] = {s.at[0].getRight() + kSegmentGap, y, replace + extra, kRowHeight};
        const int x = s.at[1].getRight() + kSegmentGap;
        s.at[2] = {x, y, juce::jmax(0, left + room - x), kRowHeight};
        s.height = y + kRowHeight;
    };
    const int least = fresh + replace + mergeLeast + 2 * kSegmentGap;
    if (width - kLabelWidth >= least) {
        s.name = {0, (kRowHeight - kNameHeight) / 2, kLabelWidth, kNameHeight};
        oneRow(kLabelWidth, width - kLabelWidth, 0);
        return s;
    }
    s.name = {0, 0, width, kNameHeight};
    const int top = kNameHeight + kSegmentGap;
    if (width >= least) {
        oneRow(0, width, top);
        return s;
    }
    const int half = (width - kSegmentGap) / 2;
    s.at[0] = {0, top, half, kRowHeight};
    s.at[1] = {half + kSegmentGap, top, width - half - kSegmentGap, kRowHeight};
    s.at[2] = {0, top + kRowHeight + kSegmentGap, width, kRowHeight};
    s.height = s.at[2].getBottom();
    return s;
}

// Only the track's name gives way, never the words before it.
juce::String PlaceRow::shortLabel(Choice c, int width) const {
    const auto& label = options_[(size_t)c].label;
    const int room = width - 2 * kSegmentPad;
    static const juce::String lead = "Merge into ";
    if (textWidth(label) <= room || !label.startsWith(lead))
        return label;
    for (int keep = label.length() - 1; keep > lead.length(); --keep)
        if (const auto cut = label.substring(0, keep).trimEnd() + "..."; textWidth(cut) <= room)
            return cut;
    return label;
}

juce::Rectangle<float> PlaceRow::pillNow(const Segments& s) const {
    const auto to = s.at[(size_t)choice_].toFloat();
    if (slide_ >= 1.0f || synth::ui::prefersReducedMotion())
        return to;
    const auto from = s.at[(size_t)previousChoice_].toFloat();
    const auto mid = [this](float a, float b) { return a + (b - a) * slide_; };
    return {mid(from.getX(), to.getX()), mid(from.getY(), to.getY()), mid(from.getWidth(), to.getWidth()),
            mid(from.getHeight(), to.getHeight())};
}

// A row is as tall as its wrapped words, and never shorter than its mark.
int PlaceRow::linesHeight(const std::vector<planplace::Line>& lines, int width) const {
    int height = 0;
    for (const auto& line : lines) {
        const auto text = layoutLine(line.text, juce::Colours::black, width - kTextInset);
        height += (height > 0 ? kEffectGap : 0) + juce::jmax(effectmark::kSize, (int)std::ceil(text.getHeight()));
    }
    return height;
}

void PlaceRow::paintLines(juce::Graphics& g, const std::vector<planplace::Line>& lines, float top, float alpha) const {
    if (alpha <= 0.0f)
        return;
    const auto& c = synth::theme::themeOf(*this).colors;
    const int width = getWidth() - kTextInset;
    float y = top;
    for (const auto& line : lines) {
        const auto text = layoutLine(line.text, c.textMuted.withMultipliedAlpha(alpha), width);
        const float height = std::ceil(text.getHeight());
        effectmark::paint(g, {0.0f, y, (float)effectmark::kSize, (float)effectmark::kSize}, line.effect, c, alpha);
        text.draw(g, {(float)kTextInset, y, (float)width, height});
        y += juce::jmax((float)effectmark::kSize, height) + (float)kEffectGap;
    }
}

// The unfolded height; under Reduce Motion it is the new content's at once.
float PlaceRow::shownHeight(int width) const {
    const bool still = synth::ui::prefersReducedMotion();
    const float controls = still ? (controls_.isShown() ? 1.0f : 0.0f) : controls_.value();
    const float to = (float)linesHeight(lines_, width);
    const float lines =
        slide_ >= 1.0f || still ? to : (float)linesHeight(previousLines_, width) * (1.0f - slide_) + to * slide_;
    return (float)(segments(width).height + kLineGap) * controls + lines;
}

float PlaceRow::fold() const {
    if (!isVisible())
        return 0.0f;
    return synth::ui::prefersReducedMotion() ? 1.0f : fade_.progress();
}

int PlaceRow::heightNow(int width) const { return juce::roundToInt(shownHeight(width) * fold()); }

int PlaceRow::extraHeight(int width, int gap) const {
    return juce::roundToInt((shownHeight(width) + (float)gap) * fold());
}

void PlaceRow::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto s = segments(getWidth());
    const float shown = controls_.value();
    const bool still = synth::ui::prefersReducedMotion();
    const float controls = still ? (controls_.isShown() ? 1.0f : 0.0f) : shown;
    const float top = (float)(s.height + kLineGap) * controls;
    if (shown > 0.0f) {
        juce::Graphics::ScopedSaveState clip(g);
        // The line moves up as the segments leave: they are cut off above it, so words never cross words.
        if (shown < 1.0f && !still)
            g.reduceClipRegion(0, 0, getWidth(), (int)top);
        g.beginTransparencyLayer(shown * (pickable_ ? 1.0f : 0.5f));
        g.setFont(juce::Font(segments::kFontSize));
        g.setColour(c.textPrimary);
        g.drawText("Place", s.name, juce::Justification::centredLeft, false);
        for (size_t i = 0; i < 3; ++i)
            segments::paintBase(g, s.at[i].toFloat(), c, options_[i].available() ? hover_[i]->value() : 0.0f);
        // Under Reduce Motion the highlight fades from one segment to the other instead of sliding.
        if (still && slide_ < 1.0f)
            segments::paintChosen(g, s.at[(size_t)previousChoice_].toFloat(), c, 1.0f - slide_);
        segments::paintChosen(g, pillNow(s), c, still ? slide_ : 1.0f);
        for (size_t i = 0; i < 3; ++i) {
            const auto choice = (Choice)i;
            const float chosen = choice == choice_ ? slide_ : (choice == previousChoice_ ? 1.0f - slide_ : 0.0f);
            segments::paintWord(g, s.at[i].reduced(kSegmentPad / 2, 0), shortLabel(choice, s.at[i].getWidth()), c,
                                chosen, options_[i].available() ? 1.0f : 0.45f);
        }
        const auto whole = s.at[0].getUnion(s.at[1]).getUnion(s.at[2]);
        synth::ui::paintFocusRing(g, whole.toFloat(), *this, segments::kCorner);
        g.endTransparencyLayer();
    }
    if (lines_ == previousLines_) {
        paintLines(g, lines_, top, 1.0f);
        return;
    }
    if (slide_ < 1.0f)
        paintLines(g, previousLines_, top, 1.0f - slide_);
    paintLines(g, lines_, top, slide_);
}

int PlaceRow::segmentAt(juce::Point<int> p) const {
    if (!controls_.isShown())
        return -1;
    const auto s = segments(getWidth());
    for (int i = 0; i < 3; ++i)
        if (s.at[(size_t)i].contains(p))
            return i;
    return -1;
}

void PlaceRow::setHovered(int index) {
    hovered_ = index;
    for (int i = 0; i < 3; ++i)
        hover_[(size_t)i]->setShown(i == index && pickable_);
    const bool canPress = index >= 0 && pickable_ && options_[(size_t)index].available();
    setMouseCursor(canPress ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void PlaceRow::mouseMove(const juce::MouseEvent& e) { setHovered(segmentAt(e.getPosition())); }
void PlaceRow::mouseExit(const juce::MouseEvent&) { setHovered(-1); }

void PlaceRow::mouseUp(const juce::MouseEvent& e) {
    const int at = segmentAt(e.getPosition());
    if (at >= 0 && at == segmentAt(e.getMouseDownPosition()) && !e.mods.isPopupMenu())
        pick((Choice)at);
}

void PlaceRow::pick(Choice c) {
    if (c == choice_ || !pickable_ || !controls_.isShown() || !options_[(size_t)c].available())
        return;
    if (onPicked)
        onPicked(c);
}

bool PlaceRow::keyPressed(const juce::KeyPress& key) {
    const bool left = key == juce::KeyPress::leftKey;
    if (!left && key != juce::KeyPress::rightKey)
        return false;
    if (!controls_.isShown())
        return false;
    for (int i = (int)choice_ + (left ? -1 : 1); i >= 0 && i < 3; i += left ? -1 : 1)
        if (options_[(size_t)i].available()) {
            pick((Choice)i);
            if (hasKeyboardFocus(false))
                juce::AccessibilityHandler::postAnnouncement(options_[(size_t)choice_].label + ". " + lineText(),
                                                             juce::AccessibilityHandler::AnnouncementPriority::medium);
            break;
        }
    return true; // at the ends the arrow still belongs to the row
}

void PlaceRow::focusGained(FocusChangeType) { repaint(); }
void PlaceRow::focusLost(FocusChangeType) { repaint(); }

juce::String PlaceRow::getTooltip() {
    if (!controls_.isShown())
        return {};
    if (hovered_ < 0)
        return "Where the new part goes. Left and Right change it; no request is used";
    const auto& option = options_[(size_t)hovered_];
    return option.label + ": " + (option.available() ? planplace::joinedText(option.lines) : option.whyOff);
}

// The row is one stop, so its description says what each choice is and why one is off.
void PlaceRow::describe() {
    juce::String text = lineText();
    if (controls_.isShown()) {
        text << ". Left and Right change it.";
        for (const auto& option : options_)
            if (!option.available())
                text << " " << option.label << " is off: " << option.whyOff << ".";
    }
    setDescription(text);
}

std::unique_ptr<juce::AccessibilityHandler> PlaceRow::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::group, juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces{std::make_unique<synth::ui::ReadOnlyTextValue>(
            [this] { return controls_.isShown() ? options_[(size_t)choice_].label : lineText(); })});
}

void PlaceRow::addTestModeState(juce::DynamicObject& into) const {
    into.setProperty("shown", isShown());
    into.setProperty("choice", planplace::keyOf(choice_));
    into.setProperty("line", lineText());
    juce::StringArray marks;
    for (const auto& line : lines_)
        marks.add(effectmark::word(line.effect));
    into.setProperty("marks", marks.joinIntoString(" "));
    into.setProperty("resting", !controls_.isShown());
    juce::StringArray labels, off;
    for (const auto& option : options_) {
        labels.add(option.label);
        if (!option.available())
            off.add(option.whyOff);
    }
    into.setProperty("labels", labels.joinIntoString(" | "));
    into.setProperty("off", off.joinIntoString(" | "));
}

} // namespace synth
