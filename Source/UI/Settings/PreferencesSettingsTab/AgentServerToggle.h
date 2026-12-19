#pragma once

#include "TestMode/TestModeStateSource.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// AgentServerToggle.h: the "MCP server: let AI agents on this computer edit your patch" switch in Settings >
// Preferences > AI (docs/ai/mcp-server.md#turning-it-on). An ordinary switch row; it also tells test mode what the
// server is doing.
namespace synth::ui {

class AgentServerToggle
    : public juce::ToggleButton
    , public synth::testmode::StateSource {
public:
    AgentServerToggle()
        : juce::ToggleButton("MCP server: let AI agents on this computer edit your patch") {
        setComponentID("agentServerToggle");
        setTitle(getButtonText());
    }

    /** What getState reports: {running, port, url, connectCommand, keyDays, keyExpiresMs, portNote}. */
    std::function<void(juce::DynamicObject&)> describeServer;

    void addTestModeState(juce::DynamicObject& into) const override {
        if (describeServer)
            describeServer(into);
    }
};

} // namespace synth::ui
