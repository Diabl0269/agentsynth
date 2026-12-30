#include "SoundPreview.h"
#include "UI/Layout/ClipLoopPreview.h"

namespace synth::ui {

SoundPreview::SoundPreview(ClipLoopHooks& hooks, ClipLoopPreview& loop, std::function<bool()> isSongPlaying)
    : hooks_(hooks)
    , loop_(loop)
    , isSongPlaying_(std::move(isSongPlaying)) {}

SoundPreview::~SoundPreview() { stopTimer(); }

// The change is published before the loop starts, so the loop's first note is already the changed one.
void SoundPreview::begin(Edit edit, bool on) {
    end();
    open_ = true;
    on_ = on;
    edit_ = std::move(edit);
    if (!on_)
        return;
    play();
    startLoop();
}

void SoundPreview::change(Edit edit) {
    if (!open_)
        return;
    edit_ = std::move(edit);
    if (!on_)
        return;
    if (isTimerRunning())
        waiting_ = true;
    else
        play();
}

void SoundPreview::setOn(bool on) {
    if (!open_ || on == on_)
        return;
    on_ = on;
    if (on_) {
        play();
        startLoop();
    } else {
        letGo();
        stopLoop();
    }
}

void SoundPreview::end() {
    if (!open_)
        return;
    open_ = false;
    letGo();
    stopLoop();
    edit_ = nullptr;
}

void SoundPreview::play() {
    waiting_ = false;
    heard_ = std::make_shared<const Edit>(edit_);
    if (hooks_.onTryEdit)
        hooks_.onTryEdit(heard_);
    startTimer(kThrottleMs);
}

void SoundPreview::letGo() {
    stopTimer();
    waiting_ = false;
    if (heard_ == nullptr)
        return;
    heard_.reset();
    if (hooks_.onTryEdit)
        hooks_.onTryEdit(nullptr);
}

void SoundPreview::timerCallback() {
    if (waiting_)
        play();
    else
        stopTimer();
}

// ClipLoopPreview::start() stops a playing song, so with the song playing it is never called: the song itself plays
// the change.
void SoundPreview::startLoop() {
    if (loop_.isPlaying() || (isSongPlaying_ && isSongPlaying_()))
        return;
    loop_.start();
    startedLoop_ = loop_.isPlaying();
}

void SoundPreview::stopLoop() {
    if (std::exchange(startedLoop_, false))
        loop_.stop(); // nothing when it has ended meanwhile (Play was pressed)
}

} // namespace synth::ui
