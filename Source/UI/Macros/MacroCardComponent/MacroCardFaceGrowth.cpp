#include "MacroCardFaceGrowth.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Layout/ReducedMotion.h"
#include <algorithm>

namespace synth {

namespace {

// True when `longer` is `shorter` with items at the end of its last section, sections after it, or both.
bool endsWithMore(const CardLayout& shorter, const CardLayout& longer) {
    const auto& a = shorter.sections;
    const auto& b = longer.sections;
    if (a.empty() || a.size() > b.size() || shorter == longer)
        return false;
    for (size_t s = 0; s < a.size(); ++s) {
        auto kept = b[s];
        if (s + 1 == a.size() && kept.items.size() > a[s].items.size())
            kept.items.resize(a[s].items.size());
        if (!(kept == a[s]))
            return false;
    }
    return true;
}

// Every part of a body the change can add or take: a control under its member and parameter, a section's heading.
struct Part {
    juce::String key;
    juce::Component* widget = nullptr;
    juce::Component* label = nullptr;

    juce::Rectangle<int> bounds() const {
        return label != nullptr && label->isVisible() ? widget->getBounds().getUnion(label->getBounds())
                                                      : widget->getBounds();
    }
};

std::vector<Part> partsOf(const CardBody& body) {
    std::vector<Part> parts;
    const auto& plan = body.getPlan();
    for (const auto& item : plan.items)
        if (item.widget != nullptr && item.param != nullptr && item.widget->isVisible())
            parts.push_back({item.faceNode + "/" + item.param->paramID, item.widget, item.label});
    for (size_t s = 0; s < plan.sections.size(); ++s) {
        const auto& section = plan.sections[s];
        if (section.header != nullptr && section.header->isVisible())
            parts.push_back({"header/" + juce::String((int)s), section.header, nullptr});
        if (section.divider != nullptr && section.divider->isVisible())
            parts.push_back({"divider/" + juce::String((int)s), section.divider, nullptr});
    }
    return parts;
}

std::set<juce::String> keysOf(const CardLayout& layout) {
    std::set<juce::String> keys;
    for (size_t s = 0; s < layout.sections.size(); ++s) {
        keys.insert("header/" + juce::String((int)s));
        keys.insert("divider/" + juce::String((int)s));
        for (const auto& item : layout.sections[s].items)
            if (const auto* param = std::get_if<CardParamItem>(&item); param != nullptr && param->node)
                keys.insert(*param->node + "/" + param->paramId);
    }
    return keys;
}

} // namespace

// Reduce Motion and Animations Off show the new face at once, like every other change of a card's size.
bool MacroCardFaceGrowth::canAnimate() const {
    return (offScreen_ || glide_.canGlide()) && !ui::prefersReducedMotion() && !ui::animationsOff();
}

void MacroCardFaceGrowth::faceWillChange(const CardBody& body, const CardLayout& was, const CardLayout& now) {
    const int drawnHeight = card_.getHeight();
    const bool alreadyPending = pending_;
    finish();
    if (alreadyPending || !canAnimate() || !(endsWithMore(was, now) || endsWithMore(now, was)))
        return;
    pending_ = true;
    widthBefore_ = card_.getWidth();
    heightBefore_ = drawnHeight; // where a motion this one cuts short had got to
    const auto kept = keysOf(now);
    for (const auto& part : partsOf(body)) {
        shownBefore_.insert(part.key);
        if (kept.count(part.key) != 0)
            continue;
        const auto area = part.bounds();
        if (!area.isEmpty())
            leaving_.push_back({card_.createComponentSnapshot(area, true, 2.0f), area});
    }
}

void MacroCardFaceGrowth::faceChanged(const CardBody& body) {
    if (!pending_)
        return;
    for (const auto& part : partsOf(body))
        if (shownBefore_.count(part.key) == 0)
            arriving_.push_back({part.widget, part.label, part.bounds()});
}

// The card has its final size while the Scope is open, so the neighbours are given room for all of it once. The Scope
// would then slide a stretched picture of the card from its old size, over the controls growing in it, so the card is
// left out of it and glides by itself from the moment the Scope has closed.
void MacroCardFaceGrowth::settle(CardGlideAnimator& glide, uint32_t cardKey, bool animate,
                                 std::function<void()> landed) {
    if (!animate) {
        finish();
        return;
    }
    if (glide_.isGliding()) {
        card_.setSize(card_.getWidth(), heightFor(card_.getHeight()));
        return;
    }
    if (!pending_ || queued_)
        return;
    if (card_.getWidth() != widthBefore_ || glide.isCardExempt(cardKey)) { // another width, or an open layout editor
        finish();
        return;
    }
    queued_ = true;
    glide.setCardExempt(cardKey, true);
    glide.afterScopes([this, card = juce::Component::SafePointer<juce::Component>(&card_), &glide, cardKey,
                       landed = std::move(landed)] {
        glide.setCardExempt(cardKey, false);
        if (card != nullptr) // this belongs to the card
            start(heightBefore_, landed);
    });
}

void MacroCardFaceGrowth::start(int from, std::function<void()> landed) {
    queued_ = false;
    if (!std::exchange(pending_, false))
        return;
    shownBefore_.clear();
    const int to = card_.getHeight();
    if (!leaving_.empty() || !arriving_.empty()) {
        controls_ = std::make_unique<SwapMotion>(card_, std::exchange(leaving_, {}), std::exchange(arriving_, {}));
        if (from != to)
            controls_->rideContainer(CardHeightGlide::durationMs());
        if (offScreen_)
            controls_->holdForTest(nullptr);
        else
            controls_->run(nullptr);
    }
    if (from != to)
        glide_.begin(from, to, std::move(landed));
}

void MacroCardFaceGrowth::finish() {
    glide_.finish();
    releaseControls();
    pending_ = false;
    shownBefore_.clear();
    leaving_.clear();
}

void MacroCardFaceGrowth::releaseControls() {
    if (controls_ != nullptr)
        controls_->finish();
    controls_.reset();
    arriving_.clear();
}

void MacroCardFaceGrowth::stepForTest(double ms) {
    if (glide_.isGliding())
        glide_.stepForTest(ms);
    if (controls_ != nullptr)
        controls_->setElapsed(ms);
}

} // namespace synth
