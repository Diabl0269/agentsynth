#pragma once

#include "SelectionContext.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

/**
 * The dim line at the top of a sent message naming the selection that went with it ("Filter, Reverb · Bars 9-16"),
 * under the reply quote line when there is one. Takes no clicks; its title reads the whole line.
 */
class SelectionSentLine : public juce::Component {
public:
    explicit SelectionSentLine(const selectionctx::Snapshot& sent);
    const juce::String& text() const noexcept { return text_; }
    void paint(juce::Graphics& g) override;

private:
    juce::String text_;
};

} // namespace synth
