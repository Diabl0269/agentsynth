// MacroFaceArrangement.cpp -- grouping a macro's face by module, as columns or as rows, and where a control added to
// such a face goes.

#include "MacroFaceArrangement.h"
#include "MacroFace.h"
#include "Modules/ModuleBase.h"
#include <algorithm>
#include <map>

namespace synth::ui {

namespace {

constexpr const char* kKnobsSectionId = "knobs";
constexpr const char* kOtherSectionId = "other";

bool isBank(const FaceMember& member) { return member.module->getModuleType() == ModuleType::MacroControl; }

juce::String sectionIdOf(const FaceMember& member) {
    return isBank(member) ? juce::String(kKnobsSectionId)
                          : member.uuid.removeCharacters("-").substring(0, MacroFace::kMaxSectionIdLength);
}

CardSection flowSection(const juce::String& id, FaceArrangement arrangement) {
    CardSection section;
    section.id = id;
    section.presentation = CardPresentation::Row;
    section.flow = arrangement == FaceArrangement::Columns ? CardRowFlow::Columns : CardRowFlow::Lines;
    return section;
}

const FaceMember* memberOf(const CardItem& item, const std::vector<FaceMember>& members) {
    const auto* param = std::get_if<CardParamItem>(&item);
    if (param == nullptr || !param->node.has_value())
        return nullptr;
    const auto found = std::find_if(members.begin(), members.end(),
                                    [param](const FaceMember& member) { return member.uuid == *param->node; });
    return found != members.end() ? &*found : nullptr;
}

const FaceControl* controlOf(const CardItem& item, const FaceMember* member) {
    if (member == nullptr)
        return nullptr;
    const auto& id = std::get<CardParamItem>(item).paramId;
    const auto found = std::find_if(member->controls.begin(), member->controls.end(),
                                    [&id](const FaceControl& control) { return control.param->paramID == id; });
    return found != member->controls.end() ? &*found : nullptr;
}

// Where a control stands: by member, then in its module's own order. What no member answers for comes last.
std::pair<size_t, size_t> placeOf(const CardItem& item, const std::vector<FaceMember>& members) {
    const auto* member = memberOf(item, members);
    if (member == nullptr)
        return {members.size(), 0};
    const auto* control = controlOf(item, member);
    return {(size_t)(member - members.data()),
            control != nullptr ? (size_t)(control - member->controls.data()) : member->controls.size()};
}

juce::String captionOf(const CardItem& item, const std::vector<FaceMember>& members) {
    if (const auto* param = std::get_if<CardParamItem>(&item); param != nullptr && param->label.has_value())
        return *param->label;
    const auto* control = controlOf(item, memberOf(item, members));
    return control != nullptr ? control->name : juce::String();
}

// Two modules' controls of one name in a group without a title: the later one says whose it is ("LFO Rate").
void nameTwins(CardSection& section, const std::vector<FaceMember>& members) {
    if (section.title.has_value())
        return;
    std::map<juce::String, juce::String> owners;
    for (auto& item : section.items) {
        const auto* member = memberOf(item, members);
        const auto caption = captionOf(item, members);
        if (member == nullptr || caption.isEmpty())
            continue;
        const auto [owner, first] = owners.emplace(caption, member->uuid);
        auto& param = std::get<CardParamItem>(item);
        if (!first && owner->second != member->uuid && param.widget != CardWidget::Sync)
            param.label = (member->title + " " + caption).substring(0, MacroFace::kMaxTextLength);
    }
}

CardSection& sectionFor(std::vector<CardSection>& sections, const juce::String& id, FaceArrangement arrangement) {
    const auto found =
        std::find_if(sections.begin(), sections.end(), [&id](const CardSection& s) { return s.id == id; });
    if (found != sections.end())
        return *found;
    // A face holds only so many groups; the modules past that share the last one.
    if ((int)sections.size() >= MacroFace::kMaxSections)
        return sections.back();
    sections.push_back(flowSection(id, arrangement));
    return sections.back();
}

} // namespace

int moduleCountOf(const std::vector<FaceMember>& members) {
    return (int)std::count_if(members.begin(), members.end(), [](const auto& member) { return !isBank(member); });
}

CardLayout arrangedFaceLayout(const CardLayout& layout, const std::vector<FaceMember>& members,
                              FaceArrangement arrangement) {
    std::vector<CardItem> items;
    std::map<juce::String, std::optional<juce::String>> titles;
    for (const auto& section : layout.sections) {
        if (section.presentation == CardPresentation::Row)
            titles[section.id] = section.title;
        items.insert(items.end(), section.items.begin(), section.items.end());
    }
    std::stable_sort(items.begin(), items.end(), [&members](const CardItem& a, const CardItem& b) {
        return placeOf(a, members) < placeOf(b, members);
    });

    auto out = layout;
    out.sections.clear();
    const bool titled = moduleCountOf(members) > 1;
    for (auto& item : items) {
        const auto* member = memberOf(item, members);
        const auto id = member != nullptr ? sectionIdOf(*member) : juce::String(kOtherSectionId);
        const auto before = out.sections.size();
        auto& section = sectionFor(out.sections, id, arrangement);
        if (out.sections.size() > before) {
            if (const auto kept = titles.find(id); kept != titles.end())
                section.title = kept->second;
            else if (titled && member != nullptr && !isBank(*member))
                section.title = member->title.substring(0, MacroFace::kMaxTextLength);
        }
        if (auto* param = std::get_if<CardParamItem>(&item))
            param->at.reset();
        section.items.push_back(std::move(item));
    }
    for (auto& section : out.sections)
        nameTwins(section, members);
    return out;
}

std::optional<FaceArrangement> arrangementOf(const CardLayout& layout, const std::vector<FaceMember>& members) {
    for (const auto arrangement : {FaceArrangement::Columns, FaceArrangement::Rows})
        if (arrangedFaceLayout(layout, members, arrangement) == layout)
            return arrangement;
    return std::nullopt;
}

std::vector<CardItem> faceItemsFor(const FaceMember& member, size_t index) {
    std::vector<CardItem> items;
    for (const auto& control : member.controls) {
        if (control.unit != member.controls[index].unit)
            continue;
        CardParamItem item;
        item.paramId = control.param->paramID;
        item.node = member.uuid;
        item.widget = control.widget;
        item.when = control.when;
        if (control.label.has_value())
            item.label = control.label->substring(0, MacroFace::kMaxTextLength);
        items.emplace_back(std::move(item));
    }
    return items;
}

CardLayout withAddedToFace(const CardLayout& layout, const std::vector<FaceMember>& members, const FaceMember& owner,
                           std::vector<CardItem> items) {
    auto out = layout;
    const auto arrangement = arrangementOf(layout, members);
    const auto holdsOwner = [&owner, &members](const CardSection& section) {
        return section.id == sectionIdOf(owner) ||
               std::any_of(section.items.begin(), section.items.end(),
                           [&](const CardItem& item) { return memberOf(item, members) == &owner; });
    };
    const auto flows = [](const CardSection& section) { return section.flow != CardRowFlow::Packed; };
    auto target = std::find_if(out.sections.rbegin(), out.sections.rend(),
                               [&](const CardSection& section) { return flows(section) && holdsOwner(section); });
    if (target == out.sections.rend() && !arrangement)
        target = std::find_if(out.sections.rbegin(), out.sections.rend(), [](const CardSection& section) {
            return section.presentation == CardPresentation::Grid && section.id != CardSection::kFooterId;
        });
    if (target == out.sections.rend()) {
        const auto flowed = std::find_if(out.sections.begin(), out.sections.end(), flows);
        const bool rows = flowed != out.sections.end() && flowed->flow == CardRowFlow::Lines;
        auto section = flowSection(sectionIdOf(owner), rows ? FaceArrangement::Rows : FaceArrangement::Columns);
        if (moduleCountOf(members) > 1 && !isBank(owner))
            section.title = owner.title.substring(0, MacroFace::kMaxTextLength);
        out.sections.push_back(std::move(section));
        target = out.sections.rbegin();
    }
    CardSection added; // only the new ones: a caption already on the face may be the user's own words
    added.title = target->title;
    added.items = std::move(items);
    dropTitleFromCaptions(added, members);
    target->items.insert(target->items.end(), std::make_move_iterator(added.items.begin()),
                         std::make_move_iterator(added.items.end()));
    if (arrangement)
        return arrangedFaceLayout(out, members, *arrangement);
    nameTwins(*target, members);
    return out;
}

void dropTitleFromCaptions(CardSection& section, const std::vector<FaceMember>& members) {
    if (!section.title.has_value() || section.title->isEmpty())
        return;
    // The second Filter is titled "Filter 2", and its own controls still say "Filter".
    const auto lead = section.title->trimCharactersAtEnd("0123456789 ") + " ";
    for (auto& item : section.items)
        if (auto* param = std::get_if<CardParamItem>(&item); param != nullptr)
            if (const auto caption = captionOf(item, members); // the parameter's own name where no label is set
                caption.startsWith(lead) && caption.length() > lead.length())
                param->label = caption.substring(lead.length());
}

double openingWidthStep(const CardLayout& layout) {
    const auto groups = std::count_if(layout.sections.begin(), layout.sections.end(),
                                      [](const CardSection& section) { return section.title.has_value(); });
    return groups <= 1 ? 1.0 : groups == 2 ? 1.5 : 2.0;
}

} // namespace synth::ui
