#pragma once

// LanePickerCapture.h -- captures the change-parameter picker a lane header opens. Apart from
// AutomationLanesMenuFixture.h so that the lane tests that open no picker do not rebuild with it.
// Header-only; not registered in Tests/CMakeLists.txt.

#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Timeline/AutomationLanes/AddAutomation/AddAutomationPicker.h"
#include <memory>
#include <utility>

namespace lane_menu_test {

// Keeps the picker a lane header would have launched; always cleared on exit.
struct PickerCapture {
    std::unique_ptr<synth::ui::ModMatrixPicker> picker;
    PickerCapture() {
        synth::ui::test_hooks::laneParameterPickerHookForTest() = [this](auto p) { picker = std::move(p); };
    }
    ~PickerCapture() { synth::ui::test_hooks::laneParameterPickerHookForTest() = nullptr; }
};

} // namespace lane_menu_test
