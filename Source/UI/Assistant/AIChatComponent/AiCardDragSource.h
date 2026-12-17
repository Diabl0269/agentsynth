#pragma once

#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

/**
 * Makes an AI card (an edit plan or a song) draggable onto the request field, which then replies on top of it. A press
 * on the card itself (not on a button or text inside it) that moves more than a few pixels with the left button starts
 * a drag of description "aiCard:<message id>" through the window's DragAndDropContainer; dropped anywhere but the
 * field it does nothing.
 */
class AiCardDragSource : public juce::MouseListener {
public:
    static constexpr int kStartDistancePx = 6;
    AiCardDragSource(juce::Component& card, std::int64_t messageId, juce::String title);
    ~AiCardDragSource() override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override { pressed_ = false; }

    /** What starts the drag; unset, the window's DragAndDropContainer does (a test records the description instead). */
    std::function<void(const juce::var& description, const juce::ScaledImage& image)> start;

private:
    juce::Component& card_;
    std::int64_t id_;
    juce::String title_;
    bool pressed_ = false;
};

} // namespace synth
