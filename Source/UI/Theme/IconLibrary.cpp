#include "IconLibrary.h"

#include <optional>

#ifdef HAS_FONT_ASSETS
#include "BinaryData.h"
#endif

namespace synth::theme {

int movingPartIndexOf(const juce::String& drawableName) {
    for (size_t i = 0; i < kMovingPartIds.size(); ++i)
        if (drawableName.startsWith(juce::String(kMovingPartIds[i]) + "#"))
            return static_cast<int>(i);
    return -1;
}

namespace {
// Gives every shape under a moving-part group an id naming that group (see movingPartIndexOf). A shape that
// already has an id keeps it, so a moving part must not carry ids of its own.
void tagMovingPartMembers(juce::XmlElement& element, const juce::String& partId, int& member) {
    for (auto* child : element.getChildIterator()) {
        juce::String childPart = partId;
        for (const char* id : kMovingPartIds)
            if (child->getStringAttribute("id") == id)
                childPart = id;
        if (childPart.isNotEmpty() && !child->hasAttribute("id"))
            child->setAttribute("id", childPart + "#" + juce::String(member++));
        tagMovingPartMembers(*child, childPart, member);
    }
}
} // namespace

//==============================================================================
IconLibrary::IconLibrary() {
    for (int i = 0; i < (int)Icon::kCount; ++i) {
        const auto [data, size] = binaryDataForIcon(static_cast<Icon>(i));
        if (data == nullptr || size == 0)
            continue; // headless / missing asset → leave both arrays null at this index

        originals_[(size_t)i] = loadSVG(data, size); // pure-white master copy
        if (originals_[(size_t)i] != nullptr)
            drawables_[(size_t)i] = originals_[(size_t)i]->createCopy(); // white until first tint
    }
}

//==============================================================================
void IconLibrary::setTintColour(Icon id, juce::Colour c) {
    const auto idx = static_cast<size_t>(id);
    if (originals_[idx] == nullptr)
        return;

    // Always clone the UNTINTED original, then tint the clone. This ensures the 2nd, 3rd, ...
    // theme switch produces the correct colour (not a re-tint of an already-tinted drawable).
    auto clone = originals_[idx]->createCopy();
    clone->replaceColour(juce::Colours::white, c);
    // A multi-role icon tinted with one colour: the colour roles take it, the details are cut out.
    recolourRoles(*clone, {c, c.withMultipliedAlpha(kRoleSoftAlpha), juce::Colours::transparentBlack,
                           juce::Colours::transparentBlack});
    drawables_[idx] = std::move(clone);
}

namespace {
bool isWhiteOrNone(const juce::FillType& fill) {
    return !fill.isColour() || fill.colour.isTransparent() || fill.colour == juce::Colours::white;
}

// Whether an icon is one of the white glyphs setTintColour tints, not one drawn in roles or in colours of its own.
bool isPlainWhite(const juce::Drawable& drawable) {
    if (const auto* shape = dynamic_cast<const juce::DrawableShape*>(&drawable))
        return isWhiteOrNone(shape->getFill()) &&
               (shape->getStrokeType().getStrokeThickness() <= 0.0f || isWhiteOrNone(shape->getStrokeFill()));
    if (const auto* composite = dynamic_cast<const juce::DrawableComposite*>(&drawable))
        for (int i = 0; i < composite->getNumChildren(); ++i)
            if (!isPlainWhite(composite->getChild(i)))
                return false;
    return true;
}
} // namespace

std::unique_ptr<juce::Drawable> IconLibrary::createRecoloured(Icon id, const IconRoleColours& roles) const {
    const auto& original = originals_[static_cast<size_t>(id)];
    if (original == nullptr)
        return nullptr;
    auto clone = original->createCopy();
    if (isPlainWhite(*clone))
        clone->replaceColour(juce::Colours::white, roles.hue); // a single-tint glyph is all main shape
    recolourRoles(*clone, roles);
    return clone;
}

namespace {
// The role colour for one placeholder-painted colour, carrying over any opacity the SVG added on top
// of the role's own (Save's shutter is paper at 70 percent). Non-placeholder colours are left alone.
std::optional<juce::Colour> roleColourFor(juce::Colour colour, const IconRoleColours& roles) {
    const auto rgb = colour.getARGB() | 0xff000000u;
    const float alpha = colour.getFloatAlpha();
    if (rgb == kRoleInk)
        return roles.ink.withMultipliedAlpha(alpha);
    if (rgb == kRolePaper)
        return roles.paper.withMultipliedAlpha(alpha);
    if (rgb != kRoleHue)
        return std::nullopt;
    // A hue shape well under full opacity is the soft role (the SVG writes it at kRoleSoftAlpha).
    constexpr float kSoftThreshold = 0.6f;
    if (alpha < kSoftThreshold)
        return roles.soft.withMultipliedAlpha(juce::jmin(1.0f, alpha / kRoleSoftAlpha));
    return roles.hue.withMultipliedAlpha(alpha);
}

void recolourFill(juce::DrawableShape& shape, bool stroke, const IconRoleColours& roles) {
    const auto fill = stroke ? shape.getStrokeFill() : shape.getFill();
    if (!fill.isColour())
        return;
    if (const auto mapped = roleColourFor(fill.colour, roles)) {
        if (stroke)
            shape.setStrokeFill(*mapped);
        else
            shape.setFill(*mapped);
    }
}
} // namespace

void IconLibrary::recolourRoles(juce::Drawable& drawable, const IconRoleColours& roles) {
    if (auto* shape = dynamic_cast<juce::DrawableShape*>(&drawable)) {
        recolourFill(*shape, false, roles);
        recolourFill(*shape, true, roles);
    }
    if (auto* composite = dynamic_cast<juce::DrawableComposite*>(&drawable))
        for (int i = 0; i < composite->getNumChildren(); ++i)
            recolourRoles(composite->getChild(i), roles);
}

std::unique_ptr<juce::Drawable> IconLibrary::getDrawable(Icon id) const {
    const auto idx = static_cast<size_t>(id);
    if (drawables_[idx] == nullptr)
        return nullptr;
    return drawables_[idx]->createCopy();
}

const juce::Drawable* IconLibrary::peekDrawable(Icon id) const noexcept {
    return drawables_[static_cast<size_t>(id)].get();
}

//==============================================================================
std::pair<const void*, int> IconLibrary::binaryDataForIcon(Icon id) {
#ifdef HAS_FONT_ASSETS
    // Exhaustive lookup table — if Icon::kCount changes, this array must be updated.
    // The static_assert below guards the count.
    //
    // NOTE: JUCE's binary-data name mangler STRIPS hyphens (and concatenates the resulting
    // tokens) rather than converting them to underscores, so 'transport-play.svg' becomes
    // BinaryData::transportplay_svg (verified against the generated BinaryData.h). The dot
    // before the extension is the only separator that becomes '_'.
    static const std::pair<const void*, int> kTable[(size_t)Icon::kCount] = {
        {BinaryData::transportplay_svg, BinaryData::transportplay_svgSize},
        {BinaryData::transportstop_svg, BinaryData::transportstop_svgSize},
        {BinaryData::actionundo_svg, BinaryData::actionundo_svgSize},
        {BinaryData::actionredo_svg, BinaryData::actionredo_svgSize},
        {BinaryData::actionsave_svg, BinaryData::actionsave_svgSize},
        {BinaryData::actionload_svg, BinaryData::actionload_svgSize},
        {BinaryData::actionnew_svg, BinaryData::actionnew_svgSize},
        {BinaryData::actionsettings_svg, BinaryData::actionsettings_svgSize},
        {BinaryData::actionautoarrange_svg, BinaryData::actionautoarrange_svgSize},
        {BinaryData::actionfeedback_svg, BinaryData::actionfeedback_svgSize},
        {BinaryData::toggleai_svg, BinaryData::toggleai_svgSize},
        {BinaryData::togglematrix_svg, BinaryData::togglematrix_svgSize},
        {BinaryData::togglelibrary_svg, BinaryData::togglelibrary_svgSize},
        {BinaryData::themetoggle_svg, BinaryData::themetoggle_svgSize},
        {BinaryData::modulebypass_svg, BinaryData::modulebypass_svgSize},
        {BinaryData::modulemute_svg, BinaryData::modulemute_svgSize},
        {BinaryData::moduledelete_svg, BinaryData::moduledelete_svgSize},
        {BinaryData::catsources_svg, BinaryData::catsources_svgSize},
        {BinaryData::catsequencing_svg, BinaryData::catsequencing_svgSize},
        {BinaryData::catenvelopes_svg, BinaryData::catenvelopes_svgSize},
        {BinaryData::catfilters_svg, BinaryData::catfilters_svgSize},
        {BinaryData::catmodulationfx_svg, BinaryData::catmodulationfx_svgSize},
        {BinaryData::cattimefx_svg, BinaryData::cattimefx_svgSize},
        {BinaryData::catdynamics_svg, BinaryData::catdynamics_svgSize},
        {BinaryData::catutility_svg, BinaryData::catutility_svgSize},
        // Waveform glyphs (Phase 4).
        {BinaryData::waveformsine_svg, BinaryData::waveformsine_svgSize},
        {BinaryData::waveformsaw_svg, BinaryData::waveformsaw_svgSize},
        {BinaryData::waveformsquare_svg, BinaryData::waveformsquare_svgSize},
        {BinaryData::waveformtriangle_svg, BinaryData::waveformtriangle_svgSize},
        // Minimap toggle.
        {BinaryData::toggleminimap_svg, BinaryData::toggleminimap_svgSize},
        {BinaryData::moduledualio_svg, BinaryData::moduledualio_svgSize},
        // Timeline edit-tool strip (Cubase-style tools; see Source/UI/Timeline/EditTool.h).
        {BinaryData::toolselect_svg, BinaryData::toolselect_svgSize},
        {BinaryData::toolsplit_svg, BinaryData::toolsplit_svgSize},
        {BinaryData::toolglue_svg, BinaryData::toolglue_svgSize},
        {BinaryData::toolerase_svg, BinaryData::toolerase_svgSize},
        {BinaryData::toolmute_svg, BinaryData::toolmute_svgSize},
        {BinaryData::tooldraw_svg, BinaryData::tooldraw_svgSize},
        // Timeline track-header kind glyphs + the panel's follow-playhead toggle.
        {BinaryData::trackmidi_svg, BinaryData::trackmidi_svgSize},
        {BinaryData::trackaudio_svg, BinaryData::trackaudio_svgSize},
        {BinaryData::trackautomation_svg, BinaryData::trackautomation_svgSize},
        {BinaryData::followplayhead_svg, BinaryData::followplayhead_svgSize},
        // I/O category icon (Audio Input/Output library rows + Audio Output card chrome).
        {BinaryData::catio_svg, BinaryData::catio_svgSize},
        // DetachablePanelHost's icon-only detach/dock-back control.
        {BinaryData::actiondetachwindow_svg, BinaryData::actiondetachwindow_svgSize},
        // The Range edit tool (appended after the rest of the Tool* glyphs; see Icon::ToolRange).
        {BinaryData::toolrange_svg, BinaryData::toolrange_svgSize},
        // The mixer header's sources badge (appended after Icon::ToolRange).
        {BinaryData::mixersources_svg, BinaryData::mixersources_svgSize},
        // The toolbar's Hide/Show panel glyph (appended after Icon::MixerSources).
        {BinaryData::togglepanel_svg, BinaryData::togglepanel_svgSize},
        // The mixer insert list's split row (appended after Icon::TogglePanel).
        {BinaryData::mixersplit_svg, BinaryData::mixersplit_svgSize},
        // The detached panel's dock-back button (appended after Icon::MixerSplit).
        {BinaryData::actiondockback_svg, BinaryData::actiondockback_svgSize},
        // The Timeline and Mixer toolbar buttons' glyphs (appended after Icon::ActionDockBack).
        {BinaryData::toolbaraddtrack_svg, BinaryData::toolbaraddtrack_svgSize},
        {BinaryData::toolbarsnap_svg, BinaryData::toolbarsnap_svgSize},
        {BinaryData::mixerinserts_svg, BinaryData::mixerinserts_svgSize},
        {BinaryData::mixersends_svg, BinaryData::mixersends_svgSize},
        {BinaryData::mixereq_svg, BinaryData::mixereq_svgSize},
        {BinaryData::mixerresetmeters_svg, BinaryData::mixerresetmeters_svgSize},
        {BinaryData::mixeraddbus_svg, BinaryData::mixeraddbus_svgSize},
        // The top bar's Search button (appended after Icon::MixerAddBus).
        {BinaryData::toolbarsearch_svg, BinaryData::toolbarsearch_svgSize},
        // The clip sizing control's glyphs (appended after Icon::ToolbarSearch).
        {BinaryData::toolbarsizingtrim_svg, BinaryData::toolbarsizingtrim_svgSize},
        {BinaryData::toolbarsizingcarry_svg, BinaryData::toolbarsizingcarry_svgSize},
        {BinaryData::toolbarsizingstretch_svg, BinaryData::toolbarsizingstretch_svgSize},
        // The Snap mode picker's glyphs (appended after Icon::ClipSizingStretch).
        {BinaryData::toolbarsnapboth_svg, BinaryData::toolbarsnapboth_svgSize},
        {BinaryData::toolbarsnaptime_svg, BinaryData::toolbarsnaptime_svgSize},
        {BinaryData::toolbarsnaplevel_svg, BinaryData::toolbarsnaplevel_svgSize},
        // The audio clip editor's Keep only this (appended after Icon::SnapModeLevel).
        {BinaryData::clipkeeponly_svg, BinaryData::clipkeeponly_svgSize},
        // The audio clip editor's Reverse and Normalize (appended after Icon::ClipKeepOnly).
        {BinaryData::clipreverse_svg, BinaryData::clipreverse_svgSize},
        {BinaryData::clipnormalize_svg, BinaryData::clipnormalize_svgSize},
        // The Mixer bar's All EQs (appended after Icon::ClipNormalize).
        {BinaryData::mixeralleqs_svg, BinaryData::mixeralleqs_svgSize},
    };
    static_assert(std::size(kTable) == (size_t)Icon::kCount,
                  "kTable size does not match Icon::kCount - update binaryDataForIcon lookup table");

    return kTable[static_cast<size_t>(id)];
#else
    juce::ignoreUnused(id);
    return {nullptr, 0}; // headless fallback (no asset library linked)
#endif
}

std::unique_ptr<juce::Drawable> IconLibrary::loadSVG(const void* data, int size) {
    if (data == nullptr || size == 0)
        return nullptr;

    auto xml = juce::parseXML(juce::String::createStringFromData(data, size));
    if (xml == nullptr)
        return nullptr;

    int member = 0;
    tagMovingPartMembers(*xml, {}, member);
    return juce::Drawable::createFromSVGString(xml->toString());
}

} // namespace synth::theme
