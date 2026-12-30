// ShapeListAdapter.cpp -- the one default that needs a complete MusicalScale: the header is wide, so it only names it.
#include "ShapeListAdapter.h"
#include "Music/MusicalScale.h"

namespace synth::ui {

std::optional<MusicalScale> ShapeListAdapter::getSongKey() const { return std::nullopt; }

} // namespace synth::ui
