// SampleRegionHandle.cpp -- placing, painting, hit testing, the drag (with the zero-crossing settle), the keys and the
// typed value.
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "SampleRegionHandleSync.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include "UI/Layout/NonModalLabel.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {

constexpr float kLineWidth = 1.5f;
constexpr float kLitLineWidth = 2.5f;
constexpr double kSettleSeconds = 0.02;

} // namespace

SampleRegionHandle::SampleRegionHandle(Edge edge, SamplerModule& sampler, juce::RangedAudioParameter& param)
    : FineDragSlider(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox)
    , edge_(edge)
    , sampler_(sampler)
    , param_(param)
    , caption_({}, param.getName(100)) {
    setComponentID(param.getName(100));
    setTitle(param.getName(100));
    setTooltip(juce::String(edge == Edge::Start ? "Start: where playback begins." : "End: where playback stops.") +
               " Drag it (" + platformCommandKeyName() + " places it freely) or use the arrow keys.");
    setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    setWantsKeyboardFocus(true);
    attachment_ = std::make_unique<juce::SliderParameterAttachment>(param, *this);
    synth::ui::glideOnRestore(*this, restoreGlideKey(sampler, param), [this](double) { syncPosition(); });
}

SampleRegionHandle::~SampleRegionHandle() {
    closeValueEditor();
    attachment_.reset();
}

void SampleRegionHandle::setTrack(juce::Rectangle<int> track) {
    track_ = track;
    syncPosition();
}

float SampleRegionHandle::xFor(double proportion) const noexcept {
    return (float)track_.getX() + (float)(juce::jlimit(0.0, 1.0, proportion) * juce::jmax(0, track_.getWidth() - 1));
}

float SampleRegionHandle::lineX() const { return xFor(drawnProportionOf(const_cast<SampleRegionHandle&>(*this))); }

void syncSampleRegionHandle(juce::Slider& slider) {
    if (auto* handle = dynamic_cast<SampleRegionHandle*>(&slider))
        handle->syncPosition();
}

void SampleRegionHandle::syncPosition() {
    if (track_.isEmpty())
        return;
    const int x = juce::roundToInt(lineX());
    const int left = edge_ == Edge::Start ? x - kLineReach : x - kFlagWidth;
    const juce::Rectangle<int> bounds(left, track_.getY(), kLineReach + kFlagWidth + 1, track_.getHeight());
    if (bounds == getBounds())
        return;
    setBounds(bounds);
    repaint();
    if (onMoved)
        onMoved();
}

juce::Point<float> SampleRegionHandle::landingPoint() const {
    const float x = lineX() - (float)getX() + 0.5f;
    const float y = edge_ == Edge::Start ? (float)kFlagHeight + 7.0f : (float)(getHeight() - kFlagHeight) - 7.0f;
    return {x, y};
}

std::optional<SampleRegionHandle::Edge> SampleRegionHandle::pickHandle(juce::Point<float> point, float startX,
                                                                       float endX, float trackHeight) {
    const bool inStartFlag = point.y >= 0.0f && point.y <= (float)kFlagHeight && point.x >= startX - 1.0f &&
                             point.x <= startX + (float)kFlagWidth;
    if (inStartFlag)
        return Edge::Start;
    const bool inEndFlag = point.y >= trackHeight - (float)kFlagHeight && point.y <= trackHeight &&
                           point.x >= endX - (float)kFlagWidth && point.x <= endX + 1.0f;
    if (inEndFlag)
        return Edge::End;
    if (std::abs(startX - endX) <= 2.0f * (float)kLineReach)
        return std::nullopt;
    if (std::abs(point.x - startX) <= (float)kLineReach)
        return Edge::Start;
    if (std::abs(point.x - endX) <= (float)kLineReach)
        return Edge::End;
    return std::nullopt;
}

bool SampleRegionHandle::hitTest(int x, int y) {
    if (partner_ == nullptr)
        return false;
    const auto point = juce::Point<int>(x, y).toFloat() + getPosition().toFloat() - track_.getPosition().toFloat();
    const float own = lineX() - (float)track_.getX();
    const float other = partner_->lineX() - (float)track_.getX();
    const float startX = edge_ == Edge::Start ? own : other;
    const float endX = edge_ == Edge::Start ? other : own;
    return pickHandle(point, startX, endX, (float)track_.getHeight()) == edge_;
}

double SampleRegionHandle::settleOnZeroCrossing(const synth::sampler::SampleData& sample, double proportion) {
    const int frames = sample.audio.getNumSamples();
    if (frames < 2 || proportion <= 0.0 || proportion >= 1.0)
        return proportion;
    const auto mixed = [&sample](int i) {
        float sum = 0.0f;
        for (int ch = 0; ch < sample.audio.getNumChannels(); ++ch)
            sum += sample.audio.getSample(ch, i);
        return sum;
    };
    const int centre = juce::roundToInt(proportion * (frames - 1));
    const int reach = (int)(sample.sourceSampleRate * kSettleSeconds);
    for (int step = 0; step <= reach; ++step)
        for (const int i : {centre - step, centre + step}) {
            if (i < 1 || i >= frames)
                continue;
            const float a = mixed(i - 1), b = mixed(i);
            if (b == 0.0f || (a < 0.0f) != (b < 0.0f))
                return (double)(std::abs(a) < std::abs(b) ? i - 1 : i) / (double)(frames - 1);
        }
    return proportion;
}

double SampleRegionHandle::clampToPartner(double value) const {
    const double other = partner_ != nullptr ? partner_->getValue() : (edge_ == Edge::Start ? 1.0 : 0.0);
    return edge_ == Edge::Start ? juce::jlimit(0.0, other, value) : juce::jlimit(other, 1.0, value);
}

void SampleRegionHandle::setAsOneGesture(double value) {
    if (value == getValue() || (refusesEdit && refusesEdit()))
        return;
    juce::Slider::ScopedDragNotification gesture(*this);
    setValue(value, juce::sendNotificationSync);
}

void SampleRegionHandle::valueChanged() {
    RestoreGlidingSlider::valueChanged();
    syncPosition();
}

bool SampleRegionHandle::keyPressed(const juce::KeyPress& key) {
    if (cancelModDotOnEscape(key))
        return true;
    if (key == juce::KeyPress::escapeKey && drag_.has_value()) {
        cancelDrag();
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) {
        setAsOneGesture(clampToPartner(getDoubleClickReturnValue()));
        return true;
    }
    if (key == juce::KeyPress::returnKey) {
        openValueEditor();
        return true;
    }
    auto target = valueForKey(*this, key);
    if (target.has_value())
        target = clampToPartner(*target);
    return applyKeyTarget(*this, target);
}

juce::Label* SampleRegionHandle::getValueEditor() const noexcept { return editor_.get(); }

void SampleRegionHandle::openValueEditor() {
    auto* parent = getParentComponent();
    if (parent == nullptr || (refusesEdit && refusesEdit()))
        return;
    editor_ = std::make_unique<NonModalLabel>();
    editor_->setTitle(param_.getName(100) + " value");
    editor_->setJustificationType(juce::Justification::centred);
    const auto& colors = synth::theme::themeOf(*this).colors;
    editor_->setColour(juce::Label::backgroundColourId, colors.bg1);
    editor_->setColour(juce::Label::backgroundWhenEditingColourId, colors.bg1);
    parent->addAndMakeVisible(*editor_);
    const int width = 56, height = 20;
    const int x = juce::jlimit(track_.getX(), track_.getRight() - width, juce::roundToInt(lineX()) - width / 2);
    editor_->setBounds(x, track_.getCentreY() - height / 2, width, height);
    editor_->setText(param_.getCurrentValueAsText(), juce::dontSendNotification);
    editor_->onTextChange = [this] {
        const float norm = param_.getValueForText(editor_->getText());
        setAsOneGesture(clampToPartner(param_.convertFrom0to1(norm)));
    };
    editor_->onEditorHide = [safe = juce::Component::SafePointer<SampleRegionHandle>(this)] {
        // Asked now, while the editor still holds them: by the next turn it is gone and the keys with it.
        const bool hadKeys = safe != nullptr && safe->editor_ != nullptr && safe->editor_->hasKeyboardFocus(true);
        juce::MessageManager::callAsync([safe, hadKeys] {
            if (safe != nullptr)
                safe->closeValueEditor(hadKeys);
        });
    };
    editor_->showEditor();
}

void SampleRegionHandle::closeValueEditor(bool hadKeys) {
    if (editor_ == nullptr)
        return;
    hadKeys = hadKeys || editor_->hasKeyboardFocus(true);
    editor_->onEditorHide = nullptr;
    editor_.reset();
    if (hadKeys && isShowing())
        grabKeyboardFocus();
}

void SampleRegionHandle::cancelDrag() {
    setValue(dragStartValue_, juce::sendNotificationSync);
    drag_.reset(); // the rest of the press finds no drag and does nothing
    repaint();
}

void SampleRegionHandle::mouseDown(const juce::MouseEvent& e) {
    if (claimMouseDown(e) || e.mods.isPopupMenu() || (refusesEdit && refusesEdit()))
        return;
    const auto pointer = e.position + getPosition().toFloat(); // before landing: a glide in progress moves the handle
    landGlide();
    dragStartValue_ = getValue();
    fine_.begin(pointer);
    grabOffset_ = pointer.x - lineX();
    drag_.emplace(*this);
    repaint();
}

void SampleRegionHandle::mouseDrag(const juce::MouseEvent& e) {
    if (forwardClaimed(e, 1) || !drag_.has_value())
        return;
    const float pointer = fine_.advance(e.withNewPosition(e.position + getPosition().toFloat())).x;
    const float x = pointer - grabOffset_ - (float)track_.getX();
    double value = clampToPartner((double)x / (double)juce::jmax(1, track_.getWidth() - 1));
    if (!e.mods.isCommandDown())
        if (auto sample = sampler_.getSample())
            value = clampToPartner(settleOnZeroCrossing(*sample, value));
    setValue(value, juce::sendNotificationSync);
}

void SampleRegionHandle::mouseUp(const juce::MouseEvent& e) {
    if (forwardClaimed(e, 2))
        return;
    drag_.reset();
    repaint();
}

void SampleRegionHandle::mouseDoubleClick(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || modDotClaimedLastPress())
        return;
    drag_.reset();
    setAsOneGesture(clampToPartner(getDoubleClickReturnValue()));
}

void SampleRegionHandle::mouseEnter(const juce::MouseEvent&) {
    notifyHover(true);
    repaint();
}

void SampleRegionHandle::mouseExit(const juce::MouseEvent&) {
    notifyHover(false);
    repaint();
}

void SampleRegionHandle::focusGained(FocusChangeType) { repaint(); }

void SampleRegionHandle::focusLost(FocusChangeType) { repaint(); }

void SampleRegionHandle::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const bool lit = isMouseOverOrDragging() || showsFocusRing(*this);
    const float x = lineX() - (float)getX() + 0.5f;
    const float height = (float)getHeight();
    const float width = lit ? kLitLineWidth : kLineWidth;

    g.setColour(colors.textPrimary);
    g.fillRect(x - width * 0.5f, 0.0f, width, height);
    juce::Path flag;
    if (edge_ == Edge::Start)
        flag.addTriangle(x, 0.0f, x + (float)kFlagWidth, (float)kFlagHeight * 0.5f, x, (float)kFlagHeight);
    else
        flag.addTriangle(x, height - (float)kFlagHeight, x - (float)kFlagWidth, height - (float)kFlagHeight * 0.5f, x,
                         height);
    g.fillPath(flag);
    paintFocusRing(g, getLocalBounds().toFloat(), *this);
}

void SampleRegionHandle::paintModulatedLine(juce::Graphics& g, juce::Rectangle<int> track, float x,
                                            juce::Colour colour) {
    const float dashes[] = {4.0f, 3.0f};
    g.setColour(colour);
    g.drawDashedLine({x + 0.5f, (float)track.getY(), x + 0.5f, (float)track.getBottom()}, dashes, 2, 1.5f);
}

PastEndNotice::PastEndNotice() {
    setTitle("No sound: Start is past End");
    setInterceptsMouseClicks(false, false);
}

void PastEndNotice::setCrossed(bool crossed) {
    if (crossed) {
        stopTimer();
        show(true);
    } else if (fade_.isShown() && !isTimerRunning()) {
        startTimer(kHoldMs);
    }
}

void PastEndNotice::dismiss() {
    stopTimer();
    show(false);
}

void PastEndNotice::setTrack(juce::Rectangle<int> track) {
    setBounds(track.withSizeKeepingCentre(juce::jmin(230, track.getWidth()), 20));
}

void PastEndNotice::timerCallback() {
    stopTimer();
    show(false);
}

void PastEndNotice::show(bool shown) {
    if (prefersReducedMotion())
        fade_.snapTo(shown);
    else
        fade_.setShown(shown);
}

void PastEndNotice::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.setColour(colors.bg1.withAlpha(0.92f));
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
    g.setColour(colors.textPrimary);
    g.setFont(12.0f);
    g.drawText(getTitle(), getLocalBounds(), juce::Justification::centred, false);
}

} // namespace synth::ui
