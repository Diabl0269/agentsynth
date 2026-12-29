#include "SongSectionDetails.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth {

namespace {

juce::TextLayout layoutText(const juce::String& text, juce::Colour colour, bool bold, int width) {
    juce::AttributedString s;
    s.append(text, juce::Font(SongSectionDetails::kFontSize, bold ? juce::Font::bold : juce::Font::plain), colour);
    s.setWordWrap(juce::AttributedString::byWord);
    juce::TextLayout layout;
    layout.createLayout(s, (float)juce::jmax(20, width));
    return layout;
}

int heightOf(const juce::TextLayout& layout) { return juce::roundToInt(std::ceil(layout.getHeight())); }

int valueWidth(int panelWidth) {
    return panelWidth - 2 * SongSectionDetails::kPadX - SongSectionDetails::kLabelWidth -
           SongSectionDetails::kColumnGap;
}

} // namespace

SongSectionDetails::SongSectionDetails(SongSectionStrip& strip)
    : strip_(strip) {
    setComponentID("songSectionDetails");
    setTitle("Section details");
    setInterceptsMouseClicks(false, false);
    setVisible(false);
    fade_.setFadeOutMs(kMoveMs); // it closes the way it opened
    fade_.onFrame = [this] { changed(); };
    strip_.onOpenChanged = [this](bool animate) { sync(animate); };
}

SongSectionDetails::~SongSectionDetails() {
    switchDriver_.stop(updater_);
    strip_.onOpenChanged = nullptr;
}

void SongSectionDetails::setPlan(const songsteps::SongPlan& plan) {
    plan_ = plan;
    strip_.setPlan(plan);
    sync(true); // the open section may keep its place while its lines change
}

void SongSectionDetails::bind(SongSectionRef& store) {
    store_ = &store;
    const auto wanted = store;
    strip_.restoreOpen(wanted);
}

void SongSectionDetails::sync(bool animate) {
    const int index = strip_.openIndex();
    if (store_ != nullptr)
        *store_ = strip_.openRef();
    const bool move = animate && synth::ui::FadeVisibility::canAnimateIn(getParentComponent());
    if (index < 0) {
        if (!fade_.isShown())
            return;
        // The words stay as they are while the area folds away.
        if (move)
            fade_.setShown(false);
        else
            fade_.snapTo(false);
        changed();
        return;
    }
    Content next{plan_.sections[(size_t)index].name, songsteps::sectionDetailRows(plan_, index)};
    const bool wasOpen = fade_.isShown();
    if (wasOpen && next == current_)
        return;
    if (!(next == current_)) {
        const float from = shownHeight(getWidth());
        switchDriver_.stop(updater_);
        previous_ = current_;
        current_ = std::move(next);
        switch_ = 1.0f;
        if (move && isVisible()) {
            switch_ = 0.0f;
            switchFrom_ = from;
            switchDriver_.start(
                updater_, synth::ui::motionMs(kMoveMs, synth::ui::FadeVisibility::kReducedMs),
                [](float t) { return t; },
                [this](float t) {
                    switch_ = t;
                    changed();
                },
                [this] {
                    switch_ = 1.0f;
                    changed();
                });
        }
    }
    setDescription(songsteps::sectionDetailsPlainText(plan_, index));
    if (move)
        fade_.setShown(true);
    else
        fade_.snapTo(true);
    changed();
}

void SongSectionDetails::stepSwitchForTest(float t) {
    if (!switchDriver_.isRunning())
        return;
    if (t >= 1.0f)
        switchDriver_.stop(updater_);
    switch_ = juce::jlimit(0.0f, 1.0f, t);
    changed();
}

void SongSectionDetails::changed() {
    repaint();
    if (onHeightChanged)
        onHeightChanged();
}

int SongSectionDetails::fullHeight(const Content& content, int width) const {
    int h = kPadY + heightOf(layoutText(content.title, juce::Colours::black, true, width - 2 * kPadX));
    for (const auto& row : content.rows)
        h += kRowGap + heightOf(layoutText(row.value, juce::Colours::black, false, valueWidth(width)));
    return h + kPadY;
}

// The unfolded height: under Reduce Motion it is the new content's at once, else it glides there from where it was.
float SongSectionDetails::shownHeight(int width) const {
    const float to = (float)fullHeight(current_, width);
    if (switch_ >= 1.0f || synth::ui::prefersReducedMotion())
        return to;
    return switchFrom_ + (to - switchFrom_) * switch_;
}

// How far the area is unfolded. Under Reduce Motion only the fade moves: full while visible, gone once hidden.
float SongSectionDetails::fold() const {
    if (!isVisible())
        return 0.0f;
    return synth::ui::prefersReducedMotion() ? 1.0f : fade_.progress();
}

int SongSectionDetails::heightNow(int width) const { return juce::roundToInt(shownHeight(width) * fold()); }

int SongSectionDetails::extraHeight(int width, int gap) const {
    return juce::roundToInt((shownHeight(width) + (float)gap) * fold());
}

void SongSectionDetails::addTestModeState(juce::DynamicObject& into) const {
    into.setProperty("open", isOpen());
    into.setProperty("sectionName", current_.title);
    into.setProperty("lines", rowTexts().joinIntoString(" | "));
}

juce::StringArray SongSectionDetails::rowTexts() const {
    juce::StringArray out;
    for (const auto& row : current_.rows)
        out.add(row.label + ": " + row.value);
    return out;
}

void SongSectionDetails::draw(juce::Graphics& g, const Content& content, float alpha) const {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto title =
        layoutText(content.title, c.textPrimary.withMultipliedAlpha(alpha), true, getWidth() - 2 * kPadX);
    int y = kPadY;
    title.draw(g, {(float)kPadX, (float)y, (float)(getWidth() - 2 * kPadX), (float)heightOf(title)});
    y += heightOf(title);
    for (const auto& row : content.rows) {
        y += kRowGap;
        const auto value =
            layoutText(row.value, c.textPrimary.withMultipliedAlpha(alpha), false, valueWidth(getWidth()));
        const auto label = layoutText(row.label, c.textMuted.withMultipliedAlpha(alpha), false, kLabelWidth);
        label.draw(g, {(float)kPadX, (float)y, (float)kLabelWidth, (float)heightOf(label)});
        value.draw(g, {(float)(kPadX + kLabelWidth + kColumnGap), (float)y, (float)valueWidth(getWidth()),
                       (float)heightOf(value)});
        y += heightOf(value);
    }
}

// The same faint inset as the panel under Details.
void SongSectionDetails::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto r = getLocalBounds().toFloat();
    g.setColour(c.bg0.withAlpha(0.6f));
    g.fillRoundedRectangle(r, 6.0f);
    g.setColour(c.border);
    g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
    if (switch_ < 1.0f)
        draw(g, previous_, 1.0f - switch_);
    draw(g, current_, switch_);
}

std::unique_ptr<juce::AccessibilityHandler> SongSectionDetails::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}

} // namespace synth
