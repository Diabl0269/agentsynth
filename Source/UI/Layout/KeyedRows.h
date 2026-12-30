// KeyedRows.h -- rows that live by key in a scrolling list, so a change of the data updates them in place: a row that
// moved glides, one that came fades in and one that went fades out (docs/layout/animation.md#motion-rules).
#pragma once

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include <algorithm>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <vector>

namespace synth::ui {

/** To fill it: begin(), put() for each row top to bottom, dropTheRest(), then size it. */
class KeyedRows : public juce::Component {
public:
    /** Told about a row that is on its way out, before it fades. */
    std::function<void(juce::Component&)> onLeaving;

    void begin() { order_.clear(); }

    /** Puts the row at `y`, made by `make` when it is new. */
    template <typename Make>
    juce::Component& put(const juce::String& key, int y, int height, bool animate, Make&& make) {
        auto& slot = items_[key];
        const bool isNew = slot == nullptr;
        if (isNew) {
            slot = std::make_unique<Item>(*this, make());
            slot->fade.setFadeOutMs(FadeVisibility::kFadeInMs);
            slot->glide.onDirty = [this, item = slot.get()](juce::Rectangle<int>) { settle(*item); };
            addChildComponent(*slot->component);
        }
        auto& item = *slot;
        item.component->setSize(getWidth(), height);
        if (!isNew && animate && item.y != y)
            item.glide.retarget(0, item.glide.drawnAt(0, {0.0f, (float)item.y}), {0.0f, (float)y});
        item.y = y;
        settle(item);
        if (animate)
            item.fade.setShown(true);
        else
            item.fade.snapTo(true);
        order_.push_back(key);
        return *item.component;
    }

    /** Fades out what was not put since begin(); a focused row hands its focus to the nearest one left. */
    void dropTheRest() {
        std::erase_if(leaving_, [](const auto& item) { return !item->fade.isFading(); });
        for (auto it = items_.begin(); it != items_.end();) {
            if (std::find(order_.begin(), order_.end(), it->first) != order_.end()) {
                ++it;
                continue;
            }
            auto item = std::move(it->second);
            it = items_.erase(it);
            if (item->component->hasKeyboardFocus(false))
                focusNear(item->y);
            item->component->setWantsKeyboardFocus(false);
            if (onLeaving)
                onLeaving(*item->component);
            item->fade.setShown(false);
            leaving_.push_back(std::move(item));
        }
    }

    /** The listed keys, top to bottom. */
    const std::vector<juce::String>& order() const noexcept { return order_; }

    /** The listed row of `key` when it is a T, else null. */
    template <typename T>
    T* row(const juce::String& key) const {
        const auto at = items_.find(key);
        return at == items_.end() ? nullptr : dynamic_cast<T*>(at->second->component.get());
    }

    void resized() override {
        for (const auto& [key, item] : items_)
            item->component->setSize(getWidth(), item->component->getHeight());
    }

private:
    struct Item {
        Item(KeyedRows& rows, std::unique_ptr<juce::Component> made)
            : component(std::move(made))
            , fade({component.get()})
            , glide(rows) {}
        std::unique_ptr<juce::Component> component;
        FadeVisibility fade;
        KeyedPointTween glide;
        int y = 0;
    };

    void settle(Item& item) {
        item.component->setTopLeftPosition(0, juce::roundToInt(item.glide.drawnAt(0, {0.0f, (float)item.y}).y));
    }

    void focusNear(int y) {
        juce::Component* nearest = nullptr;
        for (const auto& key : order_)
            if (auto* candidate = items_.at(key)->component.get(); candidate->getWantsKeyboardFocus())
                if (nearest == nullptr || std::abs(candidate->getY() - y) < std::abs(nearest->getY() - y))
                    nearest = candidate;
        if (nearest != nullptr)
            nearest->grabKeyboardFocus();
    }

    std::map<juce::String, std::unique_ptr<Item>> items_;
    std::vector<std::unique_ptr<Item>> leaving_;
    std::vector<juce::String> order_;
};

} // namespace synth::ui
