// AllEqsEditLineLayout.cpp -- which items the line holds, where they rest, and how they come, go and slide.
#include "AllEqsEditLine.h"

#include "EqEditLineParts.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kItemGap = 6;
constexpr int kMostChips = 4;
constexpr int kMostChipsWithoutList = 3;

int labelWidth(const juce::Component& label) {
    const auto& text = static_cast<const juce::Label&>(label);
    return (int)std::ceil(juce::GlyphArrangement::getStringWidth(text.getFont(), text.getText())) + 2;
}

juce::String chipId(const juce::String& strip) { return "eqLineChip:" + strip; }
} // namespace

AllEqsEditLine::Item& AllEqsEditLine::add(const juce::String& id, std::unique_ptr<juce::Component> component) {
    auto& item = items_[id];
    item.component = std::move(component);
    item.key = (KeyedPointTween::Key)items_.size();
    addChildComponent(*item.component);
    item.fade = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{item.component.get()});
    return item;
}

juce::Component* AllEqsEditLine::item(const juce::String& componentId) const {
    const auto found = items_.find(componentId);
    return found != items_.end() ? found->second.component.get() : nullptr;
}

EqLineButton& AllEqsEditLine::button(const juce::String& id) { return *static_cast<EqLineButton*>(item(id)); }

juce::StringArray AllEqsEditLine::chipNames() const {
    juce::StringArray names;
    for (const auto& id : order_)
        if (auto* chip = dynamic_cast<EqLineChip*>(item(id)))
            names.add(chip->name());
    return names;
}

// Reduce Motion lands at once.
bool AllEqsEditLine::animates() const {
    return shownOnce_ && !prefersReducedMotion() && FadeVisibility::canAnimateIn(this);
}

// Words, tooltips and widths of everything that is true now, left to right. Swap is last and goes to the right edge.
std::vector<AllEqsEditLine::Placed> AllEqsEditLine::contents() {
    std::vector<Placed> wanted;
    if (edited_.isEmpty())
        return wanted;
    const auto put = [&wanted](const juce::String& id, int width) { wanted.push_back({id, width}); };
    const auto compared = model_ != nullptr ? model_->comparedInTickOrder() : std::vector<juce::String>();

    auto& name = button("eqLineName");
    const auto nameText = editedName();
    name.setButtonText(nameText);
    name.setPressable(!listShown_);
    name.setChevron(!listShown_);
    name.setTitle(listShown_ ? "Editing " + nameText : "Editing " + nameText + ", pick the EQ to edit");
    name.setTooltip(listShown_ ? nameText : "Pick the EQ to edit");
    put("eqLineEditing", labelWidth(*item("eqLineEditing")));
    put("eqLineName", name.idealWidth());
    if (model_ == nullptr)
        return wanted;
    if (compared.empty() && listShown_) {
        put("eqLineAlone", labelWidth(*item("eqLineAlone")));
        return wanted;
    }
    put("eqLineVersus", labelWidth(*item("eqLineVersus")));

    for (const auto& strip : compared) {
        if (item(chipId(strip)) == nullptr) {
            auto chip = std::make_unique<EqLineChip>(strip);
            chip->onRemove = [this, strip] {
                if (model_ != nullptr)
                    model_->untick({strip});
            };
            add(chipId(strip), std::move(chip));
        }
        if (const auto* row = model_->track(strip))
            static_cast<EqLineChip*>(item(chipId(strip)))->setChannel(row->name, row->colour);
    }

    const bool narrow = !listShown_ && getWidth() < kNarrowBelow;
    const int cap = listShown_ ? kMostChips : narrow ? 1 : kMostChipsWithoutList;
    auto& pick = button("eqLinePick");
    pick.setButtonText(compared.empty() ? "Pick tracks" : "+ Track");
    pick.setTitle(compared.empty() ? "Pick tracks" : "Add a track to compare with");
    pick.setTooltip("Pick tracks to compare with");
    pick.setIcon(compared.empty() ? EqLineButton::Icon::Compare : EqLineButton::Icon::None);
    pick.setChevron(compared.empty());
    const auto target = swapTarget();

    auto& more = button("eqLineMore");
    int shown = juce::jmin(cap, (int)compared.size());
    for (;; --shown) {
        const int rest = (int)compared.size() - shown;
        juce::StringArray names;
        for (int i = shown; i < (int)compared.size(); ++i)
            if (const auto* row = model_->track(compared[(size_t)i]))
                names.add(row->name);
        more.setButtonText("+" + juce::String(rest));
        more.setTitle(juce::String(rest) + " more compared");
        more.setTooltip(names.joinIntoString(", "));

        auto trial = wanted;
        for (int i = 0; i < shown; ++i)
            trial.push_back({chipId(compared[(size_t)i]),
                             static_cast<EqLineChip*>(item(chipId(compared[(size_t)i])))->idealWidth()});
        if (rest > 0)
            trial.push_back({"eqLineMore", more.idealWidth()});
        if (!listShown_)
            trial.push_back({"eqLinePick", pick.idealWidth()});
        if (target.isNotEmpty())
            trial.push_back({"eqLineSwap", button("eqLineSwap").idealWidth()});
        int total = -kItemGap;
        for (const auto& placed : trial)
            total += placed.width + kItemGap;
        if (total <= getWidth() || shown <= 1) {
            wanted = std::move(trial);
            break;
        }
    }
    if (target.isNotEmpty()) {
        const auto* row = directory_.rowOfEq(target);
        button("eqLineSwap")
            .setTooltip("Edit " + (row != nullptr ? row->fullName() : juce::String()) + " and compare with " +
                        nameText);
    }
    return wanted;
}

void AllEqsEditLine::update(bool animate) {
    if (getWidth() <= 0)
        return;
    lay(contents(), animate);
    shownOnce_ = shownOnce_ || !order_.empty();
}

// The keys leave a control before it starts to fade, for the next cross, the pickers or the name.
void AllEqsEditLine::handFocusOff(const std::vector<Placed>& wanted) {
    const auto stays = [&wanted](const juce::String& id) {
        return std::any_of(wanted.begin(), wanted.end(), [&id](const Placed& p) { return p.id == id; });
    };
    bool leaving = false;
    for (const auto& id : order_)
        if (!stays(id) && item(id)->hasKeyboardFocus(true))
            leaving = true;
    if (!leaving)
        return;
    for (const auto& placed : wanted) {
        juce::Component* next = item(placed.id);
        if (auto* chip = dynamic_cast<EqLineChip*>(next))
            next = &chip->removeButton();
        if (next->getWantsKeyboardFocus() && dynamic_cast<juce::Button*>(next) != nullptr) {
            next->setVisible(true);
            next->grabKeyboardFocus();
            return;
        }
    }
    if (auto* fallback = fallbackFocus ? fallbackFocus() : nullptr)
        fallback->grabKeyboardFocus();
}

// Fixed items shrink from the name and the sentence when the line is too narrow for them.
void AllEqsEditLine::lay(const std::vector<Placed>& wanted, bool animate) {
    handFocusOff(wanted);
    int total = -kItemGap;
    for (const auto& placed : wanted)
        total += placed.width + kItemGap;
    int over = juce::jmax(0, total - getWidth());

    std::vector<juce::String> order;
    int x = 0;
    for (const auto& placed : wanted) {
        auto& item = items_.at(placed.id);
        int width = placed.width;
        if (placed.id == "eqLineAlone" || placed.id == "eqLineName") {
            const int cut = juce::jmin(over, juce::jmax(0, width - 40));
            width -= cut;
            over -= cut;
        }
        const int height = kItemHeight;
        const juce::Point<int> to(placed.id == "eqLineSwap" ? juce::jmax(x, getWidth() - width) : x,
                                  (kHeight - height) / 2);
        const bool moving = animate && item.fade->isShown() && item.resting != to;
        const auto from = slide_.drawnAt(item.key, item.resting.toFloat());
        item.resting = to;
        item.component->setSize(width, height);
        if (moving)
            slide_.retarget(item.key, from, to.toFloat());
        else if (!animate)
            slide_.erase(item.key);
        order.push_back(placed.id);
        x += width + kItemGap;
    }
    order_ = std::move(order);
    placeItems();

    for (auto& [id, item] : items_) {
        const bool want = std::find(order_.begin(), order_.end(), id) != order_.end();
        if (want == item.fade->isShown())
            continue;
        if (animate)
            item.fade->setShown(want);
        else
            item.fade->snapTo(want);
    }
}

void AllEqsEditLine::placeItems() {
    const auto& colors = synth::theme::themeOf(*this).colors;
    for (auto& [id, item] : items_) {
        item.component->setTopLeftPosition(slide_.drawnAt(item.key, item.resting.toFloat()).roundToInt());
        if (auto* label = dynamic_cast<juce::Label*>(item.component.get()))
            label->setColour(juce::Label::textColourId, colors.textMuted);
    }
}

} // namespace synth::ui
