#pragma once

#include "GlyphTextButton.h"
#include "SongCardBase.h"
#include <functional>
#include <memory>

namespace synth {

struct SongSession;

namespace wordreply {
struct Sent;
}
namespace selectionctx {
struct Snapshot;
}

// What one notice in the chat says (docs/ai/chat-component.md, Notices). Session-only: never saved, exported or
// replayed, so a restored chat can neither show one nor send anything because of one.
struct ChatNotice {
    enum class Kind { signInRequest, signInContinue, quotaFree, quotaPro, failed, signedInLine };
    Kind kind = Kind::failed;
    juce::String refillDate;        // the quota kinds: "1 Jan 2027", empty when the server sent none
    juce::String reason;            // failed and signInContinue: the small line
    juce::String message;           // failed: the provider's own words, shown in place of the standard line
    juce::String resendText;        // the kept request; empty when `song` is rebuilt instead
    std::int64_t resendReplyId = 0; // the card that request was asked on top of (a message id), or 0
    std::shared_ptr<const wordreply::Sent> resendWords; // the replies to quoted words that request carried, or null
    std::shared_ptr<const selectionctx::Snapshot> resendSelection; // the selection that request carried, or null
    std::int64_t recalculates = 0;     // the card (a message id) that request was to replace, or 0
    std::shared_ptr<SongSession> song; // the song card whose build this notice stands for, or null
    bool canSendAgain = false;         // quotaFree: the account has uses again
    bool busy = false;                 // its request is out again
    bool fadeInPending = true;
    bool noAnswer = false; // failed: the wait ran out, or the answer came back empty, so it says that instead

    bool isLimit() const { return kind == Kind::quotaFree || kind == Kind::quotaPro; }
    /** Goes when the account signs in or out; the two sign-in kinds wait for it instead. */
    bool isError() const { return isLimit() || kind == Kind::failed; }
    bool waitsForSignIn() const { return kind == Kind::signInRequest || kind == Kind::signInContinue; }

    juce::String headline() const;
    juce::String body() const;
    juce::String smallText() const;
};

// A notice where the reply would be: a headline, a few plain words and what to do next. The signed-in line is a
// centred line with no panel.
class AIChatNotice : public SongCardBase {
public:
    /** `primary` is Sign in, Upgrade to Pro, Leave feedback or Try again; `secondary` Send again or Email us. */
    struct Actions {
        std::function<void()> primary, secondary;
    };

    AIChatNotice(std::shared_ptr<ChatNotice> notice, Actions actions);

    void paint(juce::Graphics& g) override;
    void parentHierarchyChanged() override;
    void lookAndFeelChanged() override { applyColours(); }

    /** Gives the next step (Try again, or Sign in to continue) the keyboard, so Return takes it at once. */
    void focusRetry();

    const ChatNotice& notice() const { return *notice_; }
    GlyphTextButton& primaryButtonForTesting() { return primary_; }
    GlyphTextButton& secondaryButtonForTesting() { return secondary_; }
    juce::Component& extraUsageForTesting() { return extraTitle_; }
    juce::String allTextForTesting() const;

private:
    int layoutFor(int width, bool apply) override;
    void setUpButtons();
    void applyColours();
    juce::Colour stateColour() const;

    std::shared_ptr<ChatNotice> notice_;
    Actions actions_;
    juce::Label headline_, body_, meta_, small_, extraTitle_, extraBody_, extraTag_;
    GlyphTextButton primary_, secondary_;
    juce::Rectangle<int> extraBox_;
};

} // namespace synth
