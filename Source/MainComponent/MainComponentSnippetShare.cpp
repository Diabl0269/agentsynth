// MainComponentSnippetShare.cpp -- the library's Export... (a snippet row's menu) and Import... (the Snippets header):
// pick a file, then hand it to SnippetManager, which owns the checks.
#include "MainComponentSnippetShareSeams.h"
#include "SnippetManager.h"

namespace synth {

namespace {
constexpr const char* kShareFilter = "*.agsnip";
}

SnippetShareSeams& snippetShareSeams() {
    static SnippetShareSeams seams;
    return seams;
}

void requestSnippetExport(std::unique_ptr<juce::FileChooser>& chooser, const juce::String& name,
                          std::function<void(const juce::String&)> report) {
    auto onFile = [name, report](const juce::File& picked) {
        if (picked == juce::File{})
            return;
        report(SnippetManager::exportSnippet(SnippetManager::getDefaultSnippetsDirectory(), name, picked).message);
    };
    if (snippetShareSeams().exportPrompt) {
        snippetShareSeams().exportPrompt(name, onFile);
        return;
    }
    const auto start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                           .getChildFile(SnippetManager::sanitiseName(name) + SnippetManager::kFileExtension);
    chooser = std::make_unique<juce::FileChooser>("Export snippet", start, kShareFilter);
    const auto flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                       juce::FileBrowserComponent::warnAboutOverwriting;
    chooser->launchAsync(flags, [onFile](const juce::FileChooser& fc) { onFile(fc.getResult()); });
}

void requestSnippetImport(std::unique_ptr<juce::FileChooser>& chooser, std::function<void(const juce::String&)> report,
                          std::function<void()> imported) {
    auto onFile = [report, imported](const juce::File& picked) {
        if (picked == juce::File{})
            return;
        const auto result = SnippetManager::importSnippet(picked, SnippetManager::getDefaultSnippetsDirectory());
        if (result.ok)
            imported();
        report(result.message);
    };
    if (snippetShareSeams().importPrompt) {
        snippetShareSeams().importPrompt(onFile);
        return;
    }
    chooser = std::make_unique<juce::FileChooser>(
        "Import snippet", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), kShareFilter);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [onFile](const juce::FileChooser& fc) { onFile(fc.getResult()); });
}

} // namespace synth
