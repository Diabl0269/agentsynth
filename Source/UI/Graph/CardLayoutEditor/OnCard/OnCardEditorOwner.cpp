// OnCardEditorOwner.cpp -- the GraphEditor-owned slot the on-card layout editors live in: the running session, and
// any ended one still playing its close.
#include "OnCardEditorOwner.h"
#include "CardLayoutOnCardEditor.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

namespace synth::ui {

namespace {

constexpr const char* kSessionProperty = "onCardLayoutEditor";

struct Session final : juce::ReferenceCountedObject {
    std::unique_ptr<CardLayoutOnCardEditor> editor;
    JUCE_DECLARE_WEAK_REFERENCEABLE(Session)
};

// Oldest first; the last one is the running session.
struct Sessions final : juce::ReferenceCountedObject {
    juce::ReferenceCountedArray<Session> list;
};

Sessions* sessionsOf(GraphEditor& graph) {
    return dynamic_cast<Sessions*>(graph.getProperties()[kSessionProperty].getObject());
}

} // namespace

void closeOnCardLayoutEditor(GraphEditor& graph) {
    if (auto* sessions = sessionsOf(graph))
        if (auto running = sessions->list.getLast(); running != nullptr && running->editor != nullptr)
            running->editor->done();
}

// A closing editor cannot destroy itself from inside its own button's click, so it asks to be let go once the call
// returns; until its close has played it stays alive, whatever session is opened in the meantime.
void adoptOnCardLayoutEditor(GraphEditor& graph, std::unique_ptr<CardLayoutOnCardEditor> editor) {
    closeOnCardLayoutEditor(graph);
    auto* sessions = sessionsOf(graph);
    if (sessions == nullptr) {
        sessions = new Sessions();
        graph.getProperties().set(kSessionProperty, juce::var(sessions));
    }
    auto* session = sessions->list.add(new Session());
    session->editor = std::move(editor);
    juce::WeakReference<Session> weak(session);
    juce::Component::SafePointer<GraphEditor> safeGraph(&graph);
    session->editor->onClosed = [weak, safeGraph] {
        juce::MessageManager::callAsync([weak, safeGraph] {
            if (weak.get() != nullptr && safeGraph != nullptr)
                if (auto* held = sessionsOf(*safeGraph))
                    held->list.removeObject(weak.get());
        });
    };
}

} // namespace synth::ui
