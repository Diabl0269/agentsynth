#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::testmode {

/** Another way to answer test-mode getState, for a component whose own header must stay free of
 *  TestModeStateSource.h (that header reaches hundreds of .cpp files when a widely included class inherits it).
 *  Include this header in the .cpp only and call `setStateProvider(*this, fill)` in the constructor: `fill` adds the
 *  same fields addTestModeState would, under the component's own id. Message thread only; `fill` must not change
 *  anything. Defined in TestModeComponents.cpp. */
void setStateProvider(juce::Component& component, std::function<void(juce::DynamicObject&)> fill);

/** Adds what `component`'s provider reports (nothing when it has none). Used by getState. */
void addProvidedState(const juce::Component& component, juce::DynamicObject& into);

} // namespace synth::testmode
