#include "ChatAtNames.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth {

// Concern: the @ list -- when the field's text opens it, how it looks and moves, and the keys and clicks that pick a
// row. Which names it offers, and what a pick adds, are the chat's (AIChatComponentSelection.cpp).

namespace {
constexpr int kPad = 4;
constexpr int kMinWidth = 180;
constexpr int kMaxWidth = 380;
constexpr int kMaxQueryChars = 40;
constexpr int kPollMs = 80; // the caret moves without a notification
constexpr float kTextInset = 8.0f;

juce::Font rowFont(const juce::Component& c) {
    return juce::Font(juce::FontOptions(synth::theme::themeOf(c).type.label + 2.5f));
}

juce::String dot() { return juce::String::fromUTF8(" \xc2\xb7 "); }
} // namespace

class ChatAtNames::RowView : public juce::Component {
public:
    RowView(ChatAtNames& owner, int index, const Choice& choice)
        : owner_(owner)
        , index_(index)
        , choice_(choice) {
        setComponentID("aiAtNamesRow");
        setTitle(choice.name + ", " + choice.kind);
        setMouseClickGrabsKeyboardFocus(false);
        setWantsKeyboardFocus(false);
    }
    int idealWidth() const {
        return juce::roundToInt(
                   juce::GlyphArrangement::getStringWidth(rowFont(*this), choice_.name + dot() + choice_.kind)) +
               2 * (int)kTextInset;
    }
    void setLitRow(bool lit) {
        if (lit != lit_) {
            lit_ = lit;
            repaint();
        }
    }
    void paint(juce::Graphics& g) override {
        const auto& theme = synth::theme::themeOf(*this);
        if (lit_) {
            g.setColour(theme.colors.accent.withAlpha(0.22f));
            g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2.0f, 1.0f), theme.metrics.cornerRadius * 0.6f);
        }
        const auto font = rowFont(*this);
        auto area = getLocalBounds().toFloat().reduced(kTextInset, 0.0f);
        const float nameWidth = juce::GlyphArrangement::getStringWidth(font, choice_.name);
        g.setFont(font);
        g.setColour(theme.colors.textPrimary);
        g.drawText(choice_.name, area, juce::Justification::centredLeft, true);
        g.setColour(theme.colors.textMuted);
        g.drawText(dot() + choice_.kind, area.withTrimmedLeft(nameWidth), juce::Justification::centredLeft, true);
    }
    void mouseEnter(const juce::MouseEvent&) override { owner_.setLit(index_, false); }
    void mouseMove(const juce::MouseEvent&) override { owner_.setLit(index_, false); }
    void mouseDown(const juce::MouseEvent&) override { owner_.pickRow(index_); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::listItem);
    }

private:
    ChatAtNames& owner_;
    int index_;
    Choice choice_;
    bool lit_ = false;
};

ChatAtNames::ChatAtNames(juce::TextEditor& field)
    : field_(field)
    , fade_({this}) {
    setComponentID("aiAtNames");
    setMouseClickGrabsKeyboardFocus(false);
    setWantsKeyboardFocus(false);
    setVisible(false);
    fade_.setFadeOutMs(synth::ui::FadeVisibility::kFadeInMs); // 160 ms both ways
    field_.addListener(this);
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        into.setProperty("open", open_);
        into.setProperty("query", query_);
        into.setProperty("rows", rowsText());
        into.setProperty("lit", lit());
        into.setProperty("laidOut", laidOutText());
    });
}

ChatAtNames::~ChatAtNames() {
    stopTimer();
    slide_.stop();
    field_.removeListener(this);
}

juce::String ChatAtNames::rowsText() const {
    juce::StringArray all;
    for (const auto& row : rows_)
        all.add(row.name + dot() + row.kind);
    return open_ ? all.joinIntoString("|") : juce::String();
}

// How many rows the list shows with a size of their own: "2/2" reads right, "0/2" is an empty box.
juce::String ChatAtNames::laidOutText() const {
    int sized = 0;
    for (const auto& view : views_)
        sized += view->getBounds().isEmpty() ? 0 : 1;
    return open_ ? juce::String(sized) + "/" + juce::String((int)views_.size()) : juce::String();
}

juce::String ChatAtNames::litSpoken() const {
    return open_ && lit_ < (int)rows_.size() ? rows_[(size_t)lit_].name + ", " + rows_[(size_t)lit_].kind
                                             : juce::String();
}

juce::Component* ChatAtNames::rowComponent(int index) const {
    return index >= 0 && index < (int)views_.size() ? views_[(size_t)index].get() : nullptr;
}

void ChatAtNames::update() {
    const auto text = field_.getText();
    const int caret = field_.getCaretPosition();
    const auto before = text.substring(0, caret);
    const int at = before.lastIndexOfChar('@');
    const bool atWordStart = at == 0 || (at > 0 && juce::CharacterFunctions::isWhitespace(before[at - 1]));
    const auto typed = at >= 0 ? before.substring(at + 1) : juce::String();
    // "@" and a letter; the word may hold spaces ("Reverb Hall") for as long as something still matches it.
    if (at < 0 || !atWordStart || typed.isEmpty() || !juce::CharacterFunctions::isLetter(typed[0]) ||
        typed.length() > kMaxQueryChars || typed.containsAnyOf("\r\n") || !field_.isEnabled() || field_.isReadOnly()) {
        close();
        return;
    }
    auto rows = find ? find(typed) : std::vector<Choice>();
    if ((int)rows.size() > kMaxRows)
        rows.resize((size_t)kMaxRows);
    if (rows.empty()) {
        close();
        return;
    }
    const bool same = open_ && typed == query_ && at == at_;
    query_ = typed;
    at_ = at;
    if (!same)
        show(std::move(rows));
    else
        place();
}

void ChatAtNames::show(std::vector<Choice> rows) {
    const bool opening = !open_;
    rows_ = std::move(rows);
    lit_ = opening ? 0 : juce::jlimit(0, (int)rows_.size() - 1, lit_);
    open_ = true;
    rebuildRows();
    setTitle("Names matching @" + query_);
    place();
    if (!opening)
        return;
    toFront(false);
    startTimer(kPollMs);
    const bool slides = synth::ui::FadeVisibility::canAnimateIn(getParentComponent()) &&
                        !synth::ui::prefersReducedMotion() && !synth::ui::animationsOff();
    fade_.setShown(true);
    if (slides) {
        // home_ is read per frame: typing while the list slides in can narrow it.
        slide_.start(
            updater_, synth::ui::FadeVisibility::kFadeInMs, synth::ui::easeOutCubic,
            [this](float t) { setBounds(home_.translated(0, juce::roundToInt((1.0f - t) * kSlidePx))); },
            [this] { setBounds(home_); });
    }
}

void ChatAtNames::rebuildRows() {
    views_.clear();
    removeAllChildren();
    for (int i = 0; i < (int)rows_.size(); ++i) {
        views_.push_back(std::make_unique<RowView>(*this, i, rows_[(size_t)i]));
        addAndMakeVisible(*views_.back());
    }
    if (!views_.empty())
        views_[(size_t)lit_]->setLitRow(true);
    // New rows have no bounds, and place() sets the same bounds again when the count and width hold, so JUCE would
    // not call resized().
    resized();
}

// Above the field, its left edge under the `@`.
void ChatAtNames::place() {
    auto* parent = getParentComponent();
    if (parent == nullptr)
        return;
    int width = kMinWidth;
    for (const auto& view : views_)
        width = juce::jmax(width, view->idealWidth() + 2 * kPad);
    width = juce::jmin(width, kMaxWidth, juce::jmax(kMinWidth, parent->getWidth() - 16));
    const int height = (int)rows_.size() * kRowHeight + 2 * kPad;
    const auto atBox = field_.getTextBounds({at_, at_ + 1}).getBounds();
    const auto origin = parent->getLocalPoint(&field_, juce::Point<int>(atBox.getX(), 0));
    const int x = juce::jlimit(8, juce::jmax(8, parent->getWidth() - width - 8), origin.x);
    const int fieldTop = parent->getLocalPoint(&field_, juce::Point<int>(0, 0)).y;
    home_ = {x, juce::jmax(0, fieldTop - 4 - height), width, height};
    if (!slide_.isRunning())
        setBounds(home_);
}

void ChatAtNames::resized() {
    auto area = getLocalBounds().reduced(kPad);
    for (auto& view : views_)
        view->setBounds(area.removeFromTop(kRowHeight));
}

void ChatAtNames::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme.colors.surface);
    g.fillRoundedRectangle(bounds, theme.metrics.cornerRadius * 0.6f);
    g.setColour(theme.colors.border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), theme.metrics.cornerRadius * 0.6f, theme.metrics.borderWidth);
}

void ChatAtNames::close() {
    if (!open_)
        return;
    open_ = false;
    stopTimer();
    slide_.stop();
    fade_.setShown(false);
    query_ = {};
}

void ChatAtNames::setLit(int index, bool speak) {
    if (!open_ || index < 0 || index >= (int)views_.size() || index == lit_)
        return;
    views_[(size_t)lit_]->setLitRow(false);
    lit_ = index;
    views_[(size_t)lit_]->setLitRow(true);
    if (speak)
        juce::AccessibilityHandler::postAnnouncement(litSpoken(),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
}

bool ChatAtNames::handleKey(const juce::KeyPress& key) {
    if (!open_)
        return false;
    if (key.isKeyCode(juce::KeyPress::escapeKey)) {
        close();
        return true;
    }
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    const int count = (int)rows_.size();
    if (key.isKeyCode(juce::KeyPress::downKey) || key.isKeyCode(juce::KeyPress::upKey)) {
        const int step = key.isKeyCode(juce::KeyPress::downKey) ? 1 : -1;
        setLit((lit_ + step + count) % count, true);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::tabKey)) {
        pickRow(lit_);
        return true;
    }
    return false;
}

void ChatAtNames::pickRow(int index) {
    if (!open_ || index < 0 || index >= (int)rows_.size())
        return;
    const auto choice = rows_[(size_t)index];
    const int from = at_;
    const int to = field_.getCaretPosition();
    close();
    // Out goes `@word`; the caret stays where the `@` was.
    field_.setHighlightedRegion({from, juce::jmax(from, to)});
    field_.insertTextAtCaret({});
    field_.setCaretPosition(from);
    if (picked)
        picked(choice);
}

std::unique_ptr<juce::AccessibilityHandler> ChatAtNames::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::list);
}

} // namespace synth
