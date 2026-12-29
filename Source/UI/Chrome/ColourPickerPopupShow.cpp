#include "UI/Chrome/ColourPickerFields.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/PopupHost.h"

namespace synth::ui {

/** Watches the selector's sliders for the two moves the colour follows directly. The slider handles the event before
 *  its listeners, so the selector already holds the new colour here. */
class ColourPickerPopup::SliderDrags : public juce::MouseListener {
public:
    explicit SliderDrags(ColourPickerPopup& owner)
        : owner_(owner) {}
    void mouseDrag(const juce::MouseEvent& e) override {
        if (e.mouseWasDraggedSinceMouseDown())
            owner_.previewSliderDrag();
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {
        owner_.previewSliderDrag();
    }

private:
    ColourPickerPopup& owner_;
};

ColourPickerPopup::ColourPickerPopup(juce::Colour initial, juce::PropertiesFile* props,
                                     std::function<void(juce::Colour)> onPreview,
                                     std::function<void(juce::Colour)> onCommit)
    : props_(props)
    , favourites_(loadFavouriteColours(props))
    , onPreview_(std::move(onPreview))
    , onCommit_(std::move(onCommit))
    , lastColour_(initial)
    , initial_(initial) {
    setComponentID("colourPickerPopup");

    addAndMakeVisible(selector_);
    selector_.setCurrentColour(initial, juce::dontSendNotification);
    selector_.addChangeListener(this);
    nameSelectorSliders();
    sliderDrags_ = std::make_unique<SliderDrags>(*this);
    for (auto* child : selector_.getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child))
            slider->addMouseListener(sliderDrags_.get(), false);

    hsb_ = std::make_unique<Hsb>();
    saturationBrightness_ = std::make_unique<SaturationBrightnessField>();
    hueBar_ = std::make_unique<HueBar>();
    addAndMakeVisible(*saturationBrightness_);
    addAndMakeVisible(*hueBar_);
    saturationBrightness_->setExplicitFocusOrder(1);
    hueBar_->setExplicitFocusOrder(2);
    const auto edit = [this](const Hsb& hsb, bool dragged) { applyFieldEdit(hsb, dragged); };
    saturationBrightness_->onChange = edit;
    hueBar_->onChange = edit;
    followColour(initial);

    addAndMakeVisible(addFavouriteButton_);
    addFavouriteButton_.setComponentID("colourPickerAddFavourite");
    addFavouriteButton_.setButtonText(juce::CharPointer_UTF8("\xE2\x98\x85")); // filled star
    addFavouriteButton_.setTitle("Add to favourites");
    addFavouriteButton_.setTooltip("Add the current colour to favourites");
    addFavouriteButton_.onClick = [this] {
        addFavourite(favourites_, lastColour_);
        saveFavouriteColours(props_, favourites_);
        rebuildFavouriteButtons();
    };

    rebuildFavouriteButtons();
    setSize(280, kFieldsHeight + 112 + kFavouritesAreaHeight);
}

ColourPickerPopup::~ColourPickerPopup() {
    selector_.removeChangeListener(this);
    commitOnce(); // the callout closing (or this component being torn down any other way)
                  // is the ONE close event — fire the deferred commit here if it never fired.
    if (onClosed)
        onClosed();
}

void ColourPickerPopup::resized() {
    auto bounds = getLocalBounds();
    auto favArea = bounds.removeFromBottom(kFavouritesAreaHeight);
    auto fields = bounds.removeFromTop(kFieldsHeight).reduced(kFieldsMargin, kFieldsMargin);
    hueBar_->setBounds(fields.removeFromRight(kHueBarWidth));
    fields.removeFromRight(kFieldsMargin);
    saturationBrightness_->setBounds(fields);
    // The selector lays itself out for a taller box than it needs when it has no colour square: it keeps the
    // tall height so its colour swatch and sliders get their full rows, and the part past the bottom is clipped.
    selector_.setBounds(0, kFieldsHeight, getWidth(), kSelectorHeight);

    addFavouriteButton_.setBounds(favArea.removeFromLeft(kSwatchSize).reduced(2));
    layoutFavouriteButtons(favArea);
}

void ColourPickerPopup::followColour(juce::Colour colour) {
    if (colour != hsb_->toColour()) {
        const auto next = Hsb::fromColour(colour);
        const bool hueless = next.saturation < 0.002f || next.brightness < 0.002f;
        *hsb_ = next;
        if (hueless)
            hsb_->hue = hueKept_;
    }
    hueKept_ = hsb_->hue;
    saturationBrightness_->setHsb(*hsb_);
    hueBar_->setHsb(*hsb_);
}

void ColourPickerPopup::applyFieldEdit(const Hsb& hsb, bool dragged) {
    *hsb_ = hsb;
    hueKept_ = hsb_->hue;
    saturationBrightness_->setHsb(*hsb_);
    hueBar_->setHsb(*hsb_);
    const auto colour = hsb_->toColour();
    selector_.setCurrentColour(colour, juce::dontSendNotification);
    previewNow(colour, dragged);
}

void ColourPickerPopup::previewNow(juce::Colour c, bool dragged) {
    const ColourPick pick(dragged ? ColourPick::Kind::Drag : ColourPick::Kind::Pick);
    lastColour_ = c;
    if (onPreview_)
        onPreview_(lastColour_);
}

void ColourPickerPopup::commitOnce() {
    if (committed_)
        return;
    committed_ = true;
    // Reconcile with the selector's OWN current colour before reading lastColour_. The
    // selector's displayed state (header swatch + R/G/B/hex fields) is updated synchronously
    // inside juce::ColourSelector::setCurrentColour, before it even queues its change
    // broadcast — but a real slider drag or hex-field edit reaches OUR previewNow() only once
    // that broadcast is asynchronously dispatched (juce::Slider commits a drag/text edit with
    // sendNotificationSync on the SLIDER, yet ColourSelector::changeColour() forwards it to
    // setCurrentColour with the default, ASYNC notification). If this popup is torn down
    // between "the user finishes an edit" and "that broadcast reaches us" — e.g. the same
    // click that commits a hex-field edit via focus-loss is also the click that dismisses the
    // juce::CallOutBox — lastColour_ is still one edit stale, and the committed colour would
    // silently differ from the value the header/fields last showed (the reported bug: picker
    // shows 9600FF, applied track colour is whatever was picked before it). previewNow() here
    // is idempotent when there is nothing to reconcile (every consumer's preview write is a
    // no-op on an unchanged colour, e.g. TimelineDoc::setTrackColour), so this is safe to run
    // unconditionally rather than only in the race.
    // The owners put the old colour back and then record the picked one; inside a pick each surface keeps going
    // from the colour it is drawn in, so neither write shows.
    const ColourPick pick(ColourPick::Kind::Pick);
    previewNow(selector_.getCurrentColour(), false);
    if (onCommit_)
        onCommit_(lastColour_);
}

juce::MouseListener& ColourPickerPopup::sliderListenerForTest() { return *sliderDrags_; }

void ColourPickerPopup::previewSliderDrag() {
    const auto colour = selector_.getCurrentColour();
    if (colour == lastColour_)
        return;
    followColour(colour);
    previewNow(colour, true);
}

void ColourPickerPopup::show(juce::Rectangle<int> screenArea, juce::Colour initial, juce::PropertiesFile* props,
                             std::function<void(juce::Colour)> onPreview, std::function<void(juce::Colour)> onCommit) {
    auto popup = std::make_unique<ColourPickerPopup>(initial, props, std::move(onPreview), std::move(onCommit));
    launchPopover(std::move(popup), screenArea, nullptr);
}

void ColourPickerPopup::show(std::unique_ptr<juce::Component> popup, juce::Rectangle<int> screenArea,
                             juce::Component& anchor) {
    if (popup != nullptr)
        launchPopover(std::move(popup), screenArea, &anchor);
}

} // namespace synth::ui
