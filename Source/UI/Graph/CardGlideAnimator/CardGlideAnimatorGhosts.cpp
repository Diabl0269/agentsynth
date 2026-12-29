// CardGlideAnimatorGhosts.cpp
//
// Delete and undo animation for canvas cards (docs/layout/animation.md "Delete and undo animation"). The model change
// is already final and synchronous; this is a paint-only layer on top of the same overlay the glide uses:
//   exit  - a card the mutation removed was snapshotted beforehand (noteExit) and shrinks toward its centre;
//   enter - a card an undo/redo created is hidden, then grows back from its centre and gets a fading accent outline.
// The phases (ExitEnterTimeline.h) run one after another, so the cards that moved close the gap only after the exit,
// and make room before the grow: no frame shows two cards overlapping.

#include "CardGlideAnimator.h"

#include "UI/Graph/CardOutline.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"

#include <algorithm>

bool CardGlideAnimator::canAnimate() const { return forceAnimate_ || (hooks_.canAnimate && hooks_.canAnimate()); }

void CardGlideAnimator::noteExit(juce::Component* comp, uint32_t nodeUid) {
    if (depth_ == 0 || comp == nullptr || nodeUid == 0 || !canAnimate() || !comp->isVisible() ||
        comp->getBounds().isEmpty() || !comp->getBounds().intersects(card_glide_detail::visibleCanvasArea(*comp)))
        return;
    if (std::any_of(candidates_.begin(), candidates_.end(),
                    [nodeUid](const Candidate& c) { return c.nodeUid == nodeUid; }))
        return;
    const float scale = hooks_.snapshotScale ? hooks_.snapshotScale() : 1.0f;
    candidates_.push_back({comp, nodeUid, comp->getBounds(), snapshotOf(*comp, scale)});
}

void CardGlideAnimator::noteEnter(juce::Component* comp, uint32_t nodeUid) {
    if (depth_ == 0 || comp == nullptr || nodeUid == 0 || !canAnimate())
        return;
    enterRequests_.emplace_back(comp, nodeUid);
}

// A card that grows in is hidden and drawn from its picture, scaled about its centre, until the grow phase ends.
void CardGlideAnimator::addEnterItem(juce::Component& comp, uint32_t nodeUid, float snapshotScale) {
    Item item;
    item.kind = Kind::Enter;
    item.comp = &comp;
    item.nodeUid = nodeUid;
    item.from = item.to = comp.getBounds();
    item.savedAlpha = comp.getAlpha();
    item.snapshot = snapshotOf(comp, snapshotScale);
    synth::ui::ZoomFrozenCachedImage::setAlphaKeepingPicture(comp, 0.0f);
    items_.push_back(std::move(item));
}

// The cards noteEnter asked for: each that is still on the canvas and in view grows in.
bool CardGlideAnimator::armRequestedEnters(float snapshotScale) {
    bool any = false;
    for (const auto& [ptr, nodeUid] : enterRequests_) {
        auto* comp = ptr.getComponent();
        if (comp == nullptr || !comp->isVisible() || comp->getBounds().isEmpty() || comp->isMouseButtonDown(true) ||
            !comp->getBounds().intersects(card_glide_detail::visibleCanvasArea(*comp)))
            continue;
        const auto uid = nodeUid;
        if (std::any_of(items_.begin(), items_.end(),
                        [uid](const Item& it) { return it.kind == Kind::Enter && it.nodeUid == uid; }))
            continue;
        addEnterItem(*comp, nodeUid, snapshotScale);
        if (const auto from = enterFrom_.find(nodeUid); from != enterFrom_.end())
            items_.back().via = from->second;
        any = true;
    }
    return any;
}

// A restore only tears the cards down when it frees a node, so this is where a card it removes can still be
// pictured; a parameter-only undo, or one that only moves cards, never gets here and pictures nothing. Snapshotting
// every card when the Scope opened made each such undo stall for the length of a full repaint of every card on screen.
void CardGlideAnimator::noteExitsBeforeTeardown() {
    if (depth_ == 0 || !restoring_ || !hooks_.cards)
        return;
    for (const auto& e : hooks_.cards())
        noteExit(e.comp, e.nodeUid);
}

// A card a restore hid without tearing it down (it is still alive, so noteExitsBeforeTeardown never saw it) is
// pictured now, from where it stood when the Scope opened.
void CardGlideAnimator::noteRestoreExits(const std::vector<Entry>& now) {
    const float scale = hooks_.snapshotScale ? hooks_.snapshotScale() : 1.0f;
    for (const auto& c : before_) {
        auto* comp = c.comp.getComponent();
        // A macro card that is only hidden (its macro expanded) stays; one that is removed was pictured by noteExit.
        if (comp == nullptr || c.nodeUid == 0 || isMacroKey(c.nodeUid) ||
            !c.bounds.intersects(card_glide_detail::visibleCanvasArea(*comp)))
            continue;
        const bool known = std::any_of(candidates_.begin(), candidates_.end(),
                                       [&c](const Candidate& cand) { return cand.nodeUid == c.nodeUid; });
        const bool survives = std::any_of(now.begin(), now.end(), [&c](const Entry& e) {
            return e.nodeUid == c.nodeUid && e.comp != nullptr && e.comp->isVisible();
        });
        if (!known && !survives)
            candidates_.push_back({comp, c.nodeUid, c.bounds, snapshotOf(*comp, scale)});
    }
}

// The card's own raster (ZoomFrozenCachedImage) is a full picture of it at the canvas zoom, so taking it costs nothing;
// only a card with none (never painted, or resized since) is rendered. The raster can be one paint stale where the
// card invalidated it since, which a shrinking or growing ghost does not show.
juce::Image CardGlideAnimator::snapshotOf(juce::Component& comp, float scale) {
    ++snapshotCount_;
    if (auto* cache = dynamic_cast<synth::ui::ZoomFrozenCachedImage*>(comp.getCachedComponentImage()))
        if (auto raster = cache->lastRaster(); raster.isValid())
            return raster;
    ++renderedSnapshotCount_;
    return comp.createComponentSnapshot(comp.getLocalBounds(), true, scale);
}

bool CardGlideAnimator::hasMoveItems() const noexcept {
    return std::any_of(items_.begin(), items_.end(), [](const Item& it) { return it.kind == Kind::Move; });
}

// How far an Exit ghost has shrunk: an interrupted one resumes from where it was drawn, so its own share of the new
// exit phase covers only what was left.
float CardGlideAnimator::exitProgress(const Item& item) const noexcept {
    return item.exitStart + (1.0f - item.exitStart) * frame_.exit;
}

// Ends the ghosts of an earlier animation before a new one is armed. A card that was still shrinking keeps shrinking
// from the size it was drawn at (it joins the new exit phase); a grown-back card lands live at once.
void CardGlideAnimator::landGhosts() noexcept {
    for (auto& item : items_) {
        if (item.kind == Kind::Enter)
            if (auto* comp = item.comp.getComponent(); comp != nullptr && comp->getAlpha() == 0.0f)
                synth::ui::ZoomFrozenCachedImage::setAlphaKeepingPicture(*comp, item.savedAlpha);
        if (item.kind == Kind::Exit && phased_)
            item.exitStart = exitProgress(item);
    }
    items_.erase(std::remove_if(items_.begin(), items_.end(),
                                [](const Item& it) {
                                    return it.kind == Kind::Enter || (it.kind == Kind::Exit && it.exitStart >= 1.0f);
                                }),
                 items_.end());
}

// A card still gliding when a fold takes it (a second Cmd+Z mid-glide folds the macro it was gliding in) loses its
// glide too: the fold starts from where the glide drew it (snapshotFoldState), and drawing both would show it twice.
void CardGlideAnimator::dropGhostsFor(const std::vector<uint32_t>& nodeUids) {
    const auto listed = [&nodeUids](const Item& it) {
        return std::find(nodeUids.begin(), nodeUids.end(), it.nodeUid) != nodeUids.end();
    };
    for (auto& item : items_)
        if (listed(item) && item.kind != Kind::Exit)
            if (auto* comp = item.comp.getComponent(); comp != nullptr && comp->getAlpha() == 0.0f)
                synth::ui::ZoomFrozenCachedImage::setAlphaKeepingPicture(*comp, item.savedAlpha);
    items_.erase(std::remove_if(items_.begin(), items_.end(), listed), items_.end());
    timeline_.hasExit = exitGhostCount() > 0;
    timeline_.hasEnter = enterGhostCount() > 0;
}

// A carried Exit ghost whose card (or macro border) is back on the canvas, because the interrupting change was the undo
// of the delete, makes way for the grow-back that change arms.
void CardGlideAnimator::dropCarriedExitsThatReturn(const std::vector<Entry>& now) {
    const auto borders = hooks_.borders ? hooks_.borders() : std::vector<Border>();
    items_.erase(std::remove_if(items_.begin(), items_.end(),
                                [&](const Item& it) {
                                    if (it.kind != Kind::Exit)
                                        return false;
                                    if (it.border != nullptr)
                                        return std::any_of(borders.begin(), borders.end(), [&it](const Border& b) {
                                            return b.open && borderKey(b.key) == it.nodeUid;
                                        });
                                    return std::any_of(now.begin(), now.end(), [&it](const Entry& e) {
                                        return e.nodeUid == it.nodeUid && e.comp != nullptr && e.comp->isVisible();
                                    });
                                }),
                 items_.end());
}

// Whether a card or macro border that exits stands where a moving card lands, so the move has to wait for the
// shrink (a delete: the others close up into the space it frees). A macro border exits only with its macro, whose
// modules all went too, so it always blocks. A restore whose exits are all clear of every landing (the macro port card
// a take-out frees sits on the border, not where the module lands) slides at once instead of waiting 180 ms.
bool CardGlideAnimator::exitsBlockMoves() const {
    for (const auto& exit : items_) {
        if (exit.kind != Kind::Exit)
            continue;
        if (exit.border != nullptr)
            return true;
        for (const auto& move : items_)
            if (move.kind == Kind::Move && move.to.intersects(exit.from))
                return true;
    }
    return false;
}

bool CardGlideAnimator::armGhosts(const std::vector<Captured>& before, const std::vector<Entry>& now,
                                  float snapshotScale) {
    landGhosts();
    phased_ = false;
    bool anyExit = false, anyEnter = false;
    dropCarriedExitsThatReturn(now);
    for (const auto& item : items_)
        anyExit = anyExit || item.kind == Kind::Exit; // a ghost carried over keeps shrinking in the new exit phase
    if (restoring_)
        noteRestoreExits(now);

    for (auto& cand : candidates_) {
        const bool survives = std::any_of(now.begin(), now.end(), [&cand](const Entry& e) {
            return e.nodeUid == cand.nodeUid && e.comp != nullptr && e.comp->isVisible();
        });
        if (survives)
            continue;
        Item item;
        item.kind = Kind::Exit;
        item.nodeUid = cand.nodeUid;
        item.from = item.to = cand.rect;
        item.snapshot = cand.snapshot;
        if (restoring_)
            attachOrigin(item, now, hooks_.borders ? hooks_.borders() : std::vector<Border>());
        else
            origins_.erase(item.nodeUid); // a copy deleted by hand is no copy any more
        items_.push_back(std::move(item));
        anyExit = true;
    }

    if (restoring_) {
        for (const auto& e : now) {
            if (e.nodeUid == 0 || e.comp == nullptr || !e.comp->isVisible() || e.comp->getBounds().isEmpty() ||
                e.comp->isMouseButtonDown(true))
                continue;
            const bool existed = std::any_of(before.begin(), before.end(),
                                             [&e](const Captured& c) {
                                                 return c.comp.getComponent() == e.comp || c.nodeUid == e.nodeUid;
                                             }) ||
                                 preexistingMacros_.count(e.nodeUid) != 0; // a macro card that was only hidden
            if (existed || !e.comp->getBounds().intersects(card_glide_detail::visibleCanvasArea(*e.comp)))
                continue;
            addEnterItem(*e.comp, e.nodeUid, snapshotScale);
            attachOrigin(items_.back(), now, hooks_.borders ? hooks_.borders() : std::vector<Border>());
            anyEnter = true;
        }
    }
    anyEnter = armRequestedEnters(snapshotScale) || anyEnter;

    armBorderGhosts(now, anyExit, anyEnter);
    if (!anyExit && !anyEnter)
        return false;
    phased_ = true;
    reducedMotion_ = synth::ui::prefersReducedMotion();
    timeline_ = {};
    timeline_.hasExit = anyExit;
    timeline_.hasEnter = anyEnter;
    // Only what an undo or redo brings back is outlined; a card that is simply new lands with the bounce instead.
    timeline_.outline = restoring_;
    timeline_.bounce = !restoring_ && !reducedMotion_;
    timeline_.hasGap = hasMoveItems();
    timeline_.exitWithGap = restoring_ && anyExit && timeline_.hasGap && !exitsBlockMoves();
    // The timeline restarts at 0: cards still gliding go on from where they are drawn, not from where they began.
    for (auto& item : items_)
        if (item.kind == Kind::Move)
            item.from = currentRect(item).toNearestInt();
    frame_ = {};
    elapsedMs_ = 0.0;
    progress_ = 0.0f;
    return true;
}

double CardGlideAnimator::msUntilEntersGrown() const noexcept {
    if (!phased_ || !timeline_.hasEnter || timeline_.exitWithGap || items_.empty())
        return 0.0;
    return std::max(0.0, timeline_.grownAtMs() - elapsedMs_);
}

std::optional<synth::ui::ExitEnterTimeline::BorderSpan> CardGlideAnimator::borderSpan() const noexcept {
    if (!phased_ || items_.empty() || timeline_.together || (!timeline_.hasExit && !timeline_.hasEnter))
        return std::nullopt;
    return timeline_.borderSpan();
}

// Only before the first frame: a timeline already under way keeps its pace. Only the exit waits: cards that close the
// gap after it wait with it, and cards that slide from the first frame (exitWithGap: a take-out's module,
// CardGlideMacroTakeOutUndo) still do. The driver restarts with the longer total, so the VBlank and the test seams
// read the same timeline.
bool CardGlideAnimator::leadExitsBy(double ms) {
    if (!phased_ || !timeline_.hasExit || (timeline_.hasEnter && timeline_.exitWithGap) || elapsedMs_ > 0.0 ||
        ms <= 0.0 || items_.empty())
        return false;
    timeline_.leadMs = ms;
    startDriver();
    return true;
}

void CardGlideAnimator::applyTimelineAtMs(double elapsedMs) {
    if (!phased_)
        return;
    elapsedMs_ = elapsedMs;
    frame_ = timeline_.at(elapsedMs);
    progress_ = timeline_.hasGap ? frame_.gap : 0.0f;
    pruneItems();
    // An entered card goes live again the moment it has grown; only its outline remains.
    if (frame_.grown)
        for (auto& item : items_)
            if (item.kind == Kind::Enter && !item.grown) {
                item.grown = true;
                if (auto* comp = item.comp.getComponent(); comp != nullptr && comp->getAlpha() == 0.0f)
                    synth::ui::ZoomFrozenCachedImage::setAlphaKeepingPicture(*comp, item.savedAlpha);
            }
}

void CardGlideAnimator::paintGhost(juce::Graphics& g, const Item& item) const {
    using synth::ui::ExitEnterTimeline;
    if (item.border != nullptr) {
        const bool exiting = item.kind == Kind::Exit;
        const float progress = exiting ? exitProgress(item) : frame_.grow;
        if (item.grown || (!exiting && frame_.grow <= 0.0f))
            return;
        if (item.via && !reducedMotion_) { // the border travels with its cards
            juce::Graphics::ScopedSaveState state(g);
            const auto centre = viaRect(item, progress).getCentre() - item.to.toFloat().getCentre();
            g.addTransform(juce::AffineTransform::translation(centre.x, centre.y));
            paintBorder(g, *item.border, 1.0f - 0.2f * (exiting ? progress : 1.0f - progress),
                        exiting ? 1.0f - progress : progress);
            return;
        }
        paintBorder(g, *item.border, ExitEnterTimeline::ghostScale(progress, exiting, reducedMotion_),
                    ExitEnterTimeline::ghostAlpha(progress, exiting, reducedMotion_));
        return;
    }
    if (item.via && !reducedMotion_ && !item.snapshot.isNull() && !item.grown) {
        const bool exiting = item.kind == Kind::Exit;
        const float progress = exiting ? exitProgress(item) : frame_.grow;
        if (exiting || progress > 0.0f) {
            juce::Graphics::ScopedSaveState state(g);
            g.setOpacity(exiting ? 1.0f - progress : std::min(1.0f, 0.4f + progress));
            g.drawImage(item.snapshot, viaRect(item, progress), juce::RectanglePlacement::stretchToFit);
        }
        return; // no outline: this card came from its original, it was not brought back
    }
    if (item.kind == Kind::Exit) {
        const float scale = ExitEnterTimeline::ghostScale(exitProgress(item), true, reducedMotion_);
        const float alpha = ExitEnterTimeline::ghostAlpha(exitProgress(item), true, reducedMotion_);
        if (scale <= 0.0f || alpha <= 0.0f || item.snapshot.isNull())
            return;
        juce::Graphics::ScopedSaveState state(g);
        g.setOpacity(alpha);
        g.drawImage(item.snapshot, ExitEnterTimeline::scaledAboutCentre(item.from, scale),
                    juce::RectanglePlacement::stretchToFit);
        return;
    }
    if (!item.grown && frame_.grow > 0.0f && !item.snapshot.isNull()) {
        const float scale = ExitEnterTimeline::ghostScale(frame_.grow, false, reducedMotion_);
        const float alpha = ExitEnterTimeline::ghostAlpha(frame_.grow, false, reducedMotion_);
        if (scale > 0.0f && alpha > 0.0f) {
            juce::Graphics::ScopedSaveState state(g);
            g.setOpacity(alpha);
            g.drawImage(item.snapshot, ExitEnterTimeline::scaledAboutCentre(item.to, scale),
                        juce::RectanglePlacement::stretchToFit);
        }
    }
    if (frame_.grown && frame_.outline < 1.0f && hooks_.accent) {
        g.setColour(hooks_.accent().withAlpha(1.0f - frame_.outline));
        // On the card's body with the card's corner radius (CardOutline.h), so the ring hugs the card's corners. A
        // macro card is drawn by MacroCardComponent: its body is the whole component, 8 px round, its border 1 px in.
        if (isMacroKey(item.nodeUid)) {
            g.drawRoundedRectangle(item.to.toFloat().reduced(1.0f), synth::ui::kMacroCardCornerRadius, 1.0f);
            return;
        }
        g.drawRoundedRectangle(synth::ui::cardBodyRect(item.to.toFloat()),
                               hooks_.cornerRadius ? hooks_.cornerRadius() : 10.0f, 1.0f);
    }
}

std::optional<CardGlideAnimator::DrawnBox> CardGlideAnimator::exitEnterBox() const noexcept {
    using synth::ui::ExitEnterTimeline;
    if (!phased_ || reducedMotion_)
        return std::nullopt;
    std::optional<DrawnBox> box;
    for (const auto& item : items_) {
        if (item.kind == Kind::Move || item.border != nullptr || item.via || item.grown || isMacroKey(item.nodeUid))
            continue;
        const bool exiting = item.kind == Kind::Exit;
        const float scale = ExitEnterTimeline::ghostScale(exiting ? exitProgress(item) : frame_.grow, exiting, false);
        const auto whole = (exiting ? item.from : item.to).toFloat();
        const auto drawn = ExitEnterTimeline::scaledAboutCentre(exiting ? item.from : item.to, scale);
        if (!box)
            box = DrawnBox{drawn, whole, scale};
        else
            box = DrawnBox{box->painted.getUnion(drawn), box->full.getUnion(whole), std::min(box->scale, scale)};
    }
    return box;
}

int CardGlideAnimator::exitGhostCount() const noexcept {
    return static_cast<int>(
        std::count_if(items_.begin(), items_.end(), [](const Item& it) { return it.kind == Kind::Exit; }));
}

int CardGlideAnimator::enterGhostCount() const noexcept {
    return static_cast<int>(
        std::count_if(items_.begin(), items_.end(), [](const Item& it) { return it.kind == Kind::Enter; }));
}

juce::Rectangle<float> CardGlideAnimator::ghostRectFor(uint32_t nodeUid) const noexcept {
    using synth::ui::ExitEnterTimeline;
    for (const auto& item : items_) {
        if (item.nodeUid != nodeUid || item.kind == Kind::Move)
            continue;
        if (item.via && !reducedMotion_ && !item.grown)
            return viaRect(item, item.kind == Kind::Exit ? exitProgress(item) : frame_.grow);
        if (item.kind == Kind::Exit)
            return ExitEnterTimeline::scaledAboutCentre(
                item.from, ExitEnterTimeline::ghostScale(exitProgress(item), true, reducedMotion_));
        if (item.grown)
            return item.to.toFloat();
        if (frame_.grow > 0.0f)
            return ExitEnterTimeline::scaledAboutCentre(
                item.to, ExitEnterTimeline::ghostScale(frame_.grow, false, reducedMotion_));
    }
    return {};
}
