// ShapeListAdapter.cpp -- the defaults that need a complete type: the header is wide, so it only names them.
#include "ShapeListAdapter.h"
#include "Modules/Shapes/MorphNoteDots.h"
#include "Music/MusicalScale.h"

namespace synth::ui {

std::optional<MusicalScale> ShapeListAdapter::getSongKey() const { return std::nullopt; }

MorphNoteDots::Dots ShapeListAdapter::noteDots() const { return {}; }

MorphNoteDots::Dots ShapeListAdapter::onlyHeld(MorphNoteDots::Dots dots, std::optional<unsigned> held) {
    for (size_t v = 0; held && v < dots.size(); ++v)
        dots[v].sounding = dots[v].sounding && (*held >> v & 1u) != 0;
    return dots;
}

} // namespace synth::ui
