// Concern: take sets on a track (Timeline/TakeComp.h): the one setter, the saved form, and the asset refs a take keeps
// alive. The comp itself is plain clips; only the takes and the comp stretches live here.
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"

#include <cmath>

namespace synth {
namespace detail {

namespace {
constexpr int kMaxTakeSets = 64;
constexpr double kTol = 1e-6;

bool finite(double v) { return std::isfinite(v); }

bool validTake(const Take& t) {
    return t.assetRef.isNotEmpty() && isValidAssetRefString(t.assetRef) && finite(t.startBeat) && t.startBeat >= 0.0 &&
           finite(t.lengthBeats) && t.lengthBeats > 0.0 && finite(t.sourceStartSeconds) && t.sourceStartSeconds >= 0.0;
}

bool readNumber(const juce::var& v, double& out) {
    if (!(v.isDouble() || v.isInt() || v.isInt64()))
        return false;
    out = (double)v;
    return finite(out);
}
} // namespace

bool validTakeSets(const std::vector<TakeSet>& sets) {
    if ((int)sets.size() > kMaxTakeSets)
        return false;
    int lastId = 0;
    for (const auto& set : sets) {
        if (set.id <= lastId || set.takes.size() < 2 || (int)set.takes.size() > TakeSet::kMaxTakes)
            return false;
        lastId = set.id;
        if (set.soloTake < -1 || set.soloTake >= (int)set.takes.size())
            return false;
        for (const auto& t : set.takes)
            if (!validTake(t))
                return false;
        double prevEnd = -1.0;
        for (const auto& seg : set.comp) {
            if (seg.take < 0 || seg.take >= (int)set.takes.size() || !finite(seg.startBeat) || !finite(seg.endBeat) ||
                !(seg.endBeat > seg.startBeat) || seg.startBeat < prevEnd - kTol)
                return false;
            const auto& t = set.takes[(size_t)seg.take];
            if (seg.startBeat < t.startBeat - kTol || seg.endBeat > t.endBeat() + kTol)
                return false;
            prevEnd = seg.endBeat;
        }
    }
    return true;
}

juce::var writeTakeSets(const std::vector<TakeSet>& sets) {
    juce::Array<juce::var> out;
    for (const auto& set : sets) {
        juce::DynamicObject::Ptr s = new juce::DynamicObject();
        s->setProperty("id", set.id);
        juce::Array<juce::var> takes;
        for (const auto& t : set.takes) {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            o->setProperty("assetRef", t.assetRef);
            o->setProperty("sourceStartSeconds", t.sourceStartSeconds);
            o->setProperty("startBeat", t.startBeat);
            o->setProperty("lengthBeats", t.lengthBeats);
            if (t.name.isNotEmpty())
                o->setProperty("name", t.name);
            takes.add(juce::var(o.get()));
        }
        s->setProperty("takes", takes);
        juce::Array<juce::var> comp;
        for (const auto& seg : set.comp) {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            o->setProperty("startBeat", seg.startBeat);
            o->setProperty("endBeat", seg.endBeat);
            o->setProperty("take", seg.take);
            comp.add(juce::var(o.get()));
        }
        s->setProperty("comp", comp);
        if (set.soloTake >= 0) // left out when the composite plays, so older files stay byte-identical
            s->setProperty("soloTake", set.soloTake);
        out.add(juce::var(s.get()));
    }
    return out;
}

bool readTakeSets(const juce::var& v, std::vector<TakeSet>& out) {
    out.clear();
    if (v.isVoid())
        return true;
    const auto* list = v.getArray();
    if (list == nullptr || list->size() > kMaxTakeSets)
        return false;
    for (const auto& sv : *list) {
        auto* so = sv.getDynamicObject();
        if (so == nullptr || !so->getProperty("id").isInt())
            return false;
        TakeSet set;
        set.id = (int)so->getProperty("id");
        const auto* takes = so->getProperty("takes").getArray();
        const auto* comp = so->getProperty("comp").getArray();
        if (takes == nullptr || comp == nullptr)
            return false;
        for (const auto& tv : *takes) {
            auto* to = tv.getDynamicObject();
            Take t;
            if (to == nullptr || !to->getProperty("assetRef").isString() ||
                !readNumber(to->getProperty("sourceStartSeconds"), t.sourceStartSeconds) ||
                !readNumber(to->getProperty("startBeat"), t.startBeat) ||
                !readNumber(to->getProperty("lengthBeats"), t.lengthBeats))
                return false;
            t.assetRef = to->getProperty("assetRef").toString();
            if (to->hasProperty("name"))
                t.name = to->getProperty("name").toString();
            set.takes.push_back(std::move(t));
        }
        for (const auto& cv : *comp) {
            auto* co = cv.getDynamicObject();
            CompSegment seg;
            if (co == nullptr || !readNumber(co->getProperty("startBeat"), seg.startBeat) ||
                !readNumber(co->getProperty("endBeat"), seg.endBeat) || !co->getProperty("take").isInt())
                return false;
            seg.take = (int)co->getProperty("take");
            set.comp.push_back(seg);
        }
        if (so->hasProperty("soloTake")) {
            if (!so->getProperty("soloTake").isInt())
                return false;
            set.soloTake = (int)so->getProperty("soloTake");
        }
        out.push_back(std::move(set));
    }
    return validTakeSets(out);
}

} // namespace detail

bool TimelineDoc::setTakeSets(TrackId track, std::vector<TakeSet> sets) {
    auto* t = findTrack(track);
    if (t == nullptr || t->kind != TrackKind::Audio || !detail::validTakeSets(sets))
        return false;
    if (t->takeSets == sets)
        return true;
    return applyMutation([&] {
        t->takeSets = std::move(sets);
        return true;
    });
}

} // namespace synth
