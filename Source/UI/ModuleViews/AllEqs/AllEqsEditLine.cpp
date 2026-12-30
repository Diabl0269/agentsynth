// AllEqsEditLine.cpp -- what the line says, its menus and Swap. Placing it and moving it: AllEqsEditLineLayout.cpp.
#include "AllEqsEditLine.h"

#include "EqEditLineParts.h"
#include "EqEditPopover.h"
#include "EqTrackListHost.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/PopupHost.h"
#include "UI/ModuleViews/EQCompare/EQCompareMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

AllEqsEditLine::AllEqsEditLine(EqTrackListHost& host)
    : host_(host)
    , compareMenu_(std::make_unique<EQCompareMenu>())
    , editMenu_(std::make_unique<PopoverSlot>()) {
    setComponentID("eqEditLine");
    setTitle("Edited EQ and compared tracks");
    slide_.onDirty = [this](juce::Rectangle<int>) {
        placeItems();
        repaint();
    };
    compareMenu_->onKey = [this](const juce::KeyPress& key) { return onMenuKey && onMenuKey(key); };
    compareMenu_->fallbackFocus = [safe = juce::Component::SafePointer<AllEqsEditLine>(this)]() -> juce::Component* {
        return safe != nullptr && safe->fallbackFocus ? safe->fallbackFocus() : nullptr;
    };
    buildFixedItems();
}

AllEqsEditLine::~AllEqsEditLine() {
    closeMenus();
    followCompare(nullptr);
    slide_.onDirty = nullptr;
}

void AllEqsEditLine::buildFixedItems() {
    const auto text = [this](const juce::String& id, const juce::String& words) {
        auto label = std::make_unique<juce::Label>();
        label->setComponentID(id);
        label->setText(words, juce::dontSendNotification);
        label->setFont(synth::theme::AppLookAndFeel::uiFont(12.0f));
        label->setBorderSize({0, 0, 0, 0});
        label->setMinimumHorizontalScale(1.0f);
        add(id, std::move(label));
    };
    text("eqLineEditing", "Editing");
    text("eqLineVersus", "compared with");
    text("eqLineAlone", "on its own. Tick tracks under Compare to see them behind it.");
    static_cast<juce::Label*>(item("eqLineAlone"))->setTooltip("Tick tracks under Compare to see them behind this EQ");

    auto name = std::make_unique<EqLineButton>("eqLineName", EqLineButton::Style::Name);
    name->onClick = [this, raw = name.get()] {
        if (raw->isPressable())
            openEditMenu(*raw);
    };
    add("eqLineName", std::move(name));

    for (const auto* id : {"eqLineMore", "eqLinePick"}) {
        const bool more = juce::String(id) == "eqLineMore";
        auto pick = std::make_unique<EqLineButton>(id, more ? EqLineButton::Style::Bare : EqLineButton::Style::Filled);
        pick->onClick = [this, raw = pick.get()] { openCompareMenu(*raw); };
        if (!more) {
            pick->setIcon(EqLineButton::Icon::Compare);
            pick->setChevron(true);
        }
        if (!more)
            synth::testmode::setStateProvider(*pick, [this, raw = pick.get()](juce::DynamicObject& into) {
                into.setProperty("text", raw->getButtonText());
                into.setProperty("count", model_ != nullptr ? (int)model_->compared().size() : 0);
                into.setProperty("open", compareMenu_->isOpen());
            });
        add(id, std::move(pick));
    }

    auto swap = std::make_unique<EqLineButton>("eqLineSwap", EqLineButton::Style::Filled);
    swap->setIcon(EqLineButton::Icon::Swap);
    swap->setButtonText("Swap");
    swap->setTitle("Swap");
    swap->onClick = [this] {
        if (const auto target = swapTarget(); target.isNotEmpty())
            host_.editEq(target);
    };
    add("eqLineSwap", std::move(swap));
}

void AllEqsEditLine::followCompare(std::shared_ptr<EQCompareModel> model) {
    if (model == model_)
        return;
    closeMenus();
    if (model_ != nullptr)
        model_->removeListener(this);
    model_ = std::move(model);
    if (model_ != nullptr)
        model_->addListener(this);
}

void AllEqsEditLine::refresh() {
    directory_ = host_.directory();
    const auto edited = host_.editedEq();
    if (edited != edited_)
        editMenu_->close();
    edited_ = edited;
    update(animates());
}

void AllEqsEditLine::setListShown(bool shown) {
    if (shown == listShown_)
        return;
    listShown_ = shown;
    closeMenus();
    update(animates());
}

void AllEqsEditLine::letGo() {
    if (auto* menu = dynamic_cast<EqEditPopover*>(editMenu_->content()))
        menu->letGo();
    editMenu_->close();
}

void AllEqsEditLine::closeMenus() {
    compareMenu_->close();
    letGo();
}

juce::Component* AllEqsEditLine::openMenuContent() const { return editMenu_->content(); }

juce::String AllEqsEditLine::editedName() const {
    if (const auto* row = directory_.rowOfEq(edited_))
        return row->fullName();
    return model_ != nullptr ? model_->channels().editedName : juce::String();
}

// The first EQ of the one compared channel; empty when there is not exactly one, or it has none.
juce::String AllEqsEditLine::swapTarget() const {
    const auto compared = model_ != nullptr ? model_->compared() : std::vector<juce::String>();
    if (compared.size() != 1)
        return {};
    for (const auto& row : directory_.rows)
        if (row.kind != EqDirectoryRow::Kind::EqChild && row.strip == compared.front() && !row.eqs.empty())
            return row.eqs.front() != edited_ ? row.eqs.front() : juce::String();
    return {};
}

void AllEqsEditLine::openCompareMenu(juce::Component& trigger) {
    if (model_ == nullptr)
        return;
    editMenu_->close();
    compareMenu_->toggle(trigger, model_);
}

void AllEqsEditLine::openEditMenu(juce::Component& trigger) {
    compareMenu_->close();
    std::vector<EqEditPopover::Entry> entries;
    for (const auto& row : directory_.rows)
        if (const auto eq = row.eq(); eq.isNotEmpty())
            entries.push_back({eq, row.fullName(), row.colour, host_.eqNode(eq), eq == edited_});
    const auto pick = [safe = juce::Component::SafePointer<AllEqsEditLine>(this)](const juce::String& eq) {
        if (safe == nullptr)
            return;
        auto& line = *safe;
        if (auto* menu = dynamic_cast<EqEditPopover*>(line.editMenu_->content()))
            menu->letGo();
        line.editMenu_->closeReturningFocus();
        line.host_.editEq(eq);
    };
    PopoverOptions options;
    options.trigger = &trigger;
    const auto keys = [safe = juce::Component::SafePointer<AllEqsEditLine>(this)](const juce::KeyPress& key) {
        return safe != nullptr && safe->onMenuKey && safe->onMenuKey(key);
    };
    const auto result = editMenu_->open(
        [&entries, &pick, &keys] {
            auto menu = std::make_unique<EqEditPopover>(std::move(entries), pick);
            menu->onKey = keys;
            return menu;
        },
        trigger.getScreenBounds(), nullptr, options);
    if (result != PopoverSlot::Result::Opened || editMenu_->content() == nullptr)
        return;
    juce::MessageManager::callAsync([list = juce::Component::SafePointer<juce::Component>(editMenu_->content())] {
        if (auto* open = dynamic_cast<EqEditPopover*>(list.getComponent()))
            open->focusCurrentRow();
    });
}

} // namespace synth::ui
