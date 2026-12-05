#include "UI/Library/SoundBrowser/SoundBrowserText.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "Music/SongKey.h"
#include "SoundBrowser/SoundSearch.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

using synth::soundbrowser::SoundEntry;
using synth::soundbrowser::SoundKind;

namespace {

juce::String middleDot() { return juce::String::fromUTF8("\xc2\xb7"); }

// "Am", "C", "F#m": the root, and an m for a minor key; a key that does not read gives "".
juce::String shortKeyName(const juce::String& key) {
    const auto id = synth::soundbrowser::parseSoundKey(key);
    if (id.pitchClass < 0)
        return {};
    return synth::keyRootName(id.pitchClass) + (id.mode == 2 ? "m" : "");
}

juce::String plural(int n, const char* one, const char* many) { return juce::String(n) + " " + (n == 1 ? one : many); }

} // namespace

juce::String displayName(const juce::String& name) {
    if (name.isEmpty() || !juce::CharacterFunctions::isLowerCase(name[0]))
        return name;
    for (auto c = name.getCharPointer(); !c.isEmpty(); ++c)
        if (juce::CharacterFunctions::isUpperCase(*c))
            return name;
    return name.substring(0, 1).toUpperCase() + name.substring(1); // not-ui-text: one capital letter, not all caps
}

juce::String formatSoundLength(double seconds) {
    if (seconds >= 60.0) {
        const int total = (int)std::lround(seconds);
        return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
    }
    if (seconds >= 10.0)
        return juce::String((int)std::lround(seconds)) + " s";
    return juce::String(seconds, 1) + " s";
}

int soundBarCount(double tempo, double seconds) {
    if (tempo <= 0.0 || seconds <= 0.0)
        return 0;
    return (int)std::lround(seconds * tempo / 60.0 / 4.0);
}

std::vector<SoundDetailPart> soundDetailParts(const SoundEntry& entry, const SoundDetailFields& fields,
                                              const juce::String& songKey) {
    using Field = SoundDetailPart::Field;
    std::vector<SoundDetailPart> parts;
    if (entry.kind == SoundKind::Instrument)
        return parts;
    const auto add = [&parts](Field field, const juce::String& row, const juce::String& spoken,
                              const juce::String& footer) { parts.push_back({field, row, spoken, footer}); };
    const bool loop = entry.kind == SoundKind::Loop;
    if (loop && fields.bpm && entry.tempo > 0.0) {
        const auto bpm = juce::String((int)std::lround(entry.tempo)) + " BPM";
        add(Field::Bpm, bpm, bpm, bpm);
    }
    if (const int bars = loop && fields.bars ? soundBarCount(entry.tempo, entry.lengthSeconds) : 0; bars > 0) {
        const auto text = plural(bars, "bar", "bars");
        add(Field::Bars, text, text, text);
    }
    if (fields.length) {
        const auto text = formatSoundLength(entry.lengthSeconds);
        add(Field::Length, text, juce::String(entry.lengthSeconds, 1) + " seconds", text);
    }
    if (const auto own = shortKeyName(entry.key); loop && fields.key && own.isNotEmpty())
        add(Field::Key, own, entry.key, soundKeyMetaText(entry, songKey));
    return parts;
}

juce::String soundDetailText(const SoundEntry& entry, const SoundDetailFields& fields, int maxParts) {
    if (entry.kind == SoundKind::Instrument)
        return "instrument";
    auto parts = soundDetailParts(entry, fields);
    using Field = SoundDetailPart::Field;
    for (const auto field : {Field::Length, Field::Bars, Field::Bpm}) {
        if ((int)parts.size() <= juce::jmax(1, maxParts))
            break;
        parts.erase(
            std::remove_if(parts.begin(), parts.end(), [field](const SoundDetailPart& p) { return p.field == field; }),
            parts.end());
    }
    juce::StringArray texts;
    for (const auto& part : parts)
        texts.add(part.row);
    return texts.joinIntoString(" " + middleDot() + " ");
}

juce::String soundFooterFieldsText(const SoundEntry& entry, const SoundDetailFields& fields,
                                   const juce::String& songKey) {
    juce::StringArray texts;
    for (const auto& part : soundDetailParts(entry, fields, songKey))
        texts.add(part.footer);
    return texts.joinIntoString(" " + middleDot() + " ");
}

float soundDetailMaxWidth(int rowWidth) { return 0.6f * (float)(rowWidth - 2 * kSoundRowSideMargin); }

juce::String soundDetailTextFitting(const SoundEntry& entry, const juce::Font& font, float maxWidth,
                                    const SoundDetailFields& fields) {
    juce::String text;
    for (int parts = 4; parts >= 1; --parts) {
        text = soundDetailText(entry, fields, parts);
        if (juce::GlyphArrangement::getStringWidth(font, text) <= maxWidth)
            break;
    }
    return text;
}

juce::String soundKeyMetaText(const SoundEntry& entry, const juce::String& songKey) {
    if (entry.kind != SoundKind::Loop)
        return {};
    const auto own = shortKeyName(entry.key);
    if (own.isEmpty())
        return {};
    auto text = "Key " + own + (entry.keyDetected ? " (detected)" : "");
    if (const auto song = shortKeyName(songKey); song.isNotEmpty())
        text += " " + middleDot() + " song " + song;
    return text;
}

juce::String matchKeyText(const synth::soundbrowser::LoopTarget& target) {
    using synth::soundbrowser::KeyMatch;
    switch (target.keyMatch) {
    case KeyMatch::Shifted:
        return "Plays " + plural(std::abs(target.semitones), "semitone", "semitones") +
               (target.semitones > 0 ? " up" : " down") + ", to " + target.targetKey;
    case KeyMatch::InKey:
        return "Already in " + target.targetKey;
    case KeyMatch::NoSongKey:
        return "No key in the song";
    case KeyMatch::NoLoopKey:
        return "This loop has no key";
    case KeyMatch::Off:
        break;
    }
    return {};
}

juce::String matchKeyNotLoopText(synth::soundbrowser::SoundKind kind) {
    using synth::soundbrowser::SoundKind;
    switch (kind) {
    case SoundKind::Loop:
        return {};
    case SoundKind::Instrument:
        return "Match key applies to loops; instruments play from the keyboard";
    case SoundKind::OneShot:
        break;
    }
    return "Match key applies to loops; this is a one-shot and plays as recorded";
}

juce::String matchKeyNotLoopFooterText(synth::soundbrowser::SoundKind kind) {
    using synth::soundbrowser::SoundKind;
    switch (kind) {
    case SoundKind::Loop:
        return {};
    case SoundKind::Instrument:
        return "Not a loop, plays from the keyboard";
    case SoundKind::OneShot:
        break;
    }
    return "Not a loop, plays as recorded";
}

juce::String describeSoundForAccessibility(const SoundEntry& entry, int position, int count,
                                           const SoundDetailFields& fields) {
    juce::StringArray words{displayName(entry.name)};
    words.add(entry.kind == SoundKind::Instrument ? "instrument"
                                                  : (entry.kind == SoundKind::Loop ? "loop" : "one-shot"));
    for (const auto& part : soundDetailParts(entry, fields))
        words.add(part.spoken);
    words.add(juce::String(position) + " of " + juce::String(count));
    return words.joinIntoString(", ");
}

juce::String describeFolderForAccessibility(const juce::String& name, int soundCount, int position, int count) {
    return displayName(name) + ", folder, " + plural(soundCount, "sound", "sounds") + ", " + juce::String(position) +
           " of " + juce::String(count);
}

juce::String describePlaceForAccessibility(const juce::String& name, int soundCount, int position, int count,
                                           const juce::String& status) {
    return displayName(name) + ", " +
           (status.isNotEmpty() ? status.toLowerCase() : plural(soundCount, "sound", "sounds")) + ", " +
           juce::String(position) + " of " + juce::String(count);
}

juce::String describePackOfferForAccessibility(const juce::String& name, const juce::String& size, bool busy,
                                               int position, int count) {
    return displayName(name) + (busy ? ", downloading" : ", not downloaded, " + size + ", press Return to download") +
           ", " + juce::String(position) + " of " + juce::String(count);
}

juce::String describePackHeadingForAccessibility(int packs, bool open, int position, int count) {
    return "Get more, " + plural(packs, "pack", "packs") + ", " + (open ? "expanded" : "collapsed") + ", " +
           juce::String(position) + " of " + juce::String(count);
}

juce::String describeAddFolderForAccessibility(int position, int count) {
    return "Add folder, press Return to choose a folder, " + juce::String(position) + " of " + juce::String(count);
}

juce::String describeShapeForAccessibility(const juce::String& name, const juce::String& kindWord, bool factory,
                                           int position, int count) {
    return name + ", " + kindWord + " shape, " + (factory ? "Factory, built in" : "Yours, saved by you") + ", " +
           juce::String(position) + " of " + juce::String(count);
}

juce::String shapeKindAndSource(const synth::shapes::LibraryShape& shape) {
    return juce::String(shape.kind == synth::shapes::ShapeKind::Filter ? "Filter" : "LFO") + " shape, " +
           (shape.factory ? "factory" : "yours");
}

juce::String fileManagerName() {
#if JUCE_MAC
    return "Finder";
#elif JUCE_WINDOWS
    return "File Explorer";
#else
    return "the file manager";
#endif
}

juce::String describePathForAccessibility(const juce::StringArray& parts) {
    return "Path, " + parts.joinIntoString(", ");
}

} // namespace synth::ui
