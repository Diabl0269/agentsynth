#include "ChatFieldDrop.h"
#include "UI/Layout/PointerState.h"
#include "UI/Library/SoundBrowser/SoundDropAdapter.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth {

// Concern: what the request field takes dropped on it -- audio files, a browser sound and an earlier AI card -- and the
// accent outline that says so while one hovers.

namespace {
constexpr const char* kCardPrefix = "aiCard:";
constexpr float kOutlineWidth = 2.0f;
} // namespace

// Hands a sound dragged from the browser to the panel's own file-drop methods (SoundDropAdapter's job), without the
// panel's header having to include it.
class ChatFieldDrop::SoundDragBridge
    : public synth::ui::SoundDropAdapter
    , public juce::FileDragAndDropTarget {
public:
    explicit SoundDragBridge(ChatFieldDrop& owner)
        : owner_(owner) {}
    bool isInterestedInFileDrag(const juce::StringArray& files) override {
        return owner_.isInterestedInFileDrag(files);
    }
    void fileDragEnter(const juce::StringArray& files, int x, int y) override { owner_.fileDragEnter(files, x, y); }
    void fileDragExit(const juce::StringArray& files) override { owner_.fileDragExit(files); }
    void filesDropped(const juce::StringArray& files, int x, int y) override { owner_.filesDropped(files, x, y); }

private:
    ChatFieldDrop& owner_;
};

ChatFieldDrop::ChatFieldDrop(juce::Component& panel)
    : panel_(panel)
    , bridge_(std::make_unique<SoundDragBridge>(*this)) {}

ChatFieldDrop::~ChatFieldDrop() = default;

juce::var ChatFieldDrop::cardDescription(std::int64_t id) { return juce::String(kCardPrefix) + juce::String(id); }

std::int64_t ChatFieldDrop::cardIdOf(const juce::var& description) {
    if (!description.isString() || !description.toString().startsWith(kCardPrefix))
        return 0;
    return description.toString().substring((int)juce::String(kCardPrefix).length()).getLargeIntValue();
}

bool ChatFieldDrop::isAudioFile(const juce::String& path) {
    const auto ext = juce::File(path).getFileExtension().trimCharactersAtStart(".").toLowerCase();
    return ext == "wav" || ext == "aif" || ext == "aiff" || ext == "flac" || ext == "mp3" || ext == "ogg";
}

// A file drag carries no position when it is first asked about, so the pointer says; a drag of the container's own
// (a sound, a card) brings its position.
bool ChatFieldDrop::pointerOverField(const juce::Point<int>* at) const {
    if (!hooks.fieldArea)
        return false;
    return hooks.fieldArea().contains(at != nullptr ? *at : synth::ui::pointerIn(panel_));
}

bool ChatFieldDrop::isInterestedInFileDrag(const juce::StringArray& files) {
    if (std::none_of(files.begin(), files.end(), [](const auto& path) { return isAudioFile(path); }))
        return false;
    return pointerOverField(dragAt_);
}

void ChatFieldDrop::filesDropped(const juce::StringArray& files, int, int) {
    setOver(false);
    juce::StringArray audio;
    for (const auto& path : files)
        if (isAudioFile(path))
            audio.add(path);
    if (audio.isEmpty())
        return;
    lastDrop_ = "files: " + audio.joinIntoString("|");
    if (hooks.filesDropped)
        hooks.filesDropped(audio);
}

bool ChatFieldDrop::isInterestedInDragSource(const SourceDetails& details) {
    if (const auto id = cardIdOf(details.description); id != 0)
        return hooks.takesCard && hooks.takesCard(id) && pointerOverField(&details.localPosition);
    dragAt_ = &details.localPosition;
    const bool takes = bridge_->isInterestedInDragSource(details);
    dragAt_ = nullptr;
    return takes;
}

void ChatFieldDrop::itemDragEnter(const SourceDetails& details) {
    if (cardIdOf(details.description) != 0)
        setOver(true);
    else
        bridge_->itemDragEnter(details); // the file drag enter lights it
}

void ChatFieldDrop::itemDragMove(const SourceDetails& details) {
    if (cardIdOf(details.description) == 0)
        bridge_->itemDragMove(details);
}

void ChatFieldDrop::itemDragExit(const SourceDetails& details) {
    if (cardIdOf(details.description) != 0)
        setOver(false);
    else
        bridge_->itemDragExit(details);
}

void ChatFieldDrop::itemDropped(const SourceDetails& details) {
    setOver(false);
    if (const auto id = cardIdOf(details.description); id != 0) {
        lastDrop_ = "card: " + juce::String(id);
        if (hooks.takesCard && hooks.takesCard(id) && hooks.cardDropped)
            hooks.cardDropped(id);
        return;
    }
    bridge_->itemDropped(details);
}

ChatDropOutline::ChatDropOutline()
    : fade_({this}) {
    setComponentID("aiContextDropOutline");
    setInterceptsMouseClicks(false, false);
    setVisible(false);
    fade_.setFadeOutMs(synth::ui::FadeVisibility::kFadeInMs); // 160 ms both ways
}

void ChatDropOutline::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.accent);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(kOutlineWidth * 0.5f), theme.metrics.pillRadius,
                           kOutlineWidth);
}

} // namespace synth
