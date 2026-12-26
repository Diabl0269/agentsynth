#pragma once

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/EditTool.h"

namespace synth::ui {

/** The icon a tool's cursor is rendered from: the same one the tool strip's button paints. */
inline synth::theme::Icon iconForTool(EditTool tool) noexcept {
    using synth::theme::Icon;
    switch (tool) {
    case EditTool::Select:
        return Icon::ToolSelect;
    case EditTool::Range:
        return Icon::ToolRange;
    case EditTool::Split:
        return Icon::ToolSplit;
    case EditTool::Glue:
        return Icon::ToolGlue;
    case EditTool::Erase:
        return Icon::ToolErase;
    case EditTool::Mute:
        return Icon::ToolMute;
    case EditTool::Draw:
        return Icon::ToolDraw;
    }
    return Icon::ToolSelect;
}

} // namespace synth::ui
