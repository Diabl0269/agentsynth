#include "FrameStrip.h"
#include "Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReorderDrag/ReorderLiftLook.h"
#include "UI/Layout/ReorderDrag/ViewportDragScroll.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {
constexpr double kSlideMs = 160.0;
constexpr float kCorner = 4.0f;
} // namespace

// The row inside the viewport: paints the thumbnails and carries the reorder drag.
class FrameStrip::Content final : public juce::Component {
public:
    explicit Content(FrameStrip& strip)
        : strip_(strip) {
        setMouseClickGrabsKeyboardFocus(false);
    }

    void paint(juce::Graphics& g) override {
        const int lifted = drag.animator().isLifted() ? drag.animator().getDraggedKey() : -1;
        for (int i = 0; i < (int)strip_.frames_.size(); ++i)
            if (i != lifted)
                paintFrame(g, i, 0.0f);
        if (lifted >= 0 && lifted < (int)strip_.frames_.size())
            paintFrame(g, lifted, drag.animator().getLift());
    }

    void mouseDown(const juce::MouseEvent& e) override {
        strip_.grabKeyboardFocus();
        const int frame = frameAt(e.x);
        if (frame < 0)
            return;
        strip_.pressing_ = true;
        if (strip_.onSelect)
            strip_.onSelect(frame);
        strip_.pressing_ = false;
        if (e.mods.isPopupMenu())
            return;
        drag.begin(slots(), frame, (float)e.x - restingStart(frame), (float)e.x);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (drag.dragTo(drag.follow(*this, e, viewport_drag_scroll::Axis::Horizontal)))
            repaint();
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (drag.end() != ReorderDragSession::End::Commit)
            return;
        const int from = drag.animator().getDraggedKey();
        const int to = drag.animator().getInsertionIndex();
        const float dropped = drag.animator().getDraggedStart();
        drag.discard();
        strip_.dropping_ = true;
        if (from != to && strip_.onMove)
            strip_.onMove(from, to);
        strip_.dropping_ = false;
        drag.settleInto(slots(), to, dropped);
        repaint();
    }

    int frameAt(int x) const {
        for (int i = 0; i < (int)strip_.frames_.size(); ++i)
            if ((float)x >= restingStart(i) && (float)x < restingStart(i) + kThumbWidth)
                return i;
        return -1;
    }
    std::vector<ReorderDragAnimator::Slot> slots() const {
        std::vector<ReorderDragAnimator::Slot> all;
        for (int i = 0; i < (int)strip_.frames_.size(); ++i)
            all.push_back({restingStart(i), (float)kThumbWidth});
        return all;
    }

    ReorderDragSession drag{*this, [this] { repaint(); }};

private:
    void paintFrame(juce::Graphics& g, int index, float lift) {
        const auto& c = theme::themeOf(*this).colors;
        const auto box =
            juce::Rectangle<float>(strip_.drawnStart(index), 0.0f, (float)kThumbWidth, (float)getHeight()).reduced(1);
        const bool chosen = index == strip_.selected_;
        g.setColour(c.bg0);
        g.fillRoundedRectangle(box, kCorner);
        paintReorderLift(g, box, lift, c.bg0, c.accent);
        g.setColour(c.accent.withAlpha(chosen ? 1.0f : 0.55f));
        g.strokePath(FrameThumbs::path(strip_.thumbs_.of(strip_.frames_[(size_t)index]), box.reduced(6.0f, 7.0f)),
                     juce::PathStrokeType(1.5f));
        g.setColour(chosen ? c.accent : theme::controlEdge(c, c.bg0));
        g.drawRoundedRectangle(chosen ? box : box.reduced(0.5f), kCorner, chosen ? 1.5f : 1.0f);
    }

    FrameStrip& strip_;
};

FrameStrip::FrameStrip()
    : content_(std::make_unique<Content>(*this))
    , add_("Add a frame", boxGlyphPath(BoxGlyph::plus)) {
    setComponentID("formulaFrames");
    setTitle("Frames");
    setTooltip("The frames of the table. Click one to draw it, drag to move it. With the keys here: arrows choose, "
               "Option+arrows move, Cmd+D copies, Delete removes");
    setWantsKeyboardFocus(true);
    view_.setViewedComponent(content_.get(), false);
    view_.setScrollBarsShown(false, true);
    view_.setScrollBarThickness(6);
    view_.setWantsKeyboardFocus(false);
    addAndMakeVisible(view_);
    content_->addAndMakeVisible(add_);
    add_.setComponentID("formulaAddFrame");
    setButtonTooltip(add_, "Copy this frame to a new one after it. A sound file dropped here adds its waves");
    add_.onClick = [this] {
        if (onDuplicate)
            onDuplicate();
    };
}

FrameStrip::~FrameStrip() { slide_.stop(vblank_); }

float FrameStrip::drawnStart(int index) const {
    const auto& animator = content_->drag.animator();
    if (animator.isReordering())
        return animator.isLifted() && index == animator.getDraggedKey() ? animator.getDraggedStart()
                                                                        : animator.getLayoutStart(index);
    return starts_[(size_t)index];
}

ReorderDragSession& FrameStrip::getDragForTest() { return content_->drag; }

juce::Rectangle<int> FrameStrip::getFrameBounds(int frame) const {
    return getLocalArea(content_.get(), juce::Rectangle<float>(drawnStart(frame), 0.0f, (float)kThumbWidth,
                                                               (float)content_->getHeight())
                                            .toNearestInt());
}

void FrameStrip::setFrames(std::vector<wavetable::FramePtr> frames, int selected) {
    const bool sameFrames = frames == frames_;
    if (sameFrames && selected == selected_)
        return;
    const auto before = std::move(frames_);
    auto startsBefore = starts_;
    frames_ = std::move(frames);
    selected_ = selected;
    thumbs_.keepOnly(frames_);
    if (!sameFrames) {
        // Each frame starts from where it (or an equal one) stood; a new one comes out of its left neighbour.
        from_.clear();
        for (size_t i = 0; i < frames_.size(); ++i) {
            float start = before.size() == frames_.size() ? startsBefore[i] : i > 0 ? from_[i - 1] : 0.0f;
            start = juce::jmax(0.0f, start);
            for (size_t k = 0; k < before.size() && k < startsBefore.size(); ++k)
                if (before[k] == frames_[i] && startsBefore[k] >= 0.0f) {
                    start = std::exchange(startsBefore[k], -1.0f);
                    break;
                }
            from_.push_back(start);
        }
        starts_ = from_;
        const double ms = motionMs(kSlideMs, 0.0);
        const auto land = [this] {
            for (size_t i = 0; i < starts_.size(); ++i)
                starts_[i] = restingStart((int)i);
            placeAll();
        };
        if (ms <= 0.0 || !isShowing() || dropping_ || before.empty()) {
            slide_.stop(vblank_);
            land();
        } else {
            slide_.start(
                vblank_, ms, easeOutCubic,
                [this](float t) {
                    for (size_t i = 0; i < starts_.size(); ++i)
                        starts_[i] = lerp(from_[i], restingStart((int)i), t);
                    placeAll();
                },
                land);
        }
    }
    showSelected();
    content_->repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void FrameStrip::placeAll() {
    const int end = (int)restingStart((int)frames_.size());
    const int height = getHeight() - (end + kThumbWidth > getWidth() ? view_.getScrollBarThickness() + 2 : 0);
    content_->setSize(end + kThumbWidth, juce::jmax(1, height));
    const int addAt = starts_.empty() ? 0 : juce::roundToInt(starts_.back()) + kThumbWidth + kGap;
    add_.setBounds(addAt, 0, kThumbWidth, content_->getHeight());
    content_->repaint();
}

void FrameStrip::showSelected() {
    // The row never moves under a pointer that is pressing it.
    if (pressing_ || content_->drag.isReordering())
        return;
    const int x = (int)restingStart(selected_);
    const int left = view_.getViewPositionX();
    if (x < left)
        view_.setViewPosition(x, 0);
    else if (x + kThumbWidth > left + view_.getWidth())
        view_.setViewPosition(x + kThumbWidth - view_.getWidth(), 0);
}

void FrameStrip::resized() {
    view_.setBounds(getLocalBounds());
    placeAll();
    showSelected();
}

void FrameStrip::paintOverChildren(juce::Graphics& g) {
    const auto& c = theme::themeOf(*this).colors;
    const auto box = getLocalArea(content_.get(), add_.getBounds()).toFloat().reduced(1.5f);
    juce::Path outline, dashed;
    outline.addRoundedRectangle(box, kCorner);
    const float dashes[] = {4.0f, 3.0f};
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(c.textMuted);
    g.fillPath(dashed);
    if (dropGlow_.value() > 0.0f) {
        g.setColour(c.accent.withMultipliedAlpha(dropGlow_.value()));
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), kCorner, 2.0f);
    }
    paintFocusRing(g, getLocalBounds().toFloat(), *this, kCorner);
}

bool FrameStrip::keyPressed(const juce::KeyPress& key) {
    const int last = (int)frames_.size() - 1;
    const auto mods = key.getModifiers();
    const int side = key.getKeyCode() == juce::KeyPress::leftKey    ? -1
                     : key.getKeyCode() == juce::KeyPress::rightKey ? 1
                                                                    : 0;
    const auto select = [this](int frame) {
        if (frame != selected_ && onSelect)
            onSelect(frame);
    };
    if (side != 0 && mods.isAltDown()) {
        if (juce::isPositiveAndNotGreaterThan(selected_ + side, last) && onMove)
            onMove(selected_, selected_ + side);
    } else if (side != 0) {
        select(juce::jlimit(0, last, selected_ + side));
    } else if (key == juce::KeyPress::homeKey) {
        select(0);
    } else if (key == juce::KeyPress::endKey) {
        select(last);
    } else if (key == juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0)) {
        if (onDuplicate)
            onDuplicate();
    } else if (key == juce::KeyPress::backspaceKey || key == juce::KeyPress::deleteKey) {
        if (onRemove)
            onRemove();
    } else {
        return false;
    }
    return true;
}

juce::String FrameStrip::getAccessibilityValueText() const {
    return "Frame " + juce::String(selected_ + 1) + " of " + juce::String((int)frames_.size());
}

std::unique_ptr<juce::AccessibilityHandler> FrameStrip::createAccessibilityHandler() {
    return makeValueTextHandler(*this, [this] { return getAccessibilityValueText(); });
}

bool FrameStrip::isInterestedInFileDrag(const juce::StringArray& files) {
    return files.size() == 1 && WavetableOscillatorModule::isSupportedWavetableFile(juce::File(files[0]));
}

void FrameStrip::filesDropped(const juce::StringArray& files, int, int) {
    dropGlow_.setShown(false);
    if (onDropSound)
        onDropSound(juce::File(files[0]));
}

} // namespace synth::ui
