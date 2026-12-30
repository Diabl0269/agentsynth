#include "ModuleComponentEQCompare.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/SpaceClaimingButton.h"
#include "UI/ModuleViews/AllEqs/EqEditLineParts.h"
#include "UI/ModuleViews/EQCompare/EQCardTicks.h"
#include "UI/ModuleViews/EQCompare/EQCompareLayer.h"
#include "UI/ModuleViews/EQCompare/EQCompareMenu.h"

namespace synth::ui {

namespace {
constexpr int kButtonHeight = 22;
constexpr int kNamesGap = 8;
constexpr double kChangeMs = 160.0;
constexpr const char* kTip = "Compare with other tracks";
} // namespace

// A folded macro hides the card, not the layer itself, so the layer is told when any of its parents comes or goes: it
// lets go of the taps while unseen and takes them again after.
class EQCardCompare::Watcher : public juce::ComponentMovementWatcher {
public:
    Watcher(EQCardCompare& owner, juce::Component& watched)
        : juce::ComponentMovementWatcher(&watched)
        , owner_(owner) {}
    using juce::ComponentMovementWatcher::componentMovedOrResized;
    void componentMovedOrResized(bool, bool) override {}
    void componentPeerChanged() override { owner_.shownChanged(); }
    void componentVisibilityChanged() override { owner_.shownChanged(); }
    // The base class reports only a change in what is on screen; a parent hidden while nothing is showing counts too.
    void componentVisibilityChanged(juce::Component& component) override {
        juce::ComponentMovementWatcher::componentVisibilityChanged(component);
        owner_.shownChanged();
    }

private:
    EQCardCompare& owner_;
};

EQCardCompare::EQCardCompare(juce::Component& card, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                             EQCurveComponent& curve)
    : card_(card)
    , editor_(editor)
    , node_(node)
    , curve_(curve)
    , updater_(&card) {}

EQCardCompare::~EQCardCompare() {
    driver_.stop(updater_);
    watcher_.reset();
    menu_.reset(); // closes the list, which keeps its own hold on the model while it fades
    if (model_ != nullptr)
        model_->removeListener(this);
    layer_.reset();
}

juce::Button* EQCardCompare::button() const noexcept { return button_.get(); }

bool EQCardCompare::isListOpen() const { return menu_ != nullptr && menu_->isOpen(); }

juce::String EQCardCompare::uuid(bool makeOne) const {
    auto* node = editor_.getAudioEngine().getGraph().getNodeForId(node_);
    if (node == nullptr)
        return {};
    return makeOne ? synth::AIStateMapper::ensureNodeUuid(node) : node->properties["uuid"].toString();
}

void EQCardCompare::create() {
    button_ = std::make_unique<SpaceClaimingButton<EqLineButton>>("eqCardCompare", EqLineButton::Style::Filled);
    button_->setCompact();
    button_->setChevron(true);
    button_->setButtonText("Compare");
    button_->setTitle(kTip);
    button_->setTooltip(kTip);
    button_->onClick = [this] { openList(); };
    synth::testmode::setStateProvider(*button_, [this](juce::DynamicObject& into) {
        into.setProperty("text", button_->getButtonText());
        into.setProperty("compared", model_ != nullptr ? (int)model_->compared().size() : 0);
        into.setProperty("open", isListOpen());
        into.setProperty("names", names_->texts().joinIntoString(" | "));
    });
    names_ = std::make_unique<EQComparedNames>();
    card_.addAndMakeVisible(*button_);
    card_.addAndMakeVisible(*names_);

    menu_ = std::make_unique<EQCompareMenu>();
    menu_->onKey = makeAppShortcutRelay(&editor_);
    menu_->opensAbove = true; // beside the button it would cover the curve the ticks draw on
    menu_->fallbackFocus = [safe = juce::Component::SafePointer<juce::Component>(&editor_)] {
        return safe.getComponent();
    };
}

void EQCardCompare::layOut(juce::Rectangle<int> row, juce::Rectangle<int> plot) {
    auto& keys = editor_.getCardKeyboard();
    if (keys.getEqCompareSource() == nullptr)
        return;
    if (button_ == nullptr)
        create();
    row_ = row;
    plot_ = plot;
    if (model_ == nullptr)
        if (const auto eq = uuid(false); eq.isNotEmpty() && keys.getEqCardTicks().has(eq))
            makeModel(eq);
    if (layer_ != nullptr)
        layer_->setBounds(plot_);
    if (!laidOut_) {
        laidOut_ = true;
        update(false);
    } else if (!driver_.isRunning()) {
        placeRow();
    }
}

void EQCardCompare::makeModel(const juce::String& eq) {
    auto& keys = editor_.getCardKeyboard();
    model_ = std::make_shared<EQCompareModel>(*keys.getEqCompareSource(), eq);
    model_->shareTicks(keys.getEqCardTicks().ticksFor(eq));
    layer_ = std::make_unique<EQCompareLayer>(curve_, model_);
    layer_->setComponentID("eqCardCompareLayer");
    layer_->setNamesClashes(false);
    card_.addAndMakeVisible(*layer_);
    layer_->setBounds(plot_);
    model_->addListener(this);
    watcher_ = std::make_unique<Watcher>(*this, *layer_);
}

void EQCardCompare::openList() {
    if (model_ == nullptr) {
        const auto eq = uuid(true);
        if (eq.isEmpty() || editor_.getCardKeyboard().getEqCompareSource() == nullptr)
            return;
        makeModel(eq);
    }
    model_->refresh();
    menu_->toggle(*button_, model_);
}

std::optional<std::vector<juce::String>> EQCardCompare::ticksToCopy() const {
    if (model_ == nullptr || model_->compared().empty())
        return std::nullopt;
    return model_->comparedInTickOrder();
}

void EQCardCompare::shownChanged() {
    if (layer_ == nullptr)
        return;
    bool hidden = false;
    for (const juce::Component* c = layer_.get(); c != nullptr; c = c->getParentComponent())
        hidden = hidden || !c->isVisible();
    if (hidden)
        menu_->close();
    layer_->visibilityChanged();
}

// What the row says now; `animate` takes it there from what is drawn.
void EQCardCompare::update(bool animate) {
    if (button_ == nullptr || row_.isEmpty())
        return;
    std::vector<EQComparedNames::Name> compared;
    juce::StringArray all;
    if (model_ != nullptr)
        for (const auto& strip : model_->comparedInTickOrder())
            if (const auto* found = model_->track(strip)) {
                compared.push_back({strip, found->name, found->colour});
                all.add(found->name);
            }
    const auto before = button_->getButtonText();
    label_ = compared.empty() ? juce::String("Compare") : "Compare " + juce::String((int)compared.size());
    button_->setButtonText(label_);
    button_->setDescription(all.isEmpty() ? juce::String() : "Compared with " + all.joinIntoString(", "));

    const float width = (float)juce::jmin(button_->idealWidth(), row_.getWidth());
    const float lit = compared.empty() ? 0.0f : 1.0f;
    auto placed = EQComparedNames::place(compared, row_.getWidth() - (int)width - kNamesGap);
    if (animate && width == widthTo_ && lit == litTo_ && placed == placed_) {
        if (driver_.isRunning() && compared.empty())
            button_->setButtonText(before);
        return placeRow();
    }

    widthFrom_ = width_;
    widthTo_ = width;
    litFrom_ = button_->lit();
    litTo_ = lit;
    placed_ = placed;
    names_->aim(std::move(placed));

    const double ms = animate && FadeVisibility::canAnimateIn(&card_) ? motionMs(kChangeMs, 0.0) : 0.0;
    driver_.stop(updater_);
    if (ms <= 0.0)
        return frame(1.0f);
    if (compared.empty())
        button_->setButtonText(before); // the count stays until the closing edge has covered it
    frame(0.0f);
    driver_.start(
        updater_, ms, [](float t) { return t * (2.0f - t); }, [this](float t) { frame(t); }, [this] { frame(1.0f); });
}

void EQCardCompare::frame(float progress) {
    if (button_ == nullptr)
        return;
    width_ = widthFrom_ + (widthTo_ - widthFrom_) * progress;
    button_->setLit(litFrom_ + (litTo_ - litFrom_) * progress);
    names_->step(progress);
    if (progress >= 1.0f)
        button_->setButtonText(label_);
    placeRow();
}

void EQCardCompare::placeRow() {
    const auto button = row_.withWidth(juce::roundToInt(width_)).withHeight(kButtonHeight);
    button_->setBounds(button);
    names_->setBounds(row_.withLeft(button.getRight() + kNamesGap).withHeight(kButtonHeight));
}

} // namespace synth::ui
