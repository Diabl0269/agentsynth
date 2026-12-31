// MacroCardFace.cpp -- the folded macro card drawing its face: a CardBody of the members' controls, jacks along the top
// and the card sized to the body. MacroCardComponent is declared in MacroCardComponent.h; the faceless card is
// MacroCardComponent.cpp and MacroCardComponentPorts.cpp. docs/layout/macro-cards.md#a-folded-macro-with-a-face.

#include "AudioEngine/AudioEngine.h"
#include "MacroCardComponent.h"
#include "MacroCardFaceGrowth.h"
#include "MacroFaceBodyHost.h"
#include "MacroFaceGeometry.h"
#include "MacroFaceMeasure.h"
#include "MacroFacePoly.h"
#include "MacroPortRepair.h"
#include "MacroPreviewLayout.h"
#include "Modules/MacroInletModule.h"
#include "Modules/MacroOutletModule.h"
#include "Modules/ModuleBase.h"
#include "SnippetManager.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyHost.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Macros/MacroCardComponent/MacroCardPortGlide.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace {

// The face's resolver over the live graph: one function with the snippet drop outline's (macro_face::faceResolver).
synth::FaceParamResolver makeResolver(GraphEditor& owner, const juce::String& macroId) {
    return macro_face::faceResolver(
        owner.getMacros(), macroId, [&owner](const juce::String& uuid) -> juce::AudioProcessorGraph::Node* {
            return owner.getAudioEngine().getGraph().getNodeForId(owner.getMacroController().resolveMemberNodeId(uuid));
        });
}

// The processors a face's items resolve to, in item order (null for one that does not): what a built body is compared
// with, so a removed or replaced member rebuilds it.
std::vector<const juce::AudioProcessor*> resolvedProcessors(const synth::MacroFace& face,
                                                            const synth::FaceParamResolver& resolve) {
    std::vector<const juce::AudioProcessor*> out;
    for (const auto& section : face.layout.sections)
        for (const auto& item : section.items)
            if (const auto* p = std::get_if<synth::CardParamItem>(&item); p != nullptr && p->node.has_value())
                out.push_back(resolve(*p->node, p->paramId).module);
    return out;
}

bool allAliveIn(const std::vector<const juce::AudioProcessor*>& processors, juce::AudioProcessorGraph& graph) {
    return std::all_of(processors.begin(), processors.end(), [&graph](const juce::AudioProcessor* p) {
        if (p == nullptr)
            return true;
        for (auto* node : graph.getNodes())
            if (node->getProcessor() == p)
                return true;
        return false;
    });
}

} // namespace

void MacroCardComponent::syncFace() {
    const auto* macro = owner.getMacros().find(macroId);
    const int titleWas = builtFace_.has_value() && !stripGlide_.has_value()
                             ? macro_face::titleStripFor(builtFace_->header.title)
                             : titleStrip();
    const bool want = macro != nullptr && macro_face::drawsFace(*macro) && owner.getMacros().isVisible(macroId);
    if (!want) {
        if (faceBody_ != nullptr)
            dropFaceBody(allAliveIn(faceProcessors_, owner.getAudioEngine().getGraph()));
        polyPill_.reset();
        editButton_.reset();
        stripGlide_.reset();
        placeHeaderButtons();
        return;
    }
    syncEditButton();
    syncWave();
    dropStaleStripGlide();
    placeHeaderButtons();
    const auto& face = *macro->shownFace();
    const auto resolve = makeResolver(owner, macroId);
    auto processors = resolvedProcessors(face, resolve);
    if (faceBody_ != nullptr && builtFace_.has_value() && *builtFace_ == face && processors == faceProcessors_) {
        syncPolyPill(); // a member may have come, gone or changed voices without touching the face's controls
        layoutFace();
        faceBody_->refreshMacroNames(); // an undo renames a Macros knob without touching the face
        if (std::exchange(faceCaptions_, captionsOfFace()) != faceCaptions_)
            faceRebuilt();
        return;
    }
    const bool titleChanges = builtFace_.has_value() && builtFace_->header.title != face.header.title;
    const StripGlide from{titleWas, getHeight(), macro_face::titleStripFor(face.header.title), 0};
    if (faceBody_ != nullptr) {
        const bool alive = allAliveIn(faceProcessors_, owner.getAudioEngine().getGraph());
        if (alive && builtFace_.has_value())
            faceGrowth_->faceWillChange(*faceBody_, builtFace_->layout, face.layout);
        releaseFaceBody(alive);
    }

    auto host = std::make_unique<synth::MacroFaceBodyHost>(*this, owner);
    faceHost_ = host.get();
    faceBody_.reset(new synth::CardBody(std::move(host), face.layout, resolve, macro_face::bandKnobsOf(face)));
    faceBody_->createViews();
    faceBody_->createParameterWidgets();
    builtFace_ = face;
    faceProcessors_ = std::move(processors);
    faceCaptions_ = captionsOfFace();
    nameFaceControls();
    faceHost_->controlsNamed();
    faceBody_->applyDimHints();
    syncPolyPill();
    faceHost_->tickRings();
    stripGlide_.reset();
    if (const int to = faceMeasuredHeight(); titleChanges && from.fromHeight > 0 && to != from.fromHeight)
        stripGlide_ = StripGlide{from.fromStrip, from.fromHeight, from.toStrip, to};
    placeHeaderButtons();
    layoutFace();
    faceGrowth_->faceChanged(*faceBody_);
    repaint();
    faceRebuilt();
}

juce::String MacroCardComponent::captionsOfFace() const {
    juce::String captions;
    if (faceBody_ != nullptr)
        for (const auto& item : faceBody_->getPlan().items)
            if (item.param != nullptr)
                captions << item.captionText() << '\n';
    return captions;
}

void MacroCardComponent::faceRebuilt() {
    if (onFaceRebuilt_)
        onFaceRebuilt_();
}

// What stands between the port names: the wave (MacroCardBetween.cpp) or the knobs the body gives up for the band.
int MacroCardComponent::betweenHeight() const {
    if (faceHeader().between == synth::MacroFaceHeader::Between::Wave)
        return waveFade_ != nullptr && waveFade_->isShown() ? macro_face::kWaveHeight : 0;
    return faceBody_ != nullptr ? faceBody_->bandHeight() : 0;
}

void MacroCardComponent::placeBetween() {
    int rows = 0;
    for (const auto& port : owner.getMacroController().macroCardPortLayout(macroId))
        rows = std::max(rows, port.row + 1);
    if (wave_ != nullptr)
        wave_->setBounds(macro_face::betweenArea(getWidth(), titleStrip(), rows, macro_face::kWaveHeight));
    if (faceBody_ != nullptr && !faceHeld_)
        faceBody_->layoutBand(macro_face::betweenArea(getWidth(), titleStrip(), rows, faceBody_->bandHeight()),
                              bodyGeometry());
}

synth::CardBody* MacroCardComponent::getCardBody() const { return faceBody_.get(); }

synth::cardbody::BodyGeometry MacroCardComponent::bodyGeometry() const {
    return synth::cardbody::BodyGeometry::forCardWidth(getWidth());
}

void MacroCardComponent::setLayoutHeld(bool held) noexcept { faceHeld_ = held; }

void MacroCardComponent::setBodyRebuiltCallback(std::function<void()> callback) {
    onFaceRebuilt_ = std::move(callback);
}

void MacroCardComponent::lookAndFeelChanged() {
    if (faceBody_ == nullptr)
        return;
    for (const auto& item : faceBody_->getPlan().items)
        if (auto* combo = dynamic_cast<juce::ComboBox*>(item.widget))
            synth::CardBody::retintWaveformItems(*combo, getLookAndFeel());
}

void MacroCardComponent::FaceBodyDeleter::operator()(synth::CardBody* body) const noexcept { delete body; }

void MacroCardComponent::dropFaceBody(bool processorsAlive) {
    dropWave();
    releaseFaceBody(processorsAlive);
}

void MacroCardComponent::releaseFaceBody(bool processorsAlive) {
    if (faceBody_ == nullptr)
        return;
    snapshots_->controlsGoing();
    faceGrowth_->releaseControls();
    faceBody_->releaseViews(processorsAlive);
    if (!processorsAlive) // one member went: the marks still let go of the others
        faceBody_->releasePolarityMarks([&graph = owner.getAudioEngine().getGraph()](const juce::AudioProcessor* p) {
            return allAliveIn({p}, graph);
        });
    faceBody_->releaseBindings(processorsAlive);
    faceBody_.reset(); // the body owns the host and its widgets
    faceHost_ = nullptr;
    builtFace_ = std::nullopt;
    faceProcessors_.clear();
    faceCaptions_.clear();
    repaint();
    faceRebuilt();
}

bool MacroCardComponent::faceBoundTo(const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) const {
    if (wave_ != nullptr && std::find(nodes.begin(), nodes.end(), waveNode_) != nodes.end())
        return true;
    if (faceBody_ == nullptr)
        return false;
    return std::any_of(
        faceBody_->getPlan().items.begin(), faceBody_->getPlan().items.end(),
        [&nodes](const auto& item) { return std::find(nodes.begin(), nodes.end(), item.node) != nodes.end(); });
}

int MacroCardComponent::getFaceControlCount() const {
    if (faceBody_ == nullptr)
        return 0;
    const auto& items = faceBody_->getPlan().items;
    return (int)std::count_if(items.begin(), items.end(), [](const auto& item) {
        return item.kind != synth::CardBodyItem::Kind::View && item.widget != nullptr;
    });
}

// The rows the card's jacks take on its busier side (a Stereo port with Dual I/O on takes two).
static int jackRowsOf(GraphEditor& owner, const juce::String& macroId) {
    int rows = 0;
    for (const auto& p : owner.getMacroController().macroCardPortLayout(macroId))
        rows = std::max(rows, p.row + 1);
    return rows;
}

// Measure and apply share this: the body from the lowest jack down, then the footer row, then the bottom padding.
int MacroCardComponent::faceMeasuredHeight() const {
    const auto* macro = owner.getMacros().find(macroId);
    return faceBody_ == nullptr || macro == nullptr ? 0 : faceHeightAt(macro_face::cardWidth(*macro->shownFace()));
}

int MacroCardComponent::faceHeightAt(int width) const {
    const auto g = synth::cardbody::BodyGeometry::forCardWidth(width);
    int y =
        macro_face::bodyTop(jackRowsOf(owner, macroId), macro_face::titleStripFor(faceHeader().title), betweenHeight());
    y = faceBody_->layout(y, g, false);
    y = faceBody_->layoutFaceFooter(y, g, false, polyPill_.get());
    return std::max(macro_face::kMinHeight, y + synth::cardbody::kBottomPadding);
}

juce::Point<int> MacroCardComponent::getFaceSize() const {
    const auto* macro = owner.getMacros().find(macroId);
    if (faceBody_ == nullptr || macro == nullptr)
        return {};
    return {macro_face::cardWidth(*macro->shownFace()), faceMeasuredHeight()};
}

// While a port shape change glides the card's height, the body rides the card's bottom edge, so it moves with its
// container instead of jumping to the new jack rows; at rest the offset is nothing.
int MacroCardComponent::faceBodyTop() const {
    int top = macro_face::bodyTop(jackRowsOf(owner, macroId), titleStrip(), betweenHeight());
    if (portGlide_ != nullptr && portGlide_->isLive())
        top += getHeight() - faceMeasuredHeight();
    return top;
}

void MacroCardComponent::layoutFace() {
    if (faceBody_ == nullptr)
        return;
    const auto g = synth::cardbody::BodyGeometry::forCardWidth(getWidth());
    int y = faceBodyTop();
    y = faceBody_->layout(y, g, true);
    faceBody_->layoutFaceFooter(y, g, true, polyPill_.get());
    placeBetween();
}

void MacroCardComponent::resized() {
    placeHeaderButtons(); // the header follows the drawn size, held or not
    if (!faceHeld_)
        layoutFace();
    else
        placeBetween();
    // The jacks hang on the strip: their cables follow each frame of its glide.
    if (const int strip = titleStrip(); stripGlide_.has_value() && strip != cabledStrip_) {
        cabledStrip_ = strip;
        owner.notifyModuleContentChanged();
    }
}

// A glide is about the height it was measured for: once the card is meant to stand at another one, it is over.
void MacroCardComponent::dropStaleStripGlide() {
    if (stripGlide_.has_value() && faceMeasuredHeight() != stripGlide_->toHeight)
        stripGlide_.reset();
}

void MacroCardComponent::layOutAtWidth(int width) {
    if (faceBody_ == nullptr)
        return;
    faceHeld_ = false;
    stripGlide_.reset();
    setSize(width, faceHeightAt(width));
    layoutFace();
}

void MacroCardComponent::faceContentChanged() {
    if (faceBody_ == nullptr)
        return;
    const auto size = getFaceSize();
    dropStaleStripGlide();
    if (faceGrowth_->isGliding()) { // its neighbours have their room already
        setSize(getWidth(), faceGrowth_->heightFor(size.y));
        layoutFace();
        return;
    }
    if (size.y != getHeight() && !portGlide_->isLive()) {
        setSize(getWidth(), size.y);
        faceResized();
        return;
    }
    layoutFace();
}

void MacroCardComponent::settleFaceGrowth(bool animate) {
    faceGrowth_->settle(owner.getCardGlide(), CardGlideAnimator::macroKey(macroId), animate && isShowingFace(),
                        [this] { owner.notifyModuleContentChanged(); });
}

void MacroCardComponent::faceResized() {
    if (auto* macro = owner.getMacros().find(macroId)) {
        if (!macro->face) { // a preview writes nothing
            owner.notifyModuleContentChanged();
            return;
        }
        macro->bounds.setHeight(getHeight());
    }
    owner.getMacroController().makeRoomFor("m:" + macroId);
    owner.notifyModuleContentChanged();
}

void MacroCardComponent::faceCableEndsMoved() { owner.notifyModuleContentChanged(); }

bool MacroCardComponent::faceRefusesEdit() const { return owner.getLoadReveal().refuseEdit(); }

std::vector<juce::Rectangle<float>>
MacroCardComponent::faceMemberBoxes(const std::vector<std::set<juce::String>>& memberUuids) const {
    std::vector<std::vector<juce::Rectangle<int>>> controls(memberUuids.size());
    if (faceBody_ != nullptr)
        for (const auto& item : faceBody_->getPlan().items) {
            if (item.widget == nullptr)
                continue;
            auto rect = item.widget->getBounds();
            if (item.label != nullptr)
                rect = rect.getUnion(item.label->getBounds());
            for (size_t i = 0; i < memberUuids.size(); ++i)
                if (memberUuids[i].count(item.faceNode) > 0)
                    controls[i].push_back(rect);
        }
    return macro_preview::faceBoxes(controls, getLocalBounds());
}

// A face shows no module names, so the tooltip says whose control it is: "Cutoff, in Filter". One that already explains
// the control keeps its words after that, unless the line would then be longer than a card's tooltip may be.
static juce::String faceTooltip(const juce::String& name, const juce::String& module, const juce::String& existing) {
    constexpr int kLongest = 90;
    const auto lead = module.isNotEmpty() ? name + ", in " + module : name;
    if (existing.isEmpty() || existing == name)
        return lead;
    const auto whole = existing.startsWith(name + ".") ? lead + existing.substring(name.length()) : existing;
    return whole.length() <= kLongest ? whole : existing;
}

// Each face control's name and what it is and whose it is, for a screen reader: "Cutoff, knob, Filter".
void MacroCardComponent::nameFaceControls() {
    if (faceHost_ == nullptr)
        return;
    for (const auto& control : faceHost_->controls()) {
        if (control.widget == nullptr)
            continue;
        juce::String module;
        for (auto* card : owner.getModuleComponents())
            if (card != nullptr && card->getNodeId() == control.node)
                module = card->cardTitle();
        const auto name = control.param != nullptr ? control.param->getName(100) : control.widget->getTitle();
        if (control.widget->getTitle().isEmpty())
            control.widget->setTitle(name);
        control.widget->setDescription(name + ", " + control.kind +
                                       (module.isNotEmpty() ? ", " + module : juce::String()));
        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(control.widget))
            tip->setTooltip(faceTooltip(name, module, tip->getTooltip()));
    }
}

// From the title strip down: the theme's card surface, so a jack, its name and a knob read as on any module card
// whatever colour the macro is, and nothing is left empty in the macro's colour. Laid over the page colour: a glass
// theme's translucent surface would let the macro's colour through.
void MacroCardComponent::paintFace(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const float top = (float)titleStrip();
    const float inset = (float)macro_face::kBandInset;
    const juce::Rectangle<float> panel(inset, top, (float)getWidth() - 2.0f * inset, (float)getHeight() - top - inset);
    if (panel.isEmpty())
        return;
    g.setColour(synth::theme::windowBackgroundFor(theme));
    g.fillRoundedRectangle(panel, macro_face::kPanelRadius);
    // Rings under the controls, marks on their corners, as a module card orders them.
    if (faceHost_ != nullptr) {
        faceHost_->paintRings(g);
        faceHost_->paintMarks(g, armedNode_, armedParamId_, armedSinceMs_);
    }
}

juce::Rectangle<int> MacroCardComponent::getFoldControlBoundsForTest() const {
    return owner.getMacroController().macroCollapseButtonBounds(macroId).translated(-getX(), -getY());
}

// ---- The face card's size from its plan alone (MacroFaceMeasure.h) ----

namespace macro_face {

std::function<synth::FaceParam(const juce::String&, const juce::String&)>
faceResolver(const synth::MacroSet& macros, const juce::String& macroId, MemberLookup lookup) {
    return [&macros, macroId, lookup = std::move(lookup)](const juce::String& uuid, const juce::String& paramId) {
        synth::FaceParam out;
        const auto* member = macros.findByMember(uuid);
        if (member == nullptr || member->memberIsPort(uuid) || macros.descendantMembers(macroId).count(uuid) == 0)
            return out;
        auto* node = lookup(uuid);
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (module == nullptr || module->getModuleType() == ModuleType::HostedPlugin ||
            synth::isMacroPortModule(module) || paramId == "poly")
            return out;
        out.module = module;
        out.node = node->nodeID;
        out.param = findParameterByID(module, paramId);
        return out;
    };
}

int faceCardHeight(const synth::Macro& macro, const synth::MacroSet& macros, const MemberLookup& lookup, int jackRows) {
    const auto& header = macro.face->header;
    const auto plan = synth::CardBodyPlan::forFace(macro.face->layout, faceResolver(macros, macro.id, lookup),
                                                   bandKnobsOf(*macro.face));
    const auto g = synth::cardbody::BodyGeometry::forCardWidth(cardWidth(*macro.face));
    const bool wave = header.between == synth::MacroFaceHeader::Between::Wave && firstAudioOutput(macro) != nullptr;
    const int top = bodyTop(jackRows, titleStripFor(header.title), wave ? kWaveHeight : synth::faceBandHeight(plan));
    int y = synth::layoutCardBodySections(plan, nullptr, top, g, false);
    std::optional<synth::CardFooterExtra> poly;
    if (synth::macroPolyState(macros, macro.id, lookup).total() > 0)
        poly = synth::CardFooterExtra{nullptr, "Poly"};
    y = synth::layoutFaceFooter(plan, poly, y, g, false);
    return std::max(kMinHeight, y + synth::cardbody::kBottomPadding);
}

namespace {

// The rows a macro's jacks take on its busier side; a two-jack Stereo audio port takes two.
int jackRowsOf(const synth::Macro& macro, const MemberLookup& lookup) {
    int rows[2] = {0, 0};
    for (const auto& port : macro.ports) {
        int take = 1;
        if (port.kind == synth::MacroPortKind::AudioCV) {
            auto* node = lookup(port.nodeUuid);
            auto* processor = node != nullptr ? node->getProcessor() : nullptr;
            std::optional<MacroPortShape> shape;
            if (auto* inlet = dynamic_cast<MacroInletModule*>(processor))
                shape = inlet->getPortShape();
            else if (auto* outlet = dynamic_cast<MacroOutletModule*>(processor))
                shape = outlet->getPortShape();
            if (shape == MacroPortShape::Stereo || shape == MacroPortShape::StereoCollapsed)
                take = 2;
        }
        rows[port.isInput ? 0 : 1] += take;
    }
    return std::max(rows[0], rows[1]);
}

} // namespace

juce::Point<int> estimateSnippetCardSize(const juce::var& snippet) {
    juce::AudioProcessorGraph scratch;
    std::vector<synth::Macro> added;
    synth::SnippetManager::insertSnippet(snippet, scratch, {0, 0}, false, &added);
    synth::MacroSet macros;
    for (const auto& macro : added)
        macros.add(macro);
    const MemberLookup lookup = [&scratch](const juce::String& uuid) -> juce::AudioProcessorGraph::Node* {
        for (auto* node : scratch.getNodes())
            if (node->properties["uuid"].toString() == uuid)
                return node;
        return nullptr;
    };
    for (const auto& macro : added)
        if (macro.parentId.isEmpty() && macro.face.has_value())
            return {cardWidth(*macro.face), faceCardHeight(macro, macros, lookup, jackRowsOf(macro, lookup))};
    return {};
}

} // namespace macro_face
