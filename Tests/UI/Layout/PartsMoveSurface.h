// PartsMoveSurface.h -- the surface interface behind PartsMoveWithContainerTests.cpp's registry. It lives in a header
// so a surface that needs a heavy header (the Show Morph Map rows need MorphShapesCard.h, which pulls the curve
// editor) can be defined in a test file that already includes it, instead of making the registry file reach it.
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace parts_move_test {

struct PartDrawn {
    std::string name;
    bool arriving; // else leaving
    float amount;  // 0 not drawn .. 1 fully drawn
};

class Surface {
public:
    virtual ~Surface() = default;
    /** Triggers the container change (animation forced on); the container and its parts are at their first frame. */
    virtual void start() = 0;
    /** Both the container and its parts, `ms` into the change. */
    virtual void stepTo(double ms) = 0;
    /** The container's own duration. */
    virtual double containerMs() const = 0;
    /** How much of every arriving and leaving part is drawn now. */
    virtual std::vector<PartDrawn> parts() = 0;
    /** True when the container has landed on its final size and nothing of the change still runs. */
    virtual bool landed() = 0;
    /** The parts that must hold still through the change (neither move nor resize nor blink) and did not; empty when
     *  every one held. A surface whose other parts may all move returns nothing. */
    virtual std::vector<std::string> steadyPartsMoved() { return {}; }
};

/** The Show Morph Map toggle on the Custom Filter card (`filter`) or the LFO card; `show` is the direction. Defined in
 *  ModuleComponentMorphShapesCardTests.cpp, next to the other tests that build the morph card. */
std::unique_ptr<Surface> makeMorphMapToggleSurface(bool filter, bool show);

} // namespace parts_move_test
