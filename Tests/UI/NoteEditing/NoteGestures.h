#pragma once

// NoteGestures.h -- the rows of the "every note-editing gesture sounds its note" guard (HearNotesTests.cpp).
#include <functional>
#include <vector>

namespace note_gestures {

/** Note-ons and note-offs an editor asked for while one gesture ran. */
struct Heard {
    int ons = 0;
    int offs = 0;
};

struct Gesture {
    const char* name;
    std::function<Heard(bool hear)> run;
};

/** The step grid's rows; they live in StepGrid/StepGridToolsTests.cpp, beside the card fixture they need. */
std::vector<Gesture> stepGridGestures();

} // namespace note_gestures
