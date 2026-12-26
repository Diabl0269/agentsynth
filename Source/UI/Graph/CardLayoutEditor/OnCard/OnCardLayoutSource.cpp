// OnCardLayoutSource.cpp -- the one default that needs a complete type, so the widely included header does not.
#include "OnCardLayoutSource.h"
#include "MacroFaceHeader.h"

namespace synth::ui {

MacroFaceHeader OnCardLayoutSource::header() const { return {}; }

} // namespace synth::ui
