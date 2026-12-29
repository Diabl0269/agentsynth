// MacroColourGlide.cpp -- see MacroColourGlide.h.
#include "UI/Graph/MacroGroupController/MacroColourGlide.h"

namespace synth::ui {

MacroColourGlide::MacroColourGlide(juce::Component& owner, AppUndoManager* undo, std::function<void()> onDirty)
    : glide_(owner) {
    glide_.setUndoManager(undo);
    glide_.setOnDirty([cb = std::move(onDirty)](juce::Rectangle<int>) {
        if (cb)
            cb();
    });
}

juce::Colour MacroColourGlide::storedColour(const synth::MacroPort& port) const {
    return port.colour.value_or(port.kind == synth::MacroPortKind::Midi ? midiTint_ : cvTint_);
}

void MacroColourGlide::sync(const synth::MacroSet& macros, juce::Colour midiTint, juce::Colour cvTint) {
    midiTint_ = midiTint;
    cvTint_ = cvTint;
    const bool restored = glide_.takeRestore();
    std::map<juce::String, juce::Colour> now;
    const auto read = [&](const juce::String& id, juce::Colour colour) {
        now[id] = colour;
        if (const auto it = seen_.find(id); it != seen_.end())
            glide_.note(keyFor(id), it->second, colour, restored);
    };
    for (const auto& macro : macros.getAll()) {
        read(macro.id, macro.colour);
        for (const auto& port : macro.ports) {
            const auto preview = previews_.find(port.nodeUuid);
            read(macro.id + "/" + port.nodeUuid, preview != previews_.end() ? preview->second : storedColour(port));
        }
    }
    for (const auto& [id, colour] : seen_)
        if (now.find(id) == now.end())
            glide_.forget(keyFor(id));
    seen_ = std::move(now);
}

void MacroColourGlide::previewPort(const juce::String& macroId, const juce::String& portUuid, juce::Colour colour) {
    previews_[portUuid] = colour;
    const auto id = macroId + "/" + portUuid;
    if (const auto it = seen_.find(id); it != seen_.end()) {
        glide_.note(keyFor(id), it->second, colour, false);
        it->second = colour;
    }
}

void MacroColourGlide::endPortPreview(const synth::MacroSet& macros, const juce::String& portUuid) {
    if (previews_.erase(portUuid) == 0)
        return;
    for (const auto& macro : macros.getAll())
        for (const auto& port : macro.ports) {
            const auto id = macro.id + "/" + port.nodeUuid;
            const auto it = seen_.find(id);
            if (port.nodeUuid != portUuid || it == seen_.end())
                continue;
            glide_.note(keyFor(id), it->second, storedColour(port), true);
            it->second = storedColour(port);
        }
}

juce::Colour MacroColourGlide::macroColour(const juce::String& macroId, juce::Colour resting) const {
    return glide_.drawn(keyFor(macroId), resting);
}

juce::Colour MacroColourGlide::portColour(const juce::String& macroId, const juce::String& portUuid,
                                          juce::Colour resting) const {
    return glide_.drawn(keyFor(macroId + "/" + portUuid), resting);
}

} // namespace synth::ui
