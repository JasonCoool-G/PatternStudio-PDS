#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/geo_types.hpp"
#include <vector>

namespace pds::geo {

struct SegmentHit {
    double dist = 0.0;
    double t = 0.0;
    Vec2 closest;
};

struct LineIntersect {
    bool hit = false;
    bool parallel = false;
    double tA = 0.0;
    double tB = 0.0;
    Vec2 point;
};

PDS_GEO_API SegmentHit pointToSegment(const Vec2& p, const Vec2& a, const Vec2& b);
PDS_GEO_API LineIntersect intersectInfiniteLines(const Vec2& a1, const Vec2& a2, const Vec2& b1, const Vec2& b2);
PDS_GEO_API LineIntersect intersectSegments(const Vec2& a1, const Vec2& a2, const Vec2& b1, const Vec2& b2, double eps = 1e-7);

PDS_GEO_API double polygonSignedArea(const std::vector<Vec2>& poly);
PDS_GEO_API double polygonArea(const std::vector<Vec2>& poly);
PDS_GEO_API double polygonPerimeter(const std::vector<Vec2>& poly, bool closed = true);
PDS_GEO_API Vec2 polygonCentroid(const std::vector<Vec2>& poly);
PDS_GEO_API BBox computeBBox(const std::vector<Vec2>& pts);
PDS_GEO_API bool pointInPolygon(const Vec2& p, const std::vector<Vec2>& poly);
PDS_GEO_API bool segmentIntersectsRect(const Vec2& a, const Vec2& b, const BBox& rect);
PDS_GEO_API bool polygonsOverlap(const std::vector<Vec2>& a, const std::vector<Vec2>& b, double eps = 1e-4);

// Curves & arc helpers
PDS_GEO_API std::vector<Vec2> sampleCubicBezier(const Vec2& p0, const Vec2& p1, const Vec2& p2, const Vec2& p3, double chordTolMm = 0.35);
PDS_GEO_API std::vector<Vec2> sampleArcByBulge(const Vec2& a, const Vec2& b, double bulge, double maxStepAngleRad = 0.15);
PDS_GEO_API Vec2 projectOntoLine(const Vec2& p, const Vec2& a, const Vec2& b);
PDS_GEO_API Vec2 reflectAcrossLine(const Vec2& p, const Vec2& a, const Vec2& b);
PDS_GEO_API double clampDouble(double v, double lo, double hi);
PDS_GEO_API double normalizeAngleDeg(double deg);

} // namespace pds::geo
