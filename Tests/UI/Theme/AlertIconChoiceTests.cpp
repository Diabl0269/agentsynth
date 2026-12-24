// AlertIconChoiceTests.cpp: an alert that can lose work shows the warning sign, never the question mark. The guard
// reads Source/, so a new alert is caught without registering it anywhere.
#include "../SourceScan.h"
#include "UI/MidiRemote/MidiRemotePanel/MidiRemotePanelComponent.h"
#include <gtest/gtest.h>
#include <string>
#include <vector>

namespace {

// What is wrong with the question alerts of one comment-free source text. An alert's text runs from its QuestionIcon
// to where it is shown, or to the end of the function: that covers the MessageBoxOptions chain, showOkCancelBox's
// arguments and an AlertWindow's later addButton calls.
std::vector<std::string> questionAlertProblems(const std::string& text) {
    static const std::regex destructive(R"re("((Discard|Delete|Remove)\b[^"]*)")re", std::regex::icase);
    static const std::regex variableButton(R"((?:withButton|addButton)\s*\(\s*([A-Za-z_][\w.:]*))");
    std::vector<std::string> problems;
    for (size_t at = text.find("QuestionIcon"); at != std::string::npos; at = text.find("QuestionIcon", at + 1)) {
        size_t end = text.size();
        for (const char* stop : {"showAsync(", "enterModalState(", "\n}"})
            end = std::min(end, text.find(stop, at));
        const auto alert = text.substr(at, end - at);
        std::smatch found;
        if (std::regex_search(alert, found, destructive))
            problems.push_back("a question alert with the button or title \"" + found[1].str() + "\"");
        else if (std::regex_search(alert, found, variableButton))
            problems.push_back("a question alert whose button label is the variable " + found[1].str());
    }
    return problems;
}

} // namespace

TEST(AlertIconChoice, NoQuestionAlertCanLoseWork) {
    const auto& texts = synth::test::source_scan::sourceTexts();
    ASSERT_FALSE(texts.empty());
    for (const auto& [file, text] : texts)
        for (const auto& problem : questionAlertProblems(text))
            ADD_FAILURE() << file << ": " << problem << " - use MessageBoxIconType::WarningIcon";
}

// The scan has to see every way this codebase builds an alert, or the guard above passes for the wrong reason.
TEST(AlertIconChoice, TheScanSeesEveryWayAnAlertIsBuilt) {
    const std::vector<std::string> destructive = {
        "auto o = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)\n"
        "    .withButton(\"Save\").withButton(\"Discard\");\n    juce::AlertWindow::showAsync(o, nullptr);",
        "juce::AlertWindow::showOkCancelBox(juce::AlertWindow::QuestionIcon, \"Sure?\", \"m\", \"Delete\", \"No\");\n}",
        "auto* w = new juce::AlertWindow(\"t\", \"m\", juce::AlertWindow::QuestionIcon);\n"
        "    w->addButton(\"Remove pack\", 1);\n    w->enterModalState(true, nullptr);",
        "o.withIconType(juce::MessageBoxIconType::QuestionIcon).withButton(confirmLabel);\n}"};
    for (const auto& text : destructive)
        EXPECT_EQ(questionAlertProblems(text).size(), 1u) << text;
    EXPECT_TRUE(questionAlertProblems("o.withIconType(juce::MessageBoxIconType::QuestionIcon)\n"
                                      "    .withButton(\"Collect\").withButton(\"Cancel\");\n}")
                    .empty());
}

TEST(AlertIconChoice, OnlyAutoDetectsNextStepIsAQuestionInTheMidiRemotePanel) {
    using Panel = synth::ui::MidiRemotePanelComponent;
    EXPECT_EQ(Panel::promptIconFor("Next"), juce::MessageBoxIconType::QuestionIcon);
    EXPECT_EQ(Panel::promptIconFor("Delete"), juce::MessageBoxIconType::WarningIcon);
    EXPECT_EQ(Panel::promptIconFor("Replace"), juce::MessageBoxIconType::WarningIcon);
}
