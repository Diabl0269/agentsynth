// SnapshotIdValues.h -- normalised values by parameter id: what a snapshot holds of a hosted plugin's parameters.
#pragma once

#include <juce_core/juce_core.h>
#include <map>
#include <memory>

namespace synth {

/** Copying one is free, however many values it has: the copies share them until one is changed. */
class SnapshotIdValues {
public:
    using Map = std::map<juce::String, float>;

    const Map& all() const noexcept {
        static const Map none;
        return map_ != nullptr ? *map_ : none;
    }
    const float* find(const juce::String& id) const {
        const auto found = all().find(id);
        return found != all().end() ? &found->second : nullptr;
    }
    void set(const juce::String& id, float value) {
        if (const auto* now = find(id); now == nullptr || *now != value)
            own()[id] = value;
    }
    void erase(const juce::String& id) {
        if (find(id) != nullptr)
            own().erase(id);
    }
    bool operator==(const SnapshotIdValues& o) const { return map_ == o.map_ || all() == o.all(); }

private:
    Map& own() {
        if (map_ == nullptr || map_.use_count() > 1)
            map_ = std::make_shared<Map>(all());
        return *map_;
    }

    std::shared_ptr<Map> map_;
};

} // namespace synth
