// ModalCloseKeysTests.cpp -- Esc and Cmd+W close every dialog that PopupMotion::launchDialog opened, from any focused
// child, delivered in the order a real key takes (the focused component, then each parent up to the window, whose key
// listeners see it before its own keyPressed). Windows that open on a real display are skipped on a headless runner.
// Also: every dialog opens with keyboard focus on one of its own controls, and a real Tab moves it to another.
#include "../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/SamplerModule.h"
#include "NativeWindowTestGuard.h"
#include "RealKeyDelivery.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Chrome/ExportAudioDialog.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerMapView.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerMapWindow.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/ModuleViews/EQWindow.h"
#include "UI/ModuleViews/ShapeEditor/ShapeEditorWindow.h"
#include "UI/Settings/SettingsWindow.h"
#include "UI/Theme/ThemeManager.h"
#include "UserSettings.h"
#include <gtest/gtest.h>

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

juce::KeyPress escapeKey() { return juce::KeyPress(juce::KeyPress::escapeKey, juce::ModifierKeys(), 0); }
juce::KeyPress closeWindowKey() { return juce::KeyPress('W', juce::ModifierKeys::commandModifier, 0); }

// juce::ComponentPeer::handleKeyPress: each component from the focused one up offers a key to its key listeners and
// then to its own keyPressed; the first to use it ends the walk. Only the dialog's own listener is reachable here.
bool dispatchKey(juce::DialogWindow& dialog, juce::Component& origin, const juce::KeyPress& press) {
    for (auto* target = &origin; target != nullptr; target = target->getParentComponent()) {
        if (target == &dialog && PopupMotion::offerKeyToDialogForTest(dialog, press))
            return true;
        if (target->keyPressed(press))
            return true;
    }
    return false;
}

// A closed dialog is only dismissed: JUCE's modal manager deletes it on a later message-loop turn, and
// deleteOpenModalDialogs() no longer sees it. Deleting it here keeps it from outliving the model it shows.
void deleteNow(juce::Component::SafePointer<juce::DialogWindow>& dialog) {
    deleteOpenModalDialogs();
    delete dialog.getComponent();
}

// Declared after the test's own objects (a rig, a module, the content): its windows go before them, also on an early
// return. The fixture's TearDown runs only after those objects are gone.
struct DialogsDeletedFirst {
    ~DialogsDeletedFirst() { deleteOpenModalDialogs(); }
};

bool isTextEditorPart(juce::Component& c) {
    return dynamic_cast<juce::TextEditor*>(&c) != nullptr ||
           c.findParentComponentOfClass<juce::TextEditor>() != nullptr;
}

class ModalCloseKeys : public ::testing::Test {
protected:
    void SetUp() override {
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "needs a display";
        if (nativeWindowsAbortHere())
            GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
        juce::MessageManager::getInstance();
        wasEnabled_ = PopupMotion::isEnabled();
        PopupMotion::setEnabled(false); // a close takes effect at once
    }
    void TearDown() override {
        deleteOpenModalDialogs();
        PopupMotion::setEnabled(wasEnabled_);
    }

    // Esc and Cmd+W from every focusable descendant of `dialog`: each closes it (a text field keeps Escape for
    // itself), and the window is reopened by `reopen` between presses.
    void expectEveryStopCloses(const std::function<juce::DialogWindow*()>& reopen) {
        juce::Component::SafePointer<juce::DialogWindow> probe(reopen());
        ASSERT_NE(probe.getComponent(), nullptr);
        const auto stops = focusableDescendants(*probe.getComponent());
        const int count = (int)stops.size();
        deleteNow(probe);
        ASSERT_GT(count, 0);
        for (int i = 0; i < count; ++i) {
            for (const auto& press : {escapeKey(), closeWindowKey()}) {
                juce::Component::SafePointer<juce::DialogWindow> dialog(reopen());
                ASSERT_NE(dialog.getComponent(), nullptr);
                const DialogDeleter deleteAfterPress{dialog};
                auto* stop = focusableDescendants(*dialog.getComponent())[(size_t)i];
                if (isTextEditorPart(*stop) && press == escapeKey()) {
                    EXPECT_TRUE(dispatchKey(*dialog.getComponent(), *stop, press)) << "a text field uses Escape itself";
                    EXPECT_TRUE(dialog->isVisible());
                } else {
                    EXPECT_TRUE(dispatchKey(*dialog.getComponent(), *stop, press))
                        << "stop " << i << " (" << stop->getTitle() << ") press " << press.getTextDescription();
                    EXPECT_FALSE(dialog->isVisible()) << "stop " << i << " (" << stop->getTitle() << ")";
                }
            }
        }
    }

    // Right after the dialog opens, with no click, keyboard focus is on one of its own controls (the first
    // stop), and a real Tab (delivered through the window's peer as the OS does) moves it to a different control of the
    // same dialog; Shift+Tab stays inside it too. Without the rule the first Tab went to the main window's old control.
    void expectOpensFocusedAndTabMoves(const std::function<juce::DialogWindow*()>& open) {
        juce::Component::SafePointer<juce::DialogWindow> dialog(open());
        ASSERT_NE(dialog.getComponent(), nullptr);
        const DialogDeleter deleteAfter{dialog};
        const auto focusedInside = [&dialog] {
            auto* focused = juce::Component::getCurrentlyFocusedComponent();
            return focused != nullptr && dialog->isParentOf(focused);
        };
        ASSERT_TRUE(synth::test::waitUntil(focusedInside, 1000, 20))
            << "no control of the dialog has keyboard focus right after it opened";
        auto* first = juce::Component::getCurrentlyFocusedComponent();
        const auto tab = juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys(), 0);
        const auto shiftTab = juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
        synth::test::real_keys::deliver(*first, tab);
        ASSERT_TRUE(focusedInside()) << "Tab left the dialog";
        auto* second = juce::Component::getCurrentlyFocusedComponent();
        EXPECT_NE(second, first) << "Tab did not move focus off " << first->getTitle();
        synth::test::real_keys::deliver(*second, shiftTab);
        ASSERT_TRUE(focusedInside()) << "Shift+Tab left the dialog";
    }

    struct DialogDeleter {
        juce::Component::SafePointer<juce::DialogWindow>& dialog;
        ~DialogDeleter() { deleteNow(dialog); }
    };

    bool wasEnabled_ = true;
};

juce::DialogWindow* launchGeneric(juce::Component& content) {
    juce::DialogWindow::LaunchOptions options;
    options.content.setNonOwned(&content);
    options.dialogTitle = "Generic";
    options.useNativeTitleBar = true;
    options.resizable = false;
    return PopupMotion::launchDialog(options);
}

struct GenericContent : juce::Component {
    GenericContent() {
        for (auto* c : std::initializer_list<juce::Component*>{&button, &toggle, &editor, &combo, &slider}) {
            c->setWantsKeyboardFocus(true);
            addAndMakeVisible(*c);
        }
        combo.addItem("one", 1);
        setSize(300, 200);
    }
    juce::TextButton button{"Go"};
    juce::ToggleButton toggle{"Flag"};
    juce::TextEditor editor;
    juce::ComboBox combo;
    juce::Slider slider;
};

} // namespace

// Regression test for FRO1175: Esc on a focused map dot only refocused the map and Cmd+W did nothing
TEST_F(ModalCloseKeys, EveryStopOfTheShapeEditorWindowClosesIt) {
    ShapeRig rig;
    const DialogsDeletedFirst dialogsFirst;
    expectEveryStopCloses([&] { return openShapeEditorWindow(rig.adapter, 0, nullptr); });
}

TEST_F(ModalCloseKeys, EveryStopOfTheSamplerMapWindowClosesIt) {
    SamplerModule sampler;
    const DialogsDeletedFirst dialogsFirst;
    expectEveryStopCloses([&] {
        auto view = std::make_unique<SamplerMapView>(
            sampler, [](const std::vector<synth::sampler::RegionSpec>&) { return true; });
        return openSamplerMapWindow(std::move(view), nullptr);
    });
}

TEST_F(ModalCloseKeys, EveryStopOfTheEQWindowClosesIt) {
    std::vector<std::unique_ptr<ParametricEQModule>> modules; // one per window: kept until the test ends
    const DialogsDeletedFirst dialogsFirst;
    expectEveryStopCloses([&] {
        modules.push_back(std::make_unique<ParametricEQModule>());
        auto& eq = *modules.back();
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(new EQWindow(eq));
        options.dialogTitle = "EQ";
        options.useNativeTitleBar = true;
        return PopupMotion::launchDialog(options);
    });
}

TEST_F(ModalCloseKeys, EveryStopOfAGenericDialogClosesIt) {
    GenericContent content;
    const DialogsDeletedFirst dialogsFirst;
    expectEveryStopCloses([&] { return launchGeneric(content); });
}

TEST_F(ModalCloseKeys, TheListHoldsExactlyTheDialogsLaunchedThroughIt) {
    GenericContent content;
    const DialogsDeletedFirst dialogsFirst;
    const auto before = PopupMotion::openDialogsForTest().size();
    auto* dialog = launchGeneric(content);
    ASSERT_NE(dialog, nullptr);
    ASSERT_EQ(PopupMotion::openDialogsForTest().size(), before + 1);
    EXPECT_EQ(PopupMotion::openDialogsForTest().back(), dialog);
    EXPECT_FALSE(PopupMotion::offerKeyToDialogForTest(*dialog, juce::KeyPress('x', juce::ModifierKeys(), 'x')));
    EXPECT_TRUE(dialog->isVisible());
    EXPECT_FALSE(PopupMotion::offerKeyToDialogForTest(
        *dialog, juce::KeyPress('W', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)))
        << "Cmd+Shift+W is not Cmd+W";
}

TEST_F(ModalCloseKeys, EscapeInARenameEditorCancelsTheRenameAndKeepsTheWindow) {
    ShapeRig rig;
    const DialogsDeletedFirst dialogsFirst;
    auto* dialog = openShapeEditorWindow(rig.adapter, 0, nullptr);
    ASSERT_NE(dialog, nullptr);
    auto* editor = dynamic_cast<ShapeListEditor*>(dialog->getContentComponent());
    ASSERT_NE(editor, nullptr);
    auto& map = editor->getMap();
    const auto before = rig.adapter->getShapes()[0].name;
    map.beginRename(0);
    ASSERT_TRUE(map.isRenaming());
    juce::TextEditor* rename = nullptr;
    for (auto* child : map.getChildren())
        if (auto* te = dynamic_cast<juce::TextEditor*>(child))
            rename = te;
    ASSERT_NE(rename, nullptr);
    rename->setText("renamed", false);

    EXPECT_TRUE(dispatchKey(*dialog, *rename, escapeKey()));
    for (int i = 0; i < 100 && map.isRenaming(); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20); // a text field reports Escape a turn later

    EXPECT_TRUE(dialog->isVisible());
    EXPECT_FALSE(map.isRenaming());
    EXPECT_EQ(rig.adapter->getShapes()[0].name, before);
}

TEST_F(ModalCloseKeys, EscapeInATextEditorDoesNotCloseTheDialog) {
    GenericContent content;
    const DialogsDeletedFirst dialogsFirst;
    auto* dialog = launchGeneric(content);
    ASSERT_NE(dialog, nullptr);
    EXPECT_TRUE(dispatchKey(*dialog, content.editor, escapeKey())) << "the editor itself uses it";
    EXPECT_TRUE(dialog->isVisible());
}

namespace {

// Paints a window's content into a software bitmap, as the screen would, and moves a band so its curve repaints.
void paintContent(juce::Component& content) {
    juce::Image img(juce::Image::ARGB, std::max(1, content.getWidth()), std::max(1, content.getHeight()), true,
                    juce::SoftwareImageType());
    juce::Graphics g(img);
    content.paintEntireComponent(g, false);
}

void feedAudio(ParametricEQModule& eq) {
    eq.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> audio(2, 512);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 512; ++i)
            audio.setSample(ch, i, 0.5f * std::sin(0.05f * (float)i));
    juce::MidiBuffer midi;
    eq.processBlock(audio, midi);
}

} // namespace

// Regression test for FRO1296: an EQ window opened on a module that already had one open and closed crashed in paint
TEST_F(ModalCloseKeys, AnEQWindowOpenedAgainOnTheSameModuleClosesPaintsAndEdits) {
    ParametricEQModule eq;
    feedAudio(eq);
    const DialogsDeletedFirst dialogsFirst;
    for (int round = 0; round < 4; ++round) {
        juce::DialogWindow::LaunchOptions options;
        auto* window = new EQWindow(eq);
        options.content.setOwned(window);
        options.dialogTitle = "EQ";
        options.useNativeTitleBar = true;
        juce::Component::SafePointer<juce::DialogWindow> dialog(PopupMotion::launchDialog(options));
        ASSERT_NE(dialog.getComponent(), nullptr);
        window->getCurve().addPointAt({100.0f + 20.0f * (float)round, 80.0f});
        feedAudio(eq);
        window->getCurve().timerCallback();
        paintContent(*window);
        if (round % 2 == 0) { // alternate: closed by key, and deleted while still shown
            EXPECT_TRUE(dispatchKey(*dialog.getComponent(), window->getCurve(), escapeKey()));
            EXPECT_FALSE(dialog->isVisible());
        }
        deleteNow(dialog);
    }
}

TEST_F(ModalCloseKeys, AShapeEditorWindowOpenedAgainOnTheSameModuleClosesAndPaints) {
    ShapeRig rig;
    const DialogsDeletedFirst dialogsFirst;
    for (int round = 0; round < 4; ++round) {
        juce::Component::SafePointer<juce::DialogWindow> dialog(openShapeEditorWindow(rig.adapter, 0, nullptr));
        ASSERT_NE(dialog.getComponent(), nullptr);
        paintContent(*dialog->getContentComponent());
        if (round % 2 == 0) { // alternate: closed by key, and deleted while still shown
            auto* stop = focusableDescendants(*dialog.getComponent())[0];
            EXPECT_TRUE(dispatchKey(*dialog.getComponent(), *stop, escapeKey()));
            EXPECT_FALSE(dialog->isVisible());
        }
        deleteNow(dialog);
    }
}

// Regression test for FRO1960: Export audio took no keyboard focus when it opened. One rule in
// PopupMotion::launchDialog covers it, so every dialog kind is walked here and a new one joins this list.
TEST_F(ModalCloseKeys, TheShapeEditorWindowOpensFocusedAndTabMovesInsideIt) {
    ShapeRig rig;
    const DialogsDeletedFirst dialogsFirst;
    expectOpensFocusedAndTabMoves([&] { return openShapeEditorWindow(rig.adapter, 0, nullptr); });
}

TEST_F(ModalCloseKeys, TheSamplerMapWindowOpensFocusedAndTabMovesInsideIt) {
    SamplerModule sampler;
    const DialogsDeletedFirst dialogsFirst;
    expectOpensFocusedAndTabMoves([&] {
        auto view = std::make_unique<SamplerMapView>(
            sampler, [](const std::vector<synth::sampler::RegionSpec>&) { return true; });
        return openSamplerMapWindow(std::move(view), nullptr);
    });
}

TEST_F(ModalCloseKeys, TheEQWindowOpensFocusedAndTabMovesInsideIt) {
    ParametricEQModule eq;
    const DialogsDeletedFirst dialogsFirst;
    expectOpensFocusedAndTabMoves([&] {
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(new EQWindow(eq));
        options.dialogTitle = "EQ";
        options.useNativeTitleBar = true;
        return PopupMotion::launchDialog(options);
    });
}

TEST_F(ModalCloseKeys, AGenericDialogOpensFocusedAndTabMovesInsideIt) {
    GenericContent content;
    const DialogsDeletedFirst dialogsFirst;
    expectOpensFocusedAndTabMoves([&] { return launchGeneric(content); });
}

TEST_F(ModalCloseKeys, ExportAudioAndExportStemsOpenFocusedAndTabMovesInsideThem) {
    const DialogsDeletedFirst dialogsFirst;
    for (const bool stems : {false, true}) {
        SCOPED_TRACE(stems ? "Export stems" : "Export audio");
        expectOpensFocusedAndTabMoves([stems] {
            auto* dialog =
                new ExportAudioDialog(16.0, true, 0.0, 8.0, 120.0, true,
                                      juce::File::getSpecialLocation(juce::File::tempDirectory), "Take", stems);
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned(dialog);
            options.dialogTitle = dialog->getWindowTitle();
            options.useNativeTitleBar = true;
            options.resizable = false;
            options.escapeKeyTriggersCloseButton = false;
            return PopupMotion::launchDialog(options);
        });
    }
}

TEST_F(ModalCloseKeys, ANonModalDialogOpensFocusedAsWell) {
    GenericContent content;
    const DialogsDeletedFirst dialogsFirst;
    expectOpensFocusedAndTabMoves([&] {
        auto* window = new juce::DialogWindow("Generic", juce::Colours::black, true, true);
        window->setContentNonOwned(&content, true);
        window->setUsingNativeTitleBar(true);
        return PopupMotion::launchNonModalDialog(*window, nullptr,
                                                 [](juce::DialogWindow&) { return popup_motion::Style{}; });
    });
}

namespace {

void collectTextFields(juce::Component& root, std::vector<juce::TextEditor*>& into) {
    for (auto* child : root.getChildren()) {
        if (!child->isVisible())
            continue;
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child);
            editor != nullptr && editor->isEnabled() && !editor->isReadOnly())
            into.push_back(editor);
        else
            collectTextFields(*child, into);
    }
}

// The real Settings content in the real dialog; the app's own services behind it.
struct SettingsRig {
    AudioEngine engine;
    synth::AIIntegrationService aiService{engine.getGraph()};
    juce::ApplicationProperties appProperties;
    juce::AudioDeviceManager deviceManager;
    ShortcutManager shortcuts;
    synth::theme::ThemeManager themes;
    std::unique_ptr<synth::AIChatComponent> chat;

    SettingsRig() {
        juce::PropertiesFile::Options options;
        options.applicationName = "SettingsEscapeTest";
        options.filenameSuffix = "test";
        options.folderName = synth::userSettingsRootDirectory().getChildFile("SettingsEscape").getFullPathName();
        appProperties.setStorageParameters(options);
        chat = std::make_unique<synth::AIChatComponent>(aiService, appProperties);
    }
    ~SettingsRig() {
        deleteOpenModalDialogs();
        appProperties.getUserSettings()->clear();
    }

    juce::Component::SafePointer<juce::DialogWindow> open(const juce::String& tab) {
        auto* content = new SettingsWindow(deviceManager, appProperties, aiService, *chat, shortcuts, themes, nullptr,
                                           nullptr, false, tab);
        content->setSize(SettingsWindow::kDefaultWidth, SettingsWindow::kDefaultHeight);
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(content);
        options.dialogTitle = "Settings";
        options.useNativeTitleBar = true;
        return PopupMotion::launchDialog(options);
    }
};

} // namespace

// Regression test for FRO2607: Escape in the empty Preferences filter was swallowed, so Settings stayed open and
// modal and the next app shortcut did nothing.
TEST_F(ModalCloseKeys, EscapeFromEveryEmptyTextFieldClosesSettings) {
    SettingsRig rig;
    int tried = 0;
    for (const juce::String tab : {"AI", "Keyboard Shortcuts", "Preferences", "Appearance", "Feedback"}) {
        for (size_t i = 0;; ++i) {
            auto dialog = rig.open(tab);
            ASSERT_NE(dialog.getComponent(), nullptr);
            const DialogDeleter deleteAfter{dialog};
            std::vector<juce::TextEditor*> fields;
            collectTextFields(*dialog, fields);
            if (i >= fields.size())
                break;
            if (!synth::test::real_keys::takeFocus(*fields[i]))
                continue;
            fields[i]->setText({}, false);
            const auto name = tab + " / " + fields[i]->getTitle();
            synth::test::real_keys::deliver(*fields[i], escapeKey());
            EXPECT_TRUE(dialog == nullptr || !dialog->isVisible()) << name;
            ++tried;
        }
    }
    EXPECT_GE(tried, 2) << "test premise: the Preferences filter and the shortcut search are text fields";
}

TEST_F(ModalCloseKeys, EscapeClearsAFilledPreferencesFilterAndASecondOneClosesSettings) {
    SettingsRig rig;
    auto dialog = rig.open("Preferences");
    ASSERT_NE(dialog.getComponent(), nullptr);
    const DialogDeleter deleteAfter{dialog};
    std::vector<juce::TextEditor*> fields;
    collectTextFields(*dialog, fields);
    ASSERT_FALSE(fields.empty());
    auto* filter = fields.front();
    ASSERT_TRUE(synth::test::real_keys::takeFocus(*filter));
    filter->setText("tool hint", false);

    synth::test::real_keys::deliver(*filter, escapeKey());
    ASSERT_NE(dialog.getComponent(), nullptr);
    ASSERT_TRUE(dialog->isVisible()) << "the first Escape only clears";
    EXPECT_TRUE(filter->getText().isEmpty());

    synth::test::real_keys::deliver(*filter, escapeKey());
    EXPECT_TRUE(dialog == nullptr || !dialog->isVisible());
}
