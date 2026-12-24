#pragma once
// Which settings each tool window has, measured on Meshmixer 3.5.474. A tool is recognised by having
// every name in `has` and none in `lacks`. Only choices are listed; positions and results are not.
#include <optional>
#include <string>
#include <vector>

namespace mm {

struct ToolInfo {
    std::string name;
    std::vector<std::string> has, lacks, remember;
    bool update = false;  // computes only when its Update button is pressed
};

inline const std::vector<ToolInfo>& Tools() {
    static const std::vector<ToolInfo> tools{
        {"makeSolid", {"solidType", "closeHoles"}, {}, {"solidType", "colorTransferMode", "solidResolution", "meshResolution", "offsetDistanceWorld", "minThicknessWorld", "edgeCollapseThresh", "autoRepair", "closeHoles", "transferFaceGroups"}, true},
        {"hollow", {"hollowType", "holesPerComponent"}, {}, {"hollowType", "solidResolution", "meshResolution", "offsetDistanceWorld", "holesPerComponent", "holeRadiusWorld", "holeTaperWorld"}, true},
        {"extrude", {"endType", "directionType", "harden", "density"}, {}, {"endType", "directionType", "harden", "density", "preserveGroups"}},
        {"extract", {"endType", "directionType"}, {"harden"}, {"endType", "directionType"}},
        {"planeCut", {"cutType", "fillType"}, {}, {"cutType", "fillType"}},
        {"erase", {"replaceType", "boundaryRotate"}, {}, {"replaceType", "density", "smooth", "scale", "createNewGroups"}},
        {"offset", {"offsetWorld", "softenWorld", "connected"}, {}, {"offsetWorld", "softenWorld", "connected", "fixedBoundary", "density", "smooth", "preserveGroups"}},
        {"remesh", {"boundaryMode", "iterations", "edgeLengthWorld"}, {}, {"goalType", "density", "edgeLengthWorld", "smooth", "iterations", "normalThreshold", "transitionWidthWorld", "boundaryMode", "preserveGroups", "findSharpEdges", "sharpThreshold"}},
        {"reduce", {"reduceMetric", "triangleCount"}, {}, {"goalType", "percentage", "triangleCount", "maxDeviationWorld", "reduceMetric", "smooth", "normalThreshold", "preserveGroups", "preserveBoundary", "adaptive"}},
        {"smoothBoundary", {"smoothness", "preserveShape"}, {}, {"smoothness", "preserveShape", "iterations", "expandLoops", "preserveBoundary", "createNewGroups", "preserveGroupBorders"}},
        {"smooth", {"smoothType", "constraintRings"}, {}, {"smoothType", "smooth", "scale", "constraintRings"}},
        {"softTransform", {"falloffDistanceWorld", "boundaryContinuity"}, {}, {"falloffDistanceWorld", "transitionType", "boundaryContinuity", "falloffFixed", "holdBoundary", "refineMesh"}},
        {"generateFaceGroups", {"angleThreshold", "smallGroupThreshold"}, {}, {"angleThreshold", "smallGroupThreshold", "mode"}},
        {"makePattern", {"pattern", "tiling"}, {}, {"pattern", "tiling", "dimension1", "spacing1", "clipToSurface", "compositionMode", "meshResolutionScale", "gridResolutionScale", "smoothingIters", "edgeCollapseThresh", "offsetDistanceWorld"}, true},
        {"addTube", {"startRadiusWorld", "curveType"}, {}, {"operationType", "curveType", "startRadiusWorld", "endRadiusWorld", "lengthScale", "collisionRadiusWorld"}},
        {"inspector", {"smallComponentThreshold", "replaceType"}, {}, {"smallComponentThreshold", "replaceType"}},
        {"overhangs", {"overhangAngleTolerance", "postTipSize"}, {}, {"overhangAngleTolerance", "maxDraftAngle", "density", "layerHeight", "postTipSize", "postTopSize", "postTipHeight", "postDiscSize", "postDiscHeight", "strutDensity", "solidMinOffset", "allowTopSupport", "optimizeRounds"}},
        {"thickness", {"wallThresh", "coneAngle"}, {}, {"minThicknessWorld", "minFeatureSizeWorld", "wallsOnly", "coneAngle", "coneSamples", "grazingThresh", "wallThresh"}},
        {"layout", {"packMetric", "borderWidth"}, {}, {"packMetric", "borderWidth", "packingQuality", "transformationType", "bedOrigin"}},
        {"volumeBrush", {"strength", "size", "depth", "volumetric"}, {}, {"strength", "size", "depth", "lazyness", "volumetric", "continuous", "surfSnap", "enableRefinement", "refine", "reduce", "refineSmooth", "refineAdaptive", "restrictToGroup", "holdBoundary", "preserveGroups"}},
        {"surfaceBrush", {"strength", "size", "lazyness"}, {"depth"}, {"strength", "size", "lazyness", "continuous", "enableRefinement", "refine", "reduce", "refineSmooth", "refineAdaptive", "restrictToGroup", "holdBoundary", "preserveGroups"}},
    };
    return tools;
}

}  // namespace mm
