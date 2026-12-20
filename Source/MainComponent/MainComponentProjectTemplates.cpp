// MainComponentProjectTemplates.cpp -- Save as Template and New from Template. The save never touches the open
// document (no bundle path, no recent entry, no clean flag, no clip rewrite); the new project is loaded through the
// same bundle load an Open uses, then cut loose from the template folder.
#include "MainComponentProjectTemplates.h"
#include "AI/KnowledgeStore.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentInternal.h"
#include "UI/Chrome/SaveTemplateDialog.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Timeline/TimelinePanelComponent/AddTrackPicker.h"
#include "UserSettings.h"

namespace {
constexpr const char* kTemplatesTitle = "New from template";
constexpr const char* kTemplatesSearch = "Search templates";
constexpr int kNoTemplatesId = -1;

juce::String describe(const synth::TemplateInfo& info) {
    juce::String text = juce::String(info.trackCount) + (info.trackCount == 1 ? " track" : " tracks");
    if (info.bpm > 0.0)
        text << ", " << juce::String(juce::roundToInt(info.bpm)) << " BPM";
    text << (info.hasClips ? ", with clips" : ", no clips");
    return text;
}
} // namespace

bool MainComponentProjectTemplates::available(const MainComponent& mc) { return mc.ownedAudioEngine != nullptr; }

std::vector<synth::ui::ModMatrixPicker::Item>
MainComponentProjectTemplates::pickerItems(const juce::Array<synth::TemplateInfo>& templates) {
    std::vector<synth::ui::ModMatrixPicker::Item> rows;
    for (int i = 0; i < templates.size(); ++i) {
        synth::ui::ModMatrixPicker::Item row;
        row.id = i + 1;
        row.category = "Templates";
        row.text = templates[i].name;
        row.detail = describe(templates[i]);
        row.tag = "Template";
        rows.push_back(std::move(row));
    }
    if (rows.empty()) {
        synth::ui::ModMatrixPicker::Item row;
        row.id = kNoTemplatesId;
        row.text = "No templates yet";
        row.detail = "Save as Template turns the open project into one";
        row.enabled = false;
        rows.push_back(std::move(row));
    }
    return rows;
}

void MainComponentProjectTemplates::openPicker(MainComponent& mc, juce::Component& anchor, bool fromKeyboard) {
    if (!available(mc))
        return;
    auto templates = std::make_shared<juce::Array<synth::TemplateInfo>>(
        synth::ProjectTemplates::list(synth::ProjectTemplates::getDefaultTemplatesDirectory()));
    juce::Component::SafePointer<MainComponent> safe(&mc);
    juce::Component::SafePointer<juce::Component> safeAnchor(&anchor);
    auto picked = std::make_shared<bool>(false);
    auto handBackFocus = [safeAnchor, fromKeyboard] {
        if (fromKeyboard && safeAnchor != nullptr)
            safeAnchor->grabKeyboardFocus();
    };
    auto onPick = [safe, templates, picked](int id) {
        *picked = true;
        if (safe != nullptr && id >= 1 && id <= templates->size())
            newFromTemplate(*safe, (*templates)[id - 1].dir);
    };
    auto onClosed = [picked, handBackFocus] {
        if (!*picked)
            handBackFocus();
    };
    auto picker = synth::ui::buildAddTrackPicker(pickerItems(*templates), std::move(onPick), std::move(onClosed));
    picker->setAccessibleNames(kTemplatesTitle, kTemplatesSearch);
    picker->setSearchPlaceholder(kTemplatesSearch);
    synth::ui::showAddTrackPicker(anchor, std::move(picker));
}

synth::TemplateSaveResult MainComponentProjectTemplates::saveNow(MainComponent& mc, const juce::File& dir,
                                                                 const juce::String& name, bool keepClips,
                                                                 bool replace) {
    const synth::ViewDoc canvasView = mc.graphEditor.getViewDoc();
    const synth::KnowledgeProjectDoc knowledgeDoc = mc.aiChatComponent.getKnowledgeStore().projectDoc();
    const synth::TemplateSource source{mc.audioEngine.getGraph(),
                                       mc.timelineDoc,
                                       mc.graphEditor.getPatchDocument(),
                                       mc.graphEditor.getMacros(),
                                       mc.midiRemoteDoc,
                                       mc.audioEngine.getMixerPanLaw(),
                                       &mc.bottomDock.getMixerPanel().getViewDoc(),
                                       &mc.audioEngine.getTransport().getDocumentState(),
                                       &canvasView,
                                       &knowledgeDoc,
                                       mc.currentBundleDir_,
                                       synth::userSettingsRootDirectory().getChildFile(detail::kRecordingsFolderName)};
    return synth::ProjectTemplates::save(dir, name, keepClips, replace, source);
}

namespace {
void reportSave(MainComponent& mc, const synth::TemplateSaveResult& result) {
    if (result.ok())
        mc.getStatusBar().showMessage("Saved template \"" + result.name + "\"");
    else
        mc.getStatusBar().showMessage("Template not saved - " + result.message);
}

// A taken name asks before it replaces; Cancel leaves the old template alone.
void askReplace(juce::Component::SafePointer<MainComponent> safe, juce::String name, bool keepClips) {
    auto* window = new juce::AlertWindow("Replace template?", "A template named \"" + name + "\" already exists.",
                                         juce::AlertWindow::NoIcon);
    window->addButton("Replace", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    synth::ui::PopupMotion::attach(*window);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, name, keepClips](int result) {
                                const std::unique_ptr<juce::AlertWindow> owned(window);
                                if (result != 1 || safe == nullptr)
                                    return;
                                reportSave(*safe, MainComponentProjectTemplates::saveNow(
                                                      *safe, synth::ProjectTemplates::getDefaultTemplatesDirectory(),
                                                      name, keepClips, true));
                            }),
                            false);
}
} // namespace

void MainComponentProjectTemplates::saveAsTemplate(MainComponent& mc) {
    if (!available(mc))
        return;
    const auto current = mc.currentPatchName_;
    const juce::String suggested =
        (current.isEmpty() || current == "Untitled" || current == "Default") ? juce::String("My template") : current;
    auto built = std::make_shared<synth::ui::SaveTemplateWindow>(synth::ui::buildSaveTemplateWindow(suggested));
    juce::Component::SafePointer<MainComponent> safe(&mc);
    synth::ui::PopupMotion::attach(*built->window);
    built->window->enterModalState(true, juce::ModalCallbackFunction::create([safe, built](int result) {
                                       const bool keepClips = built->wantsClips();
                                       const auto typed = built->window->getTextEditorContents("name");
                                       const std::unique_ptr<juce::AlertWindow> closing(std::move(built->window));
                                       if (result != 1 || safe == nullptr)
                                           return;
                                       const auto dir = synth::ProjectTemplates::getDefaultTemplatesDirectory();
                                       const auto saved = saveNow(*safe, dir, typed, keepClips, false);
                                       if (saved.status == synth::TemplateSaveStatus::NameTaken)
                                           askReplace(safe, saved.name, keepClips);
                                       else
                                           reportSave(*safe, saved);
                                   }),
                                   false);
}

void MainComponentProjectTemplates::newFromTemplate(MainComponent& mc, const juce::File& bundle) {
    if (!available(mc))
        return;
    juce::Component::SafePointer<MainComponent> safe(&mc);
    mc.guardUnsavedChanges("New from template", [safe, bundle] {
        if (safe != nullptr)
            safe->loadBundleFromFile(bundle, /*asTemplate=*/true);
    });
}
