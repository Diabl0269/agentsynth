// ClipRowShift.h -- where a track's row stood before the last change, read against the layout after it: a clip's glide
// starts there. An old row NUMBER cannot say it: a row that came or went renumbers every row below, and a folder's row
// is not as tall as a track's. docs/layout/undo-glide.md ("Points, dots and clips").
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineRowLayout.h"
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace synth::ui {

class ClipRowShift {
public:
    /** `before` is the track order at the last sync, `now` the document's rows and `layout` how they lie. */
    ClipRowShift(const std::vector<synth::TrackId>& before, const std::vector<synth::Track>& now,
                 const TimelineRowLayout& layout) {
        for (int row = 0; row < (int)now.size(); ++row)
            rows_[now[(size_t)row].id.value] = {row, 0};
        cameOrWent_ = before.size() != now.size();
        for (const auto id : before)
            cameOrWent_ = cameOrWent_ || !rowOf(id);
        if (cameOrWent_)
            return; // the row list's own motion carries the rows with their clips: nothing glides inside them
        int top = 0;
        for (const auto id : before) {
            auto& row = rows_[id.value];
            row.offset = top - layout.trackTop(row.index);
            moved_ = moved_ || row.offset != 0;
            top += layout.trackSpan(row.index).getLength();
        }
    }

    /** The row `track` is in now; nothing when it is gone. */
    std::optional<int> rowOf(synth::TrackId track) const {
        const auto it = rows_.find(track.value);
        return it != rows_.end() ? std::optional<int>(it->second.index) : std::nullopt;
    }
    /** How far below its place now the row stood, px (negative: above). 0 when rows came or went. */
    int offsetOf(synth::TrackId track) const {
        const auto it = rows_.find(track.value);
        return it != rows_.end() ? it->second.offset : 0;
    }
    bool rowsCameOrWent() const noexcept { return cameOrWent_; }
    /** The same rows in another order. */
    bool rowsMoved() const noexcept { return moved_; }

private:
    struct Row {
        int index = 0;
        int offset = 0;
    };
    std::map<std::int64_t, Row> rows_;
    bool cameOrWent_ = false;
    bool moved_ = false;
};

} // namespace synth::ui
