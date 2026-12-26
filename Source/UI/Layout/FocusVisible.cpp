#include "UI/Layout/FocusVisible.h"

#include <algorithm>
#include <juce_gui_basics/juce_gui_basics.h>
#include <utility>
#include <vector>

// Concern: which of the mouse and the keyboard was used last, the one answer every focus ring reads.

namespace synth::ui {

namespace {

bool& marksShown() {
    static bool shown = true;
    return shown;
}

// Focus rarely changes when the answer does (a key after a click acts on the same control), so nothing else repaints.
// A ring may be painted by any parent of the component that holds the keys (a strip's by the mixer), hence the chain.
void setMarksShown(bool shown) {
    if (std::exchange(marksShown(), shown) == shown)
        return;
    for (auto* c = juce::Component::getCurrentlyFocusedComponent(); c != nullptr; c = c->getParentComponent())
        c->repaint();
}

// JUCE has a global mouse listener but no global key listener, so this one listens for keys on whatever holds focus
// and on its window (keys go to the window while nothing holds focus). A key reaches the listeners of a component
// before the component itself and before its parents, so a key the control consumes is still heard.
// The press is heard after the pressed component has taken focus and handled it: painting reads the answer later.
class FocusVisibleWatcher
    : public juce::DeletedAtShutdown
    , private juce::MouseListener
    , private juce::KeyListener
    , private juce::FocusChangeListener {
public:
    static inline FocusVisibleWatcher* current = nullptr;

    FocusVisibleWatcher() {
        current = this;
        auto& desktop = juce::Desktop::getInstance();
        desktop.addGlobalMouseListener(this);
        desktop.addFocusChangeListener(this);
        globalFocusChanged(juce::Component::getCurrentlyFocusedComponent());
    }

    ~FocusVisibleWatcher() override {
        auto& desktop = juce::Desktop::getInstance();
        desktop.removeGlobalMouseListener(this);
        desktop.removeFocusChangeListener(this);
        for (auto& component : attached_)
            if (component != nullptr)
                component->removeKeyListener(this);
        marksShown() = true;
        current = nullptr;
    }

private:
    void mouseDown(const juce::MouseEvent&) override { setMarksShown(false); }

    // A modifier held on its own is not a key press, so Cmd-click and Shift-drag stay mouse work.
    bool keyPressed(const juce::KeyPress&, juce::Component*) override {
        setMarksShown(true);
        return false;
    }

    void globalFocusChanged(juce::Component* focused) override {
        attached_.erase(std::remove_if(attached_.begin(), attached_.end(), [](const auto& c) { return c == nullptr; }),
                        attached_.end());
        if (focused == nullptr)
            return; // the window that had focus keeps its listener
        for (auto* c : {focused, focused->getTopLevelComponent()}) {
            // Added again when already there: the newest listener is asked first, ahead of one that consumes the key.
            c->removeKeyListener(this);
            c->addKeyListener(this);
            if (std::find(attached_.begin(), attached_.end(), c) == attached_.end())
                attached_.emplace_back(c);
        }
    }

    std::vector<juce::Component::SafePointer<juce::Component>> attached_;
};

} // namespace

bool focusMarksShown() { return marksShown(); }

bool focusMarksShownOn(const juce::Component* holder) {
    return marksShown() || dynamic_cast<const juce::TextEditor*>(holder) != nullptr ||
           dynamic_cast<const juce::ComboBox*>(holder) != nullptr;
}

void installFocusVisible() {
    if (FocusVisibleWatcher::current == nullptr)
        new FocusVisibleWatcher(); // owned by DeletedAtShutdown
}

void resetFocusVisibleForTest() { setMarksShown(true); }

} // namespace synth::ui
