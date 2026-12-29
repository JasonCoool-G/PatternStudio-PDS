#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>
#include <vector>

namespace pds::geo {

struct ConstraintViolation {
    EntityId constraintId = kInvalidId;
    std::string kind;        // "equal_segment" | "point_connection"
    double residualMm = 0.0;
    std::string message;
};

struct ConstraintSolveResult {
    bool converged = true;
    int iterations = 0;
    double maxResidualMm = 0.0;
    std::vector<EntityId> modifiedPieceIds;
    std::vector<ConstraintViolation> violations;
};

PDS_GEO_API EntityId addEqualSegmentConstraint(PatternDocument& doc, const std::string& name,
                                               const std::vector<SegmentTarget>& targets, double tolMm = 0.25);
PDS_GEO_API EntityId addPointConnectionConstraint(PatternDocument& doc, const std::string& name,
                                                  EntityId pieceA, EntityId ptA,
                                                  EntityId pieceB, EntityId ptB);
PDS_GEO_API bool removeConstraint(PatternDocument& doc, EntityId constraintId);
PDS_GEO_API std::vector<ConstraintViolation> evaluateConstraints(const PatternDocument& doc);
PDS_GEO_API ConstraintSolveResult solveConstraints(PatternDocument& doc,
                                                   EntityId driverPieceId = kInvalidId,
                                                   int maxIterations = 12);

} // namespace pds::geo
