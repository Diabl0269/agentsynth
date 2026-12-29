#pragma once

// SnapshotsCardTestHooks.h -- lets a headless test take the list a cable dropped on the Snapshots button opens.
#include <functional>
#include <memory>

namespace synth::ui {
class ModMatrixPicker;
}

namespace synth::ui::test_hooks {

/** While set, receives the picker instead of a window opening. Message thread only. */
std::function<void(std::unique_ptr<ModMatrixPicker>)>& snapTargetPickerHookForTest();

} // namespace synth::ui::test_hooks
