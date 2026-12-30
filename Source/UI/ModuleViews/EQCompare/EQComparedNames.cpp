#include "EQComparedNames.h"

#include "UI/Layout/PointerState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr float kDot = 7.0f;
constexpr float kDotGap = 4.0f;
constexpr float kGap = 8.0f;
constexpr float kShortestText = 28.0f;

juce::Font nameFont() { return synth::theme::AppLookAndFeel::uiFont(11.0f); }

float textWidth(const juce::String& text) {
    return std::ceil(juce::GlyphArrangement::getStringWidth(nameFont(), text)) + 1.0f;
}

juce::String cutTo(const juce::String& text, float width) {
    if (textWidth(text) <= width)
        return text;
    auto cut = text;
    while (cut.length() > 1 && textWidth(cut + "...") > width)
        cut = cut.dropLastCharacters(1);
    return cut.trimEnd() + "...";
}

// The widest one length every text may have for all of them to fit in `room`.
float equalShare(std::vector<float> widths, float room) {
    std::sort(widths.begin(), widths.end());
    for (std::size_t i = 0; i < widths.size(); ++i) {
        const float share = room / (float)(widths.size() - i);
        if (widths[i] > share)
            return share;
        room -= widths[i];
    }
    return widths.empty() ? 0.0f : widths.back();
}
} // namespace

EQComparedNames::EQComparedNames() {
    setComponentID("eqCardCompared");
    setTitle("Compared tracks");
}

std::vector<EQComparedNames::Placed> EQComparedNames::place(const std::vector<Name>& names, int room) {
    const int total = (int)names.size();
    for (int shown = juce::jmin(kMostNames, total); total > 0; --shown) {
        const int rest = total - shown;
        const auto more = "+" + juce::String(rest);
        const float moreWidth = rest > 0 ? textWidth(more) : 0.0f;
        const int items = shown + (rest > 0 ? 1 : 0);
        std::vector<float> widths;
        for (int i = 0; i < shown; ++i)
            widths.push_back(textWidth(names[(size_t)i].name));
        const float forText = (float)room - moreWidth - kGap * (float)(items - 1) - (kDot + kDotGap) * (float)shown;
        const float share = equalShare(widths, forText);
        const bool readable = std::all_of(widths.begin(), widths.end(), [share](float w) {
            return juce::jmin(w, share) >= juce::jmin(w, kShortestText);
        });
        if (!readable && shown > 0)
            continue;

        std::vector<Placed> placed;
        float x = 0.0f;
        for (int i = 0; i < shown; ++i) {
            const auto& name = names[(size_t)i];
            const auto text = cutTo(name.name, share);
            const float width = kDot + kDotGap + textWidth(text);
            placed.push_back({name.id, text, text == name.name ? juce::String() : name.name, name.colour, x, width});
            x += width + kGap;
        }
        if (rest > 0 && x + moreWidth <= (float)room) {
            juce::StringArray others;
            for (int i = shown; i < total; ++i)
                others.add(names[(size_t)i].name);
            placed.push_back({{}, more, others.joinIntoString(", "), {}, x, moreWidth});
        }
        return placed;
    }
    return {};
}

void EQComparedNames::aim(std::vector<Placed> wanted) {
    for (auto& item : items_) {
        item.fromX = item.x;
        item.fromAlpha = item.alpha;
        item.leaving = true;
    }
    for (auto& placed : wanted) {
        const auto found =
            std::find_if(items_.begin(), items_.end(), [&placed](const Item& item) { return item.at.id == placed.id; });
        if (found == items_.end()) {
            items_.push_back({placed, placed.x, 0.0f, placed.x, 0.0f, false});
        } else {
            found->at = placed;
            found->leaving = false;
        }
    }
}

void EQComparedNames::step(float progress) {
    for (auto& item : items_) {
        item.x = item.leaving ? item.fromX : item.fromX + (item.at.x - item.fromX) * progress;
        item.alpha = item.fromAlpha + ((item.leaving ? 0.0f : 1.0f) - item.fromAlpha) * progress;
    }
    if (progress >= 1.0f)
        std::erase_if(items_, [](const Item& item) { return item.leaving; });
    repaint();
}

juce::StringArray EQComparedNames::texts() const {
    std::vector<Placed> resting;
    for (const auto& item : items_)
        if (!item.leaving)
            resting.push_back(item.at);
    std::sort(resting.begin(), resting.end(), [](const auto& a, const auto& b) { return a.x < b.x; });
    juce::StringArray result;
    for (const auto& placed : resting)
        result.add(placed.text);
    return result;
}

void EQComparedNames::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.setFont(nameFont());
    for (const auto& item : items_) {
        auto area = juce::Rectangle<float>(item.x, 0.0f, item.at.width, (float)getHeight());
        if (!item.at.id.isEmpty()) {
            g.setColour(item.at.colour.withMultipliedAlpha(item.alpha));
            g.fillEllipse(area.removeFromLeft(kDot).withSizeKeepingCentre(kDot, kDot));
            area.removeFromLeft(kDotGap);
        }
        g.setColour((item.at.id.isEmpty() ? colors.textMuted : colors.textPrimary).withMultipliedAlpha(item.alpha));
        g.drawText(item.at.text, area, juce::Justification::centredLeft, false);
    }
}

const EQComparedNames::Item* EQComparedNames::itemAt(float x) const {
    for (const auto& item : items_)
        if (!item.leaving && item.at.tip.isNotEmpty() && x >= item.x && x < item.x + item.at.width)
            return &item;
    return nullptr;
}

bool EQComparedNames::hitTest(int x, int) { return itemAt((float)x) != nullptr; }

juce::String EQComparedNames::getTooltip() {
    const auto* item = itemAt((float)synth::ui::pointerIn(*this).x);
    return item != nullptr ? item->at.tip : juce::String();
}

} // namespace synth::ui
