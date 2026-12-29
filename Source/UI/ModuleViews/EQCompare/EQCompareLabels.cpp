#include "EQCompareLabels.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace synth::ui {

namespace {
constexpr float kFirstRow = 0.8f;    // of the plot's height: clear of the curve, over the spectra's feet
constexpr float kHighestRow = 0.35f; // no label climbs above this
constexpr float kRowGap = 4.0f;
constexpr float kSideGap = 4.0f;
constexpr float kSameClashOctaves = 0.5f;
constexpr float kFollowOctaves = 1.0f / 3.0f; // a clash that wanders less keeps its label where it is
constexpr float kOnePlaceOctaves = 0.25f;     // closer than this, two labels would say the same thing
constexpr float kTakeOverRatio = 1.5f;

bool isPinned(const CompareLabelRoom& room, std::int64_t key) {
    return std::find(room.pinned.begin(), room.pinned.end(), key) != room.pinned.end();
}

float octavesBetween(float a, float b) { return std::abs(std::log2(std::max(a, 1.0f) / std::max(b, 1.0f))); }

bool inRange(float hz, float low, float high) { return hz >= low && hz <= high; }

bool shareAMember(const CompareLabel& label, const CompareClashGroup& group) {
    return std::any_of(label.members.begin(), label.members.end(), [&group](const CompareLabel::Member& member) {
        return std::find(group.ids.begin(), group.ids.end(), member.id) != group.ids.end();
    });
}

// The label that already stands for `group`: one of its channels, near the same frequency. The nearest wins.
CompareLabel* labelFor(CompareLabels& state, const CompareClashGroup& group, const std::vector<std::int64_t>& taken) {
    CompareLabel* best = nullptr;
    float bestDistance = kSameClashOctaves;
    for (auto& label : state.labels) {
        if (std::find(taken.begin(), taken.end(), label.key) != taken.end())
            continue;
        const bool overlaps = inRange(label.frequencyHz, group.lowHz, group.highHz);
        if (!overlaps && !shareAMember(label, group))
            continue;
        const float distance = overlaps ? 0.0f : octavesBetween(label.frequencyHz, group.frequencyHz);
        if (distance < bestDistance || (best == nullptr && distance <= bestDistance)) {
            best = &label;
            bestDistance = distance;
        }
    }
    return best;
}

void join(CompareLabel& label, const std::vector<juce::String>& ids) {
    for (const auto& id : ids) {
        const auto found = std::find_if(label.members.begin(), label.members.end(),
                                        [&id](const CompareLabel::Member& member) { return member.id == id; });
        if (found != label.members.end())
            found->quietMs = 0.0;
        else
            label.members.push_back({id, 0.0});
    }
}

void feed(CompareLabel& label, const CompareClashGroup& group, bool pinned) {
    join(label, group.ids);
    label.strength = group.strength;
    if (pinned)
        return; // its text and range stay as they are being read
    label.lowHz = group.lowHz;
    label.highHz = group.highHz;
    if (octavesBetween(label.frequencyHz, group.frequencyHz) > kFollowOctaves ||
        !inRange(label.frequencyHz, group.lowHz, group.highHz)) // it never names a place outside the red it is about
        label.frequencyHz = group.frequencyHz;
}

bool isLive(const CompareLabel& label) {
    return std::any_of(label.members.begin(), label.members.end(),
                       [](const CompareLabel::Member& member) { return member.quietMs <= 0.0; });
}

void age(CompareLabels& state, const CompareLabelRoom& room, double dtMs) {
    for (auto& label : state.labels) {
        label.ageMs += dtMs;
        const bool pinned = isPinned(room, label.key);
        for (auto& member : label.members)
            member.quietMs += dtMs;
        std::erase_if(label.members, [&room, pinned](const CompareLabel::Member& member) {
            return (room.isCompared && !room.isCompared(member.id)) ||
                   (!pinned && (room.silent || member.quietMs > kCompareLabelHoldMs));
        });
    }
    std::erase_if(state.labels, [](const CompareLabel& label) { return label.members.empty(); });
}

// Two clashes that drifted to one place keep one label: the one being read, else one still clashing, else the older.
void mergeNeighbours(CompareLabels& state, const CompareLabelRoom& room) {
    const auto rank = [&room](const CompareLabel& label) {
        return isPinned(room, label.key) ? 0 : isLive(label) ? 1 : 2;
    };
    for (size_t i = 0; i < state.labels.size(); ++i)
        for (size_t k = i + 1; k < state.labels.size();) {
            auto &first = state.labels[i], &second = state.labels[k];
            if (octavesBetween(first.frequencyHz, second.frequencyHz) >= kOnePlaceOctaves) {
                ++k;
                continue;
            }
            if (rank(second) < rank(first))
                std::swap(first, second);
            for (const auto& member : second.members)
                if (member.quietMs <= 0.0)
                    join(first, {member.id});
            state.labels.erase(state.labels.begin() + (std::ptrdiff_t)k);
        }
}

bool fits(juce::Rectangle<float> box, const CompareLabelRoom& room, const std::vector<juce::Rectangle<float>>& placed) {
    if (!room.plot.contains(box))
        return false;
    const auto touches = [&box](const juce::Rectangle<float>& other) {
        return other.intersects(box.expanded(kSideGap, 1.0f));
    };
    return std::none_of(room.obstacles.begin(), room.obstacles.end(), touches) &&
           std::none_of(placed.begin(), placed.end(), touches);
}

std::optional<juce::Rectangle<float>> place(const CompareLabel& label, const CompareLabelRoom& room,
                                            const std::vector<juce::Rectangle<float>>& placed) {
    const float width = room.widthOf(label);
    if (width > room.plot.getWidth())
        return std::nullopt;
    const float x =
        juce::jlimit(room.plot.getX(), room.plot.getRight() - width, room.xForHz(label.frequencyHz) - width * 0.5f);
    const auto at = [&](float y) { return juce::Rectangle<float>(x, y, width, room.height); };
    const float first = room.plot.getY() + room.plot.getHeight() * kFirstRow;
    const float highest = room.plot.getY() + room.plot.getHeight() * kHighestRow;
    // The row it has, when it still fits: a label does not drop back down when the row below clears.
    if (!label.box.isEmpty() && fits(at(label.box.getY()), room, placed))
        return at(label.box.getY());
    for (float y = std::min(first, room.plot.getBottom() - room.height); y >= highest; y -= room.height + kRowGap)
        if (fits(at(y), room, placed))
            return at(y);
    return std::nullopt;
}

// Frees one slot for `group` from a label that has had its time and is clearly weaker.
bool takeOver(CompareLabels& state, const CompareClashGroup& group, const CompareLabelRoom& room) {
    auto weakest = state.labels.end();
    for (auto it = state.labels.begin(); it != state.labels.end(); ++it)
        if (!isPinned(room, it->key) && it->ageMs >= kCompareLabelHoldMs &&
            (weakest == state.labels.end() || it->strength < weakest->strength))
            weakest = it;
    if (weakest == state.labels.end() || group.strength < weakest->strength * kTakeOverRatio)
        return false;
    state.labels.erase(weakest);
    return true;
}
} // namespace

std::vector<juce::String> CompareLabel::ids() const {
    std::vector<juce::String> result;
    for (const auto& member : members)
        result.push_back(member.id);
    return result;
}

int maxCompareLabels(float plotWidth) noexcept { return plotWidth < 700.0f ? 3 : 5; }

std::vector<CompareClashGroup> groupCompareClashes(std::vector<CompareClash> clashes) {
    std::stable_sort(clashes.begin(), clashes.end(),
                     [](const CompareClash& a, const CompareClash& b) { return a.strength > b.strength; });
    std::vector<CompareClashGroup> groups;
    for (const auto& clash : clashes) {
        const auto home = std::find_if(groups.begin(), groups.end(), [&clash](const CompareClashGroup& group) {
            return inRange(clash.frequencyHz, group.lowHz, group.highHz);
        });
        if (home == groups.end()) {
            groups.push_back({{clash.id}, clash.frequencyHz, clash.lowHz, clash.highHz, clash.strength});
            continue;
        }
        // The range stays the strongest's own: grown by each clash that joins, a chain would swallow the plot.
        if (std::find(home->ids.begin(), home->ids.end(), clash.id) == home->ids.end())
            home->ids.push_back(clash.id);
    }
    return groups;
}

CompareLabels stepCompareLabels(CompareLabels state, const std::vector<CompareClashGroup>& clashes,
                                const CompareLabelRoom& room, double dtMs) {
    age(state, room, dtMs);

    std::vector<std::int64_t> taken;
    std::vector<const CompareClashGroup*> unnamed;
    for (const auto& group : clashes) {
        if (auto* label = labelFor(state, group, taken)) {
            taken.push_back(label->key);
            feed(*label, group, isPinned(room, label->key));
        } else {
            unnamed.push_back(&group);
        }
    }

    const auto slots = (size_t)maxCompareLabels(room.plot.getWidth());
    for (const auto* group : unnamed) {
        const auto near = std::find_if(state.labels.begin(), state.labels.end(), [group](const CompareLabel& label) {
            return octavesBetween(label.frequencyHz, group->frequencyHz) < kOnePlaceOctaves;
        });
        if (near != state.labels.end()) {
            join(*near, group->ids);
            continue;
        }
        if (state.labels.size() >= slots && !takeOver(state, *group, room))
            break; // strongest first: the rest are weaker still
        CompareLabel label;
        label.key = state.nextKey++;
        label.frequencyHz = group->frequencyHz;
        feed(label, *group, false);
        state.labels.push_back(std::move(label));
    }
    mergeNeighbours(state, room);

    // The one being read keeps its place first, then the live ones, then the ones on their hold; the oldest first.
    std::vector<size_t> order(state.labels.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    const auto rank = [&](size_t i) {
        const auto& label = state.labels[i];
        return isPinned(room, label.key) ? 0 : isLive(label) ? 1 : 2;
    };
    std::stable_sort(order.begin(), order.end(), [&rank](size_t a, size_t b) { return rank(a) < rank(b); });

    std::vector<juce::Rectangle<float>> placed;
    for (const auto i : order) {
        auto& label = state.labels[i];
        const auto box = placed.size() < slots ? place(label, room, placed) : std::nullopt;
        label.box = box.value_or(juce::Rectangle<float>());
        if (box)
            placed.push_back(*box);
    }
    std::erase_if(state.labels, [](const CompareLabel& label) { return label.box.isEmpty(); });
    return state;
}

} // namespace synth::ui
