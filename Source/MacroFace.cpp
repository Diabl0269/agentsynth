#include "MacroFace.h"
#include "MacroSet.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModuleBase.h"
#include <algorithm>

namespace synth {

// MacroFaceRef holds the face by pointer so MacroSet.h, included almost everywhere, does not pull in the card-layout
// headers; copies are deep, so it behaves like std::optional<MacroFace>.
MacroFaceRef::MacroFaceRef() = default;
MacroFaceRef::MacroFaceRef(std::nullopt_t) {}
MacroFaceRef::MacroFaceRef(const MacroFace& face)
    : face_(std::make_unique<MacroFace>(face)) {}
MacroFaceRef::MacroFaceRef(const MacroFaceRef& other)
    : face_(other.face_ ? std::make_unique<MacroFace>(*other.face_) : nullptr) {}
MacroFaceRef::MacroFaceRef(MacroFaceRef&& other) noexcept = default;
MacroFaceRef& MacroFaceRef::operator=(const MacroFaceRef& other) {
    if (this != &other)
        face_ = other.face_ ? std::make_unique<MacroFace>(*other.face_) : nullptr;
    return *this;
}
MacroFaceRef& MacroFaceRef::operator=(MacroFaceRef&& other) noexcept = default;
MacroFaceRef::~MacroFaceRef() = default;
void MacroFaceRef::reset() noexcept { face_.reset(); }
bool MacroFaceRef::operator==(const MacroFaceRef& other) const {
    if (!face_ || !other.face_)
        return face_ == other.face_;
    return *face_ == *other.face_;
}

bool MacroFace::isWidthStep(double width) {
    return std::find(kWidthSteps.begin(), kWidthSteps.end(), width) != kWidthSteps.end();
}

namespace {

// The words a face's header is saved in, in the order of each enum.
const juce::StringArray kIconWords{"none", "wave", "bolt", "star"};
const juce::StringArray kTitleWords{"small", "normal", "large"};
const juce::StringArray kBetweenWords{"empty", "knobs", "wave"};

template <typename Enum>
void writeWord(juce::DynamicObject& into, const juce::Identifier& key, const juce::StringArray& words, Enum value,
               Enum standard) {
    if (value != standard)
        into.setProperty(key, words[(int)value]);
}

template <typename Enum>
Enum readWord(const juce::var& from, const juce::Identifier& key, const juce::StringArray& words, Enum standard) {
    const auto word = from.getProperty(key, {});
    const int index = word.isString() ? words.indexOf(word.toString()) : -1;
    return index >= 0 ? (Enum)index : standard;
}

} // namespace

const juce::StringArray& MacroFaceHeader::iconWords() { return kIconWords; }
const juce::StringArray& MacroFaceHeader::titleWords() { return kTitleWords; }
const juce::StringArray& MacroFaceHeader::betweenWords() { return kBetweenWords; }

juce::var MacroFaceHeader::toVar() const {
    const MacroFaceHeader plain;
    auto* obj = new juce::DynamicObject();
    writeWord(*obj, "icon", kIconWords, icon, plain.icon);
    writeWord(*obj, "title", kTitleWords, title, plain.title);
    writeWord(*obj, "between", kBetweenWords, between, plain.between);
    return juce::var(obj);
}

MacroFaceHeader MacroFaceHeader::fromVar(const juce::var& v) {
    MacroFaceHeader header;
    header.icon = readWord(v, "icon", kIconWords, header.icon);
    header.title = readWord(v, "title", kTitleWords, header.title);
    header.between = readWord(v, "between", kBetweenWords, header.between);
    return header;
}

juce::var MacroFace::toVar() const {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("width", widthStep);
    obj->setProperty("layout", layout.toVar());
    if (header != MacroFaceHeader())
        obj->setProperty("header", header.toVar());
    return juce::var(obj);
}

// A face is always written in sections form; the one exception is an emptied face, which CardLayout writes as an empty
// v1 slot list (nothing in it needs v2). Any other v1 body is refused: a v1 slot cannot name its node.
std::optional<MacroFace> MacroFace::fromVar(const juce::var& v) {
    auto* obj = v.getDynamicObject();
    if (obj == nullptr)
        return std::nullopt;
    const juce::var widthVar = obj->getProperty("width");
    if (!widthVar.isInt() && !widthVar.isInt64() && !widthVar.isDouble())
        return std::nullopt;
    MacroFace face;
    face.widthStep = static_cast<double>(widthVar);
    if (!isWidthStep(face.widthStep))
        return std::nullopt;

    auto parsed = CardLayout::fromVar(obj->getProperty("layout"));
    if (parsed.status != CardLayout::ParseStatus::Ok || !parsed.layout.slots.empty())
        return std::nullopt;
    face.layout = std::move(parsed.layout);
    face.layout.version = CardLayout::kCurrentVersion;
    face.header = MacroFaceHeader::fromVar(obj->getProperty("header"));
    return face;
}

bool MacroFace::retainNodes(const std::set<juce::String>& nodes) {
    bool changed = false;
    remapNodes([&](const juce::String& node) -> std::optional<juce::String> {
        if (nodes.count(node) > 0)
            return node;
        changed = true;
        return std::nullopt;
    });
    return changed;
}

// A param item with no node at all cannot be placed on a face, so it is dropped as an unresolved one would be.
void MacroFace::remapNodes(const std::function<std::optional<juce::String>(const juce::String&)>& map) {
    for (auto& section : layout.sections) {
        auto& items = section.items;
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [&](CardItem& item) {
                                       auto* param = std::get_if<CardParamItem>(&item);
                                       if (param == nullptr)
                                           return false;
                                       if (!param->node)
                                           return true;
                                       auto mapped = map(*param->node);
                                       if (!mapped)
                                           return true;
                                       param->node = *mapped;
                                       return false;
                                   }),
                    items.end());
    }
}

namespace {

bool textTooLong(const std::optional<juce::String>& text) { return text && text->length() > MacroFace::kMaxTextLength; }

juce::String checkParamItem(const CardParamItem& item, const std::set<juce::String>& faceNodes,
                            const MacroFaceParamLookup& paramsOf) {
    if (!item.node || faceNodes.count(*item.node) == 0)
        return "a control names a module outside the macro";
    const auto params = paramsOf(*item.node);
    if (!params)
        return "a control names a module that cannot be shown on a face";
    if (!params->contains(item.paramId))
        return "a control names an unknown parameter";
    if (item.yParamId && !params->contains(*item.yParamId))
        return "a pad names an unknown parameter";
    if (item.when && !params->contains(item.when->param))
        return "a condition names an unknown parameter";
    if (textTooLong(item.label))
        return "a label is too long";
    return {};
}

} // namespace

// The whole gate for faces from a file or the assistant. It never relaxes the patch validator; the layout's own
// reader already bounded every number and enum when the face was parsed.
juce::String validateMacroFace(const MacroFace& face, const std::set<juce::String>& faceNodes,
                               const MacroFaceParamLookup& paramsOf) {
    if (!MacroFace::isWidthStep(face.widthStep))
        return "the width is not a face width";
    const auto& layout = face.layout;
    if (!layout.slots.empty() || !layout.hidden.isEmpty() || layout.basedOn)
        return "the layout is not a face layout";
    if ((int)layout.sections.size() > MacroFace::kMaxSections)
        return "too many sections";

    int itemCount = 0;
    for (const auto& section : layout.sections) {
        if (section.id.length() > MacroFace::kMaxSectionIdLength || textTooLong(section.title))
            return "a section name is too long";
        if (section.visibleWhen)
            return "a section condition cannot name its module";
        for (const auto& item : section.items) {
            if (++itemCount > MacroFace::kMaxItems)
                return "too many controls";
            const auto* param = std::get_if<CardParamItem>(&item);
            if (param == nullptr)
                return "views are not supported on a face";
            if (auto reason = checkParamItem(*param, faceNodes, paramsOf); reason.isNotEmpty())
                return reason;
        }
    }
    return {};
}

// "poly" is a wiring mode, not a control. A Macros module has 16 knobs' worth of parameters; only those it shows count.
bool macroFaceDraws(const ModuleBase& module, const juce::RangedAudioParameter& param) {
    if (param.paramID == "poly")
        return false;
    if (dynamic_cast<const juce::AudioParameterFloat*>(&param) == nullptr &&
        dynamic_cast<const juce::AudioParameterInt*>(&param) == nullptr &&
        dynamic_cast<const juce::AudioParameterChoice*>(&param) == nullptr &&
        dynamic_cast<const juce::AudioParameterBool*>(&param) == nullptr)
        return false;
    const auto* macros = dynamic_cast<const MacroControlModule*>(&module);
    if (macros == nullptr)
        return true;
    for (int i = 0; i < macros->getMacroCount(); ++i)
        if (param.paramID == "macro" + juce::String(i + 1))
            return true;
    return false;
}

MacroFaceParamLookup macroFaceParamsInGraph(juce::AudioProcessorGraph& graph) {
    return [&graph](const juce::String& nodeUuid) -> std::optional<juce::StringArray> {
        for (auto* node : graph.getNodes()) {
            if (node->properties["uuid"].toString() != nodeUuid)
                continue;
            auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
            if (module == nullptr)
                return std::nullopt;
            switch (module->getModuleType()) {
            case ModuleType::HostedPlugin:
            case ModuleType::MacroInlet:
            case ModuleType::MacroOutlet:
            case ModuleType::MacroMidiInlet:
            case ModuleType::MacroMidiOutlet:
            case ModuleType::MacroSnapshots:
                return std::nullopt;
            default:
                break;
            }
            juce::StringArray ids;
            for (auto* param : module->getParameters())
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
                    ids.add(withId->paramID);
            return ids;
        }
        return std::nullopt;
    };
}

} // namespace synth
