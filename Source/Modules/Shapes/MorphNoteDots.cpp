#include "MorphNoteDots.h"

#include "MorphVoiceCursors.h"
#include <tuple>

namespace synth {

static_assert(MorphNoteDots::kVoices == MorphVoiceCursors::kMaxVoices);
static_assert(std::tuple_size_v<decltype(MorphNoteDot::position)> == (size_t)morph::kMaxMapValues);

void MorphNoteDots::store(int voice, const MorphVoiceCursors& cursors, bool sounding) noexcept {
    auto& v = voices_[(size_t)voice];
    const auto& extra = cursors.getExtra(voice);
    const float position[] = {
        cursors.getX(voice), cursors.getY(voice), cursors.getZ(voice), extra[0], extra[1], extra[2]};
    for (size_t a = 0; a < v.position.size(); ++a)
        v.position[a].store(position[a], std::memory_order_relaxed);
    v.shape.store(cursors.getShape(voice), std::memory_order_relaxed);
    v.note.store(cursors.getNote(voice), std::memory_order_relaxed);
    v.sounding.store(sounding && cursors.isEngaged(voice), std::memory_order_relaxed);
}

void MorphNoteDots::clear() noexcept {
    for (auto& v : voices_)
        v.sounding.store(false, std::memory_order_relaxed);
}

MorphNoteDots::Dots MorphNoteDots::read() const noexcept {
    Dots out;
    for (size_t i = 0; i < voices_.size(); ++i) {
        const auto& v = voices_[i];
        for (size_t a = 0; a < v.position.size(); ++a)
            out[i].position[a] = v.position[a].load(std::memory_order_relaxed);
        out[i].shape = v.shape.load(std::memory_order_relaxed);
        out[i].note = v.note.load(std::memory_order_relaxed);
        out[i].sounding = v.sounding.load(std::memory_order_relaxed);
    }
    return out;
}

} // namespace synth
