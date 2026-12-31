// ShapeListAdapter.cpp -- the defaults that need a complete type: the header is wide, so it only names them.
#include "ShapeListAdapter.h"
#include "Modules/Shapes/MorphNoteDots.h"
#include "Music/MusicalScale.h"

namespace synth::ui {

std::optional<MusicalScale> ShapeListAdapter::getSongKey() const { return std::nullopt; }

MorphNoteDots::Dots ShapeListAdapter::noteDots() const { return {}; }

} // namespace synth::ui
