#pragma once

// The Scale panel's "Keys that fit these notes": the keys a clip without one could be in, best first, each a row that
// makes it the clip's key, and "Use for song". Holds no document; the panel relays the picks. Message thread only.

#include "Music/MusicalScale.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

struct FittingKey {
    synth::MusicalScale key;
    int fitting = 0;
    int total = 0;
};

class FittingKeysList final : public juce::Component {
public:
    FittingKeysList();
    ~FittingKeysList() override;

    /** The rows; the same ones again keep the buttons (and the focus on them). */
    void setKeys(std::vector<FittingKey> keys);
    /** The clip's key, marked in the list. */
    void setPicked(const std::optional<synth::MusicalScale>& key);
    int naturalHeight() const;

    std::function<void(const synth::MusicalScale&)> onPick;
    /** The picked key, or the best one while none of the list is picked. */
    std::function<void(const synth::MusicalScale&)> onUseForSong;

    int rowCount() const noexcept { return (int)rows_.size(); }
    juce::Button& rowForTest(int index);
    juce::TextButton& useForSongButton() noexcept { return useForSong_; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class Row;
    int chosenIndex() const;

    std::vector<FittingKey> keys_;
    std::vector<std::unique_ptr<Row>> rows_;
    juce::TextButton useForSong_{"Use for song"};
    std::optional<synth::MusicalScale> picked_;
};

} // namespace synth::ui
