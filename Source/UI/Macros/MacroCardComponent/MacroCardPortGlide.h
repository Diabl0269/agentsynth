#pragma once

// MacroCardPortGlide.h -- a folded macro card's port rows gliding when a port's shape changes: one stereo jack splits
// into Left and Right rows (or joins back), the rows below slide, the card grows or shrinks with them and the cables
// follow every frame. docs/macros/ports.md#switching-a-stereo-port-between-one-jack-and-two.

#include "MacroSet.h"
#include "UI/Layout/UIAnimation.h"
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth::ui {

/** One port row of a folded card, as the layout puts it. */
struct MacroPortRow {
    juce::String nodeUuid;
    uint32_t nodeUid = 0;
    bool isInput = false;
    synth::MacroPortKind kind = synth::MacroPortKind::AudioCV;
    int order = 0;
    int visibleJack = -1; // -1 = the whole port; 0/1 = its Left/Right row
    juce::String name;
    juce::Point<int> jackPos;
    juce::Rectangle<int> labelArea;
    int row = 0;
    std::optional<juce::Colour> colour;
};

class MacroCardPortGlide {
public:
    static constexpr double kMs = 160.0;

    explicit MacroCardPortGlide(juce::Component& card);

    /** Called after every frame, once the card has its height for that frame. */
    std::function<void()> onFrame;

    /** Takes the rows of this pass. Starts the glide when a port was replaced by one of another shape (same side, kind
     *  and order), starting from where things are drawn now; any other change of rows ends a running glide. `animate`
     *  false (card hidden or new) only takes the rows. */
    void update(const std::vector<MacroPortRow>& rows, int cardHeight, bool animate);

    /** The new node uuids of the ports the last update() replaced (they are the old ports, not new ones). */
    bool replaced(const juce::String& newUuid) const;
    bool replacedAway(const juce::String& oldUuid) const;

    bool isLive() const noexcept { return live_; }
    /** The card's height now: the laid-out one at rest. */
    int height() const;
    /** Where row (`uuid`, `visibleJack`) is drawn now, card-local. */
    juce::Point<float> jack(const juce::String& uuid, int visibleJack, juce::Point<int> laidOut) const;
    /** Where the cable end on `nodeUid`'s raw channel is drawn now, or nullopt when it is not gliding. */
    std::optional<juce::Point<float>> cableEnd(uint32_t nodeUid, int rawChannel) const;
    /** True while the glide still draws `nodeUid`'s right leg on its way into the joined jack. */
    bool carriesRightLeg(uint32_t nodeUid, int rawChannel) const;
    /** True for an old or new node of a gliding port. */
    bool owns(uint32_t nodeUid) const;
    /** The node that stands for `nodeUid` after the change. */
    uint32_t newNodeFor(uint32_t nodeUid) const;
    /** 0..1 opacity of a row's dot: below 1 only during a Reduce Motion fade of a row the change moved. */
    float dotAlpha(const juce::String& uuid, int visibleJack) const;
    /** 0..1 opacity of a row's name: a name the change made fades in. */
    float nameAlpha(const juce::String& uuid, int visibleJack) const;

    /** A row the change took away or renamed, drawn fading out: the Right of a join slides into the joined jack. */
    struct Ghost {
        MacroPortRow row;
        juce::Point<float> at;
        float alpha = 0.0f;
        bool dot = false;
    };
    std::vector<Ghost> ghosts() const;

    void stepForTest(double ms) { fade_.stepForTest(ms); }

private:
    struct Port {
        juce::String oldUuid, newUuid;
        uint32_t oldUid = 0, newUid = 0;
    };
    struct Row {
        MacroPortRow to;
        juce::Point<float> from;
        std::optional<juce::String> fromName; // nullopt: the change made this row
        bool changed = false;
    };
    struct Leaving {
        MacroPortRow was;
        std::optional<juce::Point<float>> into; // where its jack goes; nullopt for a name only
        juce::Point<float> from;
    };

    float progress() const noexcept { return fade_.alpha(); }
    juce::Point<float> position(juce::Point<float> from, juce::Point<float> to) const;
    const Row* find(const juce::String& uuid, int visibleJack) const;
    std::vector<MacroPortRow> drawnRows() const;
    void arm(const std::vector<MacroPortRow>& before);

    std::vector<MacroPortRow> rows_; // as laid out by the last pass
    int toHeight_ = 0, fromHeight_ = 0;
    std::vector<Port> ports_;
    std::vector<Row> moves_;
    std::vector<Leaving> leaving_;
    bool live_ = false;
    bool reduced_ = false;
    ShownFade fade_;
};

} // namespace synth::ui
