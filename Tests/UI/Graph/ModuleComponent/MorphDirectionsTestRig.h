#pragma once

// MorphDirectionsTestRig.h -- a Filter or LFO card on its Custom type with 3D on, shared by the Morph 4..6 card tests
// (ModuleComponentMorphDirectionsTests.cpp) and the curve motion test (ModuleComponentLfoCardTests.cpp).

#include "../../../TestWait.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <functional>
#include <gtest/gtest.h>

namespace morph_directions_test {

using synth::ui::MorphMap;

// The card's parts are found through its component tree: including the card section's own header would pull the
// curve editor into this file for nothing.
template <typename T>
T* findChild(juce::Component& parent, const std::function<bool(T&)>& wanted) {
    for (auto* child : parent.getChildren())
        if (auto* typed = dynamic_cast<T*>(child); typed != nullptr && wanted(*typed))
            return typed;
    return nullptr;
}

inline juce::MouseEvent press(juce::Component& c, juce::Point<float> at, int button) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            at,
            juce::ModifierKeys(button),
            juce::MouseInputSource::defaultPressure,
            juce::MouseInputSource::defaultOrientation,
            juce::MouseInputSource::defaultRotation,
            juce::MouseInputSource::defaultTiltX,
            juce::MouseInputSource::defaultTiltY,
            &c,
            &c,
            now,
            at,
            now,
            1,
            false};
}

inline void click(MorphMap& map, juce::Point<float> at) {
    map.mouseDown(press(map, at, juce::ModifierKeys::leftButtonModifier));
    map.mouseUp(press(map, at, juce::ModifierKeys::leftButtonModifier));
}

/** Runs the menu item called `text`; false when the menu has none. */
inline bool runItem(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu, false); it.next();)
        if (it.getItem().text == text && it.getItem().action) {
            it.getItem().action();
            return true;
        }
    return false;
}

/** Every dot on its own spot, away from the ring, so a click on a dot picks that dot. */
template <typename Shapes>
void spread(Shapes& shapes) {
    for (size_t i = 0; i < shapes.size(); ++i) {
        shapes[i].name = "Shape " + juce::String((int)i + 1);
        shapes[i].position = {0.1f + 0.2f * (float)(i % 4), i < 4 ? 0.15f : 0.85f};
    }
}

struct DirectionRig {
    AudioEngine engine;
    juce::AudioProcessor* module = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;

    explicit DirectionRig(int shapeCount, bool lfo = true) {
        if (lfo) {
            auto* m = new LFOModule();
            auto shapes = m->getCustomShapes();
            while ((int)shapes.shapes.size() < shapeCount)
                shapes.shapes.push_back(shapes.shapes.front());
            shapes.shapes.resize((size_t)shapeCount);
            spread(shapes.shapes);
            m->setCustomShapes(shapes);
            module = m;
        } else {
            auto* m = new FilterModule();
            auto shapes = synth::CustomFilterShapes::defaultShapes();
            while ((int)shapes.shapes.size() < shapeCount)
                shapes.shapes.push_back(shapes.shapes.front());
            spread(shapes.shapes);
            m->setCustomShapes(shapes);
            module = m;
        }
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, lfo ? "shape" : "filterType")) =
            lfo ? LFOModule::kCustomShapeIndex : FilterModule::kCustomTypeIndex;
        *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(module, "morph3d")) = true;
        card = std::make_unique<ModuleComponent>(module, node->nodeID, editor, &undo);
    }

    MorphMap& map() {
        return *findChild<MorphMap>(*card, [](MorphMap&) { return true; });
    }
    juce::Button* addButton() {
        return findChild<juce::Button>(*card, [](juce::Button& b) { return b.getButtonText() == "+"; });
    }
    bool on(const juce::String& id) { return findParameterByID(module, id)->getValue() > 0.5f; }
    juce::Slider* knob(const juce::String& name) {
        for (auto* child : card->getChildren())
            if (auto* s = dynamic_cast<juce::Slider*>(child))
                if (s->getComponentID() == name)
                    return s;
        return nullptr;
    }
    bool knobShown(const juce::String& name) {
        auto* s = knob(name);
        return s != nullptr && s->isVisible();
    }
    // A press is a posted message, and the card shows or hides its knobs in one that the press posts.
    void settle() {
        EXPECT_TRUE(synth::test::flushMessageQueue());
        EXPECT_TRUE(synth::test::flushMessageQueue());
        card->timerCallback();
    }
    void pressAdd() {
        addButton()->triggerClick();
        settle();
    }
    juce::Component* stop(const juce::String& id) {
        for (auto* child : map().getChildren())
            if (child->getComponentID() == id)
                return child;
        return nullptr;
    }
};

} // namespace morph_directions_test
