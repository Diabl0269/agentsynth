#include "SongPlanCard.h"
#include "AI/UsageSummary.h"
#include "AIChatComponent.h"
#include "CardActionRow.h"
#include "SongSectionTip.h"
#include "SoundPacks/CoreSounds.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/ReadableText.h"
#include <cmath>
#include <numeric>

namespace synth {

namespace {

constexpr int kStripHeight = 38;
constexpr int kCaptionHeight = 14;
constexpr int kRowHeight = 24;
constexpr int kLinkHeight = synth::ui::kTextLinkPrimaryHeight; // Continue with synths is the card's Primary pill
constexpr int kChipHeight = 20;
constexpr int kChipGap = 6;
constexpr int kSoundsBarHeight = 6;
constexpr int kDotSize = 8; // the busy dot beside a status line
constexpr int kDotGap = 6;

juce::String dotSeparator() { return juce::String::fromUTF8(" \xC2\xB7 "); }

juce::String usesText(int units) { return juce::String(units) + (units == 1 ? " use" : " uses"); }

// The height of one line of a label's text, for centring a dot on its first line.
int lineHeightOf(const juce::Label& label) { return juce::roundToInt(label.getFont().getHeight()); }

int wrappedHeight(const juce::Font& font, const juce::String& text, int width) {
    return AIChatComponent::computeWrappedTextHeight(font, text, width);
}

void styleLabel(juce::Label& label, float size, bool bold, bool accessible = true) {
    label.setFont(juce::Font(size, bold ? juce::Font::bold : juce::Font::plain));
    label.setBorderSize(juce::BorderSize<int>(0));
    label.setMinimumHorizontalScale(1.0f);
    label.setJustificationType(juce::Justification::topLeft);
    label.setAccessible(accessible);
    label.setInterceptsMouseClicks(false, false);
}

} // namespace

// -- one section of the strip --------------------------------------------------------------------------------------

class SongPlanCard::Segment
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    Segment(const songsteps::PlanSection& section, const juce::String& tip)
        : name(section.name)
        , bars(section.bars)
        , energy(section.energy) {
        setComponentID("songSection:" + section.name); // test mode hovers a block by name
        setTitle(section.name + ", " + juce::String(section.bars) + " bars");
        setDescription(tip);
        setTooltip(tip);
        setWantsKeyboardFocus(true);
    }

    void paint(juce::Graphics& g) override {
        const auto& c = synth::theme::themeOf(*this).colors;
        const juce::Colour fills[] = {c.hueViolet.withAlpha(0.55f), c.accent.withAlpha(0.45f),
                                      c.hueAmber.withAlpha(0.8f), c.hueGreen.withAlpha(0.85f), c.accent};
        const auto fill = fills[juce::jlimit(1, 5, energy) - 1];
        g.setColour(fill);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
        g.setColour(energy >= 3 ? c.iconInk : c.textPrimary);
        const auto label = shownLabel();
        const auto length = shownBars();
        auto area = getLocalBounds();
        g.setFont(juce::Font(10.0f, juce::Font::bold));
        if (length.isEmpty()) {
            g.drawText(label, area, juce::Justification::centred);
        } else {
            g.drawText(label, area.removeFromTop(area.getHeight() / 2 + 2), juce::Justification::centredBottom);
            g.setFont(juce::Font(9.5f));
            g.drawText(length, area, juce::Justification::centredTop);
        }
        synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this, 4.0f);
    }

    // The full name when it fits, else its first four, else three letters, else nothing (the tooltip and the
    // accessible name carry the full name and bars). Never a single letter, which reads as noise.
    juce::String shownLabel() const {
        const juce::Font font(10.0f);
        const float room = (float)getWidth() - 6.0f;
        for (const auto& candidate : {name, name.substring(0, 4), name.substring(0, 3)})
            if (candidate.length() >= 3 && juce::GlyphArrangement::getStringWidth(font, candidate) <= room)
                return candidate;
        return {};
    }

    // "16 bars" when it fits, else "16", else nothing; the tooltip and the accessible name always carry both.
    juce::String shownBars() const {
        const juce::Font font(9.5f);
        const float room = (float)getWidth() - 4.0f;
        for (const auto& candidate : {juce::String(bars) + " bars", juce::String(bars)})
            if (juce::GlyphArrangement::getStringWidth(font, candidate) <= room)
                return candidate;
        return {};
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress::rightKey || key == juce::KeyPress::leftKey) {
            moveKeyboardFocusToSibling(key == juce::KeyPress::rightKey);
            return true;
        }
        return false;
    }

private:
    juce::String name;
    int bars;
    int energy;
};

class SongPlanCard::Strip
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    Strip(const songsteps::SongPlan& plan) {
        setTitle("Sections");
        setDescription("The sections of the song, in order");
        setTooltip(
            "The song's sections in order; a block's width is its length in bars. Hover one to see what plays in it.");
        for (const auto& section : plan.sections) {
            // What goes into the section: how full it is planned, the tracks that play in it and what the plan says it
            // does.
            const auto tip = songsteps::sectionTipText(plan, section);
            segments.push_back(std::make_unique<Segment>(section, tip));
            bars.push_back(juce::jmax(1, section.bars));
            addAndMakeVisible(*segments.back());
        }
    }

    void resized() override {
        const int gap = 2;
        const int n = (int)segments.size();
        const int total = std::accumulate(bars.begin(), bars.end(), 0);
        const float usable = (float)juce::jmax(1, getWidth() - gap * (n - 1));
        float x = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float w = usable * (float)bars[(size_t)i] / (float)total;
            const int left = juce::roundToInt(x);
            const int right = i == n - 1 ? getWidth() : juce::roundToInt(x + w);
            segments[(size_t)i]->setBounds(left, 0, juce::jmax(2, right - left), getHeight());
            x += w + (float)gap;
        }
    }

    std::vector<std::unique_ptr<Segment>> segments;

private:
    std::vector<int> bars;
};

// -- the instrument chips ----------------------------------------------------------------------------------------

class SongPlanCard::Chips : public juce::Component {
public:
    explicit Chips(const songsteps::SongPlan& plan) {
        for (const auto& track : plan.tracks)
            names.add(track.name);
        setTitle("Instruments");
        setDescription(names.joinIntoString(", "));
    }

    int heightFor(int width) const {
        int rows = 1, x = 0;
        for (const auto& name : names) {
            const int w = chipWidth(name);
            if (x > 0 && x + w > width) {
                ++rows;
                x = 0;
            }
            x += w + kChipGap;
        }
        return rows * kChipHeight + (rows - 1) * 4;
    }

    void paint(juce::Graphics& g) override {
        const auto& c = synth::theme::themeOf(*this).colors;
        int x = 0, y = 0;
        g.setFont(juce::Font(12.0f));
        for (const auto& name : names) {
            const int w = chipWidth(name);
            if (x > 0 && x + w > getWidth()) {
                x = 0;
                y += kChipHeight + 4;
            }
            const juce::Rectangle<float> r((float)x, (float)y, (float)w, (float)kChipHeight);
            g.setColour(c.border);
            g.drawRoundedRectangle(r.reduced(0.5f), (float)kChipHeight / 2.0f, 1.0f);
            g.setColour(c.textPrimary);
            g.drawText(name, r.toNearestInt(), juce::Justification::centred);
            x += w + kChipGap;
        }
    }

private:
    static int chipWidth(const juce::String& name) {
        return (int)std::ceil(juce::GlyphArrangement::getStringWidth(juce::Font(12.0f), name)) + 18;
    }
    juce::StringArray names;
};

// -- a row of exclusive choices (Length, Detail)
// ------------------------------------------------------------------------

class SongPlanCard::Choice : public juce::Component {
public:
    Choice(const juce::String& what, const juce::StringArray& labels, int groupId, int selected,
           std::function<void(int)> onPicked)
        : picked(std::move(onPicked)) {
        for (int i = 0; i < labels.size(); ++i) {
            auto button = std::make_unique<Button>(labels[i]);
            button->setRadioGroupId(groupId);
            button->setClickingTogglesState(false);
            button->setTitle(what + ": " + labels[i]);
            button->setTooltip(what + " " + labels[i] +
                               (what == "Length" ? ": plan a song about this long" : ": how much detail"));
            button->onClick = [this, i] {
                if (i != current)
                    picked(i);
            };
            addAndMakeVisible(*button);
            buttons.push_back(std::move(button));
        }
        select(selected);
    }

    void select(int index) {
        current = index;
        for (int i = 0; i < (int)buttons.size(); ++i)
            buttons[(size_t)i]->setToggleState(i == index, juce::dontSendNotification);
    }

    void resized() override {
        const int n = (int)buttons.size();
        const int gap = 2;
        const int w = (getWidth() - gap * (n - 1)) / juce::jmax(1, n);
        for (int i = 0; i < n; ++i)
            buttons[(size_t)i]->setBounds(i * (w + gap), 0, w, getHeight());
    }

    void setEnabledAll(bool enabled) {
        for (auto& b : buttons)
            b->setEnabled(enabled);
    }
    juce::Button* button(int i) { return buttons[(size_t)i].get(); }

private:
    class Button : public juce::Button {
    public:
        explicit Button(const juce::String& text)
            : juce::Button(text) {
            setWantsKeyboardFocus(true);
        }
        void paintButton(juce::Graphics& g, bool highlighted, bool) override {
            const auto& c = synth::theme::themeOf(*this).colors;
            const auto r = getLocalBounds().toFloat();
            const bool on = getToggleState();
            g.setColour(on ? c.accent : (highlighted ? c.surfaceHi.brighter(0.1f) : c.surfaceHi));
            g.fillRoundedRectangle(r, 6.0f);
            g.setColour(on ? c.iconInk : c.textPrimary);
            g.setFont(juce::Font(12.0f, on ? juce::Font::bold : juce::Font::plain));
            g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred);
            synth::ui::paintFocusRing(g, r, *this, 6.0f);
        }
    };
    std::vector<std::unique_ptr<Button>> buttons;
    std::function<void(int)> picked;
    int current = 0;
};

// -- the card
// ------------------------------------------------------------------------------------------------------------

SongPlanCard::SongPlanCard(SongSession& sessionIn, Actions actionsIn)
    : SongCardBase(sessionIn.fadeInPending)
    , session(sessionIn)
    , actions(std::move(actionsIn))
    , shownPhase(sessionIn.phase) {
    session.fadeInPending = false;
    setTitle("Song plan");

    for (auto* l : {&titleLabel, &metaLabel, &keyLabel, &melodyLabel, &sectionsLabel, &specialLabel, &noticeLabel,
                    &costLabel, &detailsLabel, &lengthLabel, &detailLabel})
        addAndMakeVisible(*l);
    addChildComponent(soundsLabel);
    addChildComponent(soundsProgress);
    addChildComponent(continueLink);
    styleLabel(soundsLabel, 12.0f, false);
    soundsLabel.setTitle("Real instruments");
    soundsProgress.setSubject("Downloading the core instruments");
    continueLink.setTitle("Continue with synths");
    continueLink.setTooltip("Build now with synth sounds; they switch to the real instruments once the core "
                            "instruments are installed");
    continueLink.onClick = [this] { continueWithSynths(); };
    styleLabel(titleLabel, 15.0f, true);
    styleLabel(sectionsLabel, 11.0f, true, false);
    sectionsLabel.setText("Sections", juce::dontSendNotification);
    styleLabel(metaLabel, 12.0f, false);
    styleLabel(keyLabel, 12.0f, false);
    styleLabel(melodyLabel, 12.0f, false);
    styleLabel(specialLabel, 12.0f, false);
    styleLabel(noticeLabel, 12.0f, false);
    styleLabel(costLabel, 11.0f, false, false);
    costLabel.setJustificationType(juce::Justification::centredRight);
    costLabel.setVisible(false);
    styleLabel(detailsLabel, 12.0f, false);
    styleLabel(lengthLabel, 12.0f, false, false);
    styleLabel(detailLabel, 12.0f, false, false);
    lengthLabel.setText("Length", juce::dontSendNotification);
    detailLabel.setText("Detail", juce::dontSendNotification);

    const auto& plan = session.reply.plan;
    strip = std::make_unique<Strip>(plan);
    chips = std::make_unique<Chips>(plan);
    lengthChoice =
        std::make_unique<Choice>("Length", juce::StringArray{"2 min", "3 min", "4+"}, 4101, session.lengthIndex,
                                 [this](int i) { actions.onReplan(i, session.detailIndex); });
    detailChoice =
        std::make_unique<Choice>("Detail", juce::StringArray{"Light", "Full", "Rich"}, 4102, session.detailIndex,
                                 [this](int i) { actions.onReplan(session.lengthIndex, i); });
    for (auto* c :
         std::initializer_list<juce::Component*>{strip.get(), chips.get(), lengthChoice.get(), detailChoice.get()})
        addAndMakeVisible(*c);

    buildButton.setComponentID("planBuildButton");
    addAndMakeVisible(buildButton);
    buildButton.onClick = [this] {
        if (offerNeeded() && !session.needsSignIn)
            startDownload();
        else if (actions.onBuild)
            actions.onBuild();
    };
    addAndMakeVisible(cancelLink);
    cancelLink.setTitle("Cancel song plan");
    cancelLink.setTooltip("Dismiss this plan; nothing is spent");
    cancelLink.onClick = [this] {
        if (session.buildAfterDownload) {
            session.buildAfterDownload = false;
            for (const auto& id : planPacks())
                installer_->cancel(id);
        }
        if (actions.onCancel)
            actions.onCancel();
    };
    addAndMakeVisible(detailsLink);
    detailsLink.setTooltip("Show or hide what happens in each section");
    detailsLink.setOpen(false);
    detailsLink.onOpenRequested = [this](bool open) {
        detailsOpen = open;
        detailsLink.setOpen(open);
        detailsFade_.setShown(open);
        layoutChanged();
    };
    detailsLabel.setText(detailsText(), juce::dontSendNotification);
    detailsLabel.setVisible(false);
    noticeLabel.setVisible(false);
    for (auto* dot : {&noticeDot, &soundsDot}) {
        dot->setSize(kDotSize, kDotSize);
        dot->setInterceptsMouseClicks(false, false);
        dot->setAccessible(false); // decorative: the line beside it says what is going on
        addChildComponent(*dot);
    }
    noticeDot.setComponentID("planUpdatingDot");
    soundsDot.setComponentID("planSoundsBusyDot");
    noticeDotFade_.onHidden = [this] { noticeDot.stopPulse(vblank); };
    soundsDotFade_.onHidden = [this] { soundsDot.stopPulse(vblank); };

    controlsFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{
        strip.get(), &sectionsLabel, chips.get(), &specialLabel, &lengthLabel, lengthChoice.get(), &detailLabel,
        detailChoice.get(), &buildButton, &cancelLink, &detailsLink});
    controlsFade_->onFrame = [this] { layoutChanged(); };
    detailsFade_.onFrame = [this] { layoutChanged(); };
    noticeFade_.onFrame = [this] { layoutChanged(); };
    noticeDotFade_.onFrame = [this] { layoutChanged(); };
    soundsDotFade_.onFrame = [this] { layoutChanged(); };
    soundsFade_.onFrame = [this] { layoutChanged(); };
    soundsBarFade_.onFrame = [this] { layoutChanged(); };
    installer_->addListener(this);
    applyBuildColours();
    refresh();
    // Download first was pressed on an earlier card of this session (the chat rebuilt its bubbles) and the pack has
    // landed since: build now, after the chat has taken this card.
    if (session.buildAfterDownload && packsInstalled()) {
        session.buildAfterDownload = false;
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<SongPlanCard>(this)] {
            if (safe != nullptr && safe->actions.onBuild)
                safe->actions.onBuild();
        });
    }
}

SongPlanCard::~SongPlanCard() {
    installer_->removeListener(this);
    noticeDot.stopPulse(vblank);
    soundsDot.stopPulse(vblank);
}

void SongPlanCard::setBusyDot(SpinnerDot& dot, synth::ui::FadeVisibility& fade, bool busy) {
    fade.setShown(busy);
    if (busy)
        dot.startPulse(vblank);
    else if (!fade.isFading())
        dot.stopPulse(vblank);
}

juce::String SongPlanCard::detailsText() const {
    const auto& plan = session.reply.plan;
    juce::StringArray lines;
    for (const auto& s : plan.sections)
        lines.add(s.name + ", " + juce::String(s.bars) + " bars" +
                  (s.key.isNotEmpty() ? ", in " + s.key : juce::String()) +
                  (s.description.isNotEmpty() ? ": " + s.description : juce::String()));
    if (plan.laneCount > 0)
        lines.add(juce::String(plan.laneCount) + (plan.laneCount == 1 ? " automation lane" : " automation lanes"));
    return lines.joinIntoString("\n");
}

juce::String SongPlanCard::sectionsTooltipForTesting() const { return strip->getTooltip(); }
juce::String SongPlanCard::buildButtonText() const { return buildButton.getButtonText(); }
juce::Component* SongPlanCard::sectionSegment(int index) const { return strip->segments[(size_t)index].get(); }
juce::String SongPlanCard::sectionSegmentLabelForTesting(int index) const {
    return strip->segments[(size_t)index]->shownLabel();
}
int SongPlanCard::sectionSegmentCount() const { return (int)strip->segments.size(); }
void SongPlanCard::chooseForTesting(int lengthIndex, int detailIndex) {
    if (lengthIndex != session.lengthIndex)
        lengthChoice->button(lengthIndex)->onClick();
    else if (detailIndex != session.detailIndex)
        detailChoice->button(detailIndex)->onClick();
}
void SongPlanCard::pressBuildForTesting() { buildButton.onClick(); }

// Build song is the card's primary action, so it is filled with the accent like the edit-plan card's Apply; its text
// falls back to white or black where the theme's text colour does not read on the fill. Set as values, so re-applied
// once parented (the theme is known) and on a live theme switch.
void SongPlanCard::applyBuildColours() {
    const auto& c = colours();
    buildButton.setColour(juce::TextButton::buttonColourId, c.accent);
    buildButton.setColour(juce::TextButton::textColourOffId, synth::theme::readableTextOn(c.accent, c.textPrimary));
}

void SongPlanCard::parentHierarchyChanged() {
    SongCardBase::parentHierarchyChanged();
    applyBuildColours();
}

void SongPlanCard::lookAndFeelChanged() { applyBuildColours(); }

void SongPlanCard::refresh() {
    const RowsScope scan(*this);
    const auto& plan = session.reply.plan;
    titleLabel.setText(plan.title, juce::dontSendNotification);
    metaLabel.setText(songsteps::planMetaText(plan), juce::dontSendNotification);
    metaLabel.setTitle("Length, tempo and sections");
    const auto keyText = songsteps::planKeyChangesText(plan);
    keyLabel.setText(keyText, juce::dontSendNotification);
    keyLabel.setTitle("Song key");
    keyLabel.setVisible(keyText.isNotEmpty());
    const auto melodyText = songsteps::planMelodyText(plan, session.sentMelodyName);
    melodyLabel.setText(melodyText, juce::dontSendNotification);
    melodyLabel.setTitle("Melody");
    melodyLabel.setVisible(melodyText.isNotEmpty());
    specialLabel.setText(plan.special, juce::dontSendNotification);
    lengthChoice->select(session.lengthIndex);
    detailChoice->select(session.detailIndex);

    const int units = session.reply.units;
    buildButton.setButtonText("Build song" + dotSeparator() + usesText(units));
    buildButton.setTitle("Build song, " + usesText(units));
    buildButton.setTooltip("Spend " + usesText(units) + " to build this song step by step");
    refreshOffer();
    // Signed out: the same button asks to sign in, and the cost stands beside it. Nothing is sent by pressing it.
    const bool signIn = session.needsSignIn;
    buildButton.setGlyph(signIn ? std::optional(synth::theme::Glyph::Person) : std::nullopt);
    if (signIn) {
        buildButton.setButtonText("Sign in to create");
        buildButton.setTitle("Sign in to create, " + usesText(units));
        buildButton.setTooltip("Sign in, then this song starts building");
    }
    costLabel.setText("Uses " + juce::String(units), juce::dontSendNotification);
    costLabel.setVisible(signIn);
    applyPhase();
    layoutChanged();
}

// The phase decides what can be pressed and what the line under the buttons says; every change of what is shown goes
// through a fade, and the card's height follows the fades.
void SongPlanCard::applyPhase() {
    const RowsScope scan(*this);
    const bool replanning = session.phase == SongSession::Phase::replanning;
    const bool dismissed = session.phase == SongSession::Phase::dismissed;
    const bool active = session.phase == SongSession::Phase::ready;
    lengthChoice->setEnabledAll(active);
    detailChoice->setEnabledAll(active);
    buildButton.setEnabled(active && !downloadBusy());

    juce::String notice = session.notice;
    if (notice.isEmpty() && session.needsSignIn)
        notice = "Your request waits here. Nothing is sent until you sign in. A free account has " +
                 juce::String(UsageSummary::kFreeMonthlyUses) + " uses a month.";
    if (replanning)
        notice = "Updating the plan. Nothing is spent.";
    else if (dismissed)
        notice = "Plan dismissed. Nothing was spent.";
    noticeLabel.setText(notice, juce::dontSendNotification);
    noticeLabel.setTitle("Plan status");
    noticeFade_.setShown(notice.isNotEmpty());
    setBusyDot(noticeDot, noticeDotFade_, replanning);
    controlsFade_->setShown(!dismissed);
    soundsFade_.setShown(offerNeeded() && !dismissed);
    if (dismissed && detailsOpen) {
        detailsOpen = false;
        detailsLink.setOpen(false);
        detailsFade_.setShown(false);
    }
    shownPhase = session.phase;
}

int SongPlanCard::layoutFor(int width, bool apply) {
    const int inner = juce::jmax(60, width - kPadding * 2);
    int y = kPadding;
    auto place = [&](juce::Component& c, int h, int x = 0, int w = -1) {
        if (apply)
            c.setBounds(kPadding + x, y, w < 0 ? inner : w, h);
        return h;
    };
    auto next = [&](int h) { y += h + kGap; };

    // The song's name first, then its length, tempo and key (the build card starts with the same two lines).
    next(place(titleLabel, wrappedHeight(titleLabel.getFont(), titleLabel.getText(), inner)));
    y -= kGap / 2;
    const int metaHeight = place(metaLabel, wrappedHeight(metaLabel.getFont(), metaLabel.getText(), inner));
    y += metaHeight + kGap;
    // Only a plan that changes key during the song has this line; a single key is already in the meta line.
    if (keyLabel.getText().isNotEmpty()) {
        y -= kGap / 2;
        const int keyHeight = place(keyLabel, wrappedHeight(keyLabel.getFont(), keyLabel.getText(), inner));
        y += keyHeight + kGap;
    } else if (apply) {
        keyLabel.setBounds(0, 0, 0, 0);
    }
    // Only a request that carried a melody has this line.
    if (melodyLabel.getText().isNotEmpty()) {
        y -= kGap / 2;
        const int melodyHeight = place(melodyLabel, wrappedHeight(melodyLabel.getFont(), melodyLabel.getText(), inner));
        y += melodyHeight + kGap;
    } else if (apply) {
        melodyLabel.setBounds(0, 0, 0, 0);
    }

    // The block the fade hides: everything below the title and meta line.
    const float shown = controlsFade_ ? controlsFade_->progress() : 1.0f;
    int block = 0;
    int by = y;
    auto stack = [&](juce::Component& c, int h, int x = 0, int w = -1) {
        if (apply)
            c.setBounds(kPadding + x, by, w < 0 ? inner : w, h);
        by += h + kGap;
        block += h + kGap;
    };
    stack(sectionsLabel, kCaptionHeight);
    by -= 4;
    block -= 4;
    stack(*strip, kStripHeight);
    stack(*chips, chips->heightFor(inner));
    if (session.reply.plan.special.isNotEmpty())
        stack(specialLabel, wrappedHeight(specialLabel.getFont(), specialLabel.getText(), inner));
    else if (apply)
        specialLabel.setBounds(0, 0, 0, 0);
    // The offer fades in and out, so each row's height follows its fade.
    {
        const int soundsIndent = juce::roundToInt((float)(kDotSize + kDotGap) * soundsDotFade_.progress());
        const int line = wrappedHeight(soundsLabel.getFont(), soundsLabel.getText(), inner - soundsIndent);
        const int lineNow = juce::roundToInt((float)(line + kGap) * soundsFade_.progress());
        if (apply) {
            soundsLabel.setBounds(kPadding + soundsIndent, by, inner - soundsIndent, line);
            soundsDot.setTopLeftPosition(kPadding, by + (lineHeightOf(soundsLabel) - kDotSize) / 2);
        }
        by += lineNow;
        block += lineNow;
        const int barNow = juce::roundToInt((float)(kSoundsBarHeight + kGap) * soundsBarFade_.progress());
        if (apply)
            soundsProgress.setBounds(kPadding, by, inner, kSoundsBarHeight);
        by += barNow;
        block += barNow;
    }
    const int labelW = 52;
    for (auto [label, choice] : {std::pair<juce::Label*, Choice*>{&lengthLabel, lengthChoice.get()},
                                 std::pair<juce::Label*, Choice*>{&detailLabel, detailChoice.get()}}) {
        if (apply) {
            label->setBounds(kPadding, by + 4, labelW, 16);
            choice->setBounds(kPadding + labelW, by, inner - labelW, kRowHeight);
        }
        by += kRowHeight + kGap;
        block += kRowHeight + kGap;
    }
    // One action row (CardActionRow): Cancel at the far left, Build song in the right corner sized to its text, which
    // carries the cost; what is left lives in the title bar's usage widget only.
    {
        if (apply) {
            synth::ui::cardactions::Row row;
            row.link = &cancelLink;
            row.linkWidth = cancelLink.getIdealWidth();
            row.primary = &buildButton;
            if (session.needsSignIn) {
                row.middle = &costLabel;
                row.middleWidth = 52;
            }
            row.primaryWidth =
                juce::jmin(synth::ui::cardactions::fitWidth(buildButton, 12, 64) + buildButton.glyphWidth(),
                           inner - row.linkWidth - synth::ui::cardactions::kButtonGap -
                               (row.middle != nullptr ? row.middleWidth + synth::ui::cardactions::kButtonGap : 0));
            synth::ui::cardactions::layout({kPadding, by, inner, synth::ui::cardactions::kRowHeight}, row);
        }
        by += synth::ui::cardactions::kRowHeight + kGap;
        block += synth::ui::cardactions::kRowHeight + kGap;
    }
    {
        const int linkNow = juce::roundToInt((float)(kLinkHeight + kGap) * soundsFade_.progress());
        if (apply)
            continueLink.setBounds(kPadding, by, continueLink.getIdealWidth(), kLinkHeight);
        by += linkNow;
        block += linkNow;
    }
    stack(detailsLink, synth::ui::kFoldSectionHeaderHeight);
    const int detailsFull = wrappedHeight(detailsLabel.getFont(), detailsLabel.getText(), inner);
    const int detailsNow = juce::roundToInt((float)detailsFull * detailsFade_.progress());
    if (apply)
        detailsLabel.setBounds(kPadding, by - kGap / 2, inner, detailsFull);
    block += detailsNow;
    y += juce::roundToInt((float)block * shown);

    // The busy dot takes the line's left end while the plan updates; the text slides over by its fade.
    const int noticeIndent = juce::roundToInt((float)(kDotSize + kDotGap) * noticeDotFade_.progress());
    const int noticeFull = wrappedHeight(noticeLabel.getFont(), noticeLabel.getText(), inner - noticeIndent);
    if (apply) {
        noticeLabel.setBounds(kPadding + noticeIndent, y - kGap / 2, inner - noticeIndent, noticeFull);
        noticeDot.setTopLeftPosition(kPadding, y - kGap / 2 + (lineHeightOf(noticeLabel) - kDotSize) / 2);
    }
    y += juce::roundToInt((float)(noticeFull + kGap) * noticeFade_.progress());
    return y - kGap / 2 + kPadding;
}

} // namespace synth
