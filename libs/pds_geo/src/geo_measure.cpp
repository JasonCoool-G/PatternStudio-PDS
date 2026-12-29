#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"
#include <algorithm>
#include <cmath>
#include <map>

namespace pds::geo {

namespace {

bool findEntityWorldPoint(const Piece& piece, EntityId ptId, Vec2& outWorld) {
    for (const auto& cp : piece.boundary) {
        if (cp.id == ptId) {
            outWorld = piece.transform.apply(cp.pos);
            return true;
        }
    }
    for (const auto& in : piece.internals) {
        for (const auto& cp : in.points) {
            if (cp.id == ptId) {
                outWorld = piece.transform.apply(cp.pos);
                return true;
            }
        }
    }
    for (const auto& dh : piece.drillHoles) {
        if (dh.id == ptId) {
            outWorld = piece.transform.apply(dh.pos);
            return true;
        }
    }
    return false;
}

double measureOneSegmentTarget(const Piece& piece, int segIdx, bool useSewLine) {
    const size_t n = piece.boundary.size();
    if (n < 2) return 0.0;
    const int idx = ((segIdx % static_cast<int>(n)) + static_cast<int>(n)) % static_cast<int>(n);

    // Primary boundary matches requested line type?
    const bool primaryIsSew = !piece.isCutLinePrimary;
    if (useSewLine == primaryIsSew || !piece.seamVisible || piece.cachedSeamOutline.size() < 3) {
        return segmentArcLength(piece, idx);
    }

    // Requested secondary outline (cut outline when sew-primary, or sew outline when cut-primary):
    // Accumulate lengths of cachedSeamOutline sub-edges whose midpoint maps closest to segment idx
    const auto& outline = piece.cachedSeamOutline;
    const size_t m = outline.size();
    double sum = 0.0;
    for (size_t k = 0; k < m; ++k) {
        const Vec2& p0 = outline[k];
        const Vec2& p1 = outline[(k + 1) % m];
        Vec2 mid = (p0 + p1) * 0.5;
        int bestS = 0;
        double bestD = 1e30;
        for (size_t s = 0; s < n; ++s) {
            double d = pointToSegment(mid, piece.boundary[s].pos, piece.boundary[(s + 1) % n].pos).dist;
            if (d < bestD) {
                bestD = d;
                bestS = static_cast<int>(s);
            }
        }
        if (bestS == idx) {
            sum += (p1 - p0).length();
        }
    }
    return (sum > 1e-4) ? sum : segmentArcLength(piece, idx);
}

} // namespace

double measureSegmentChainLength(const PatternDocument& doc,
                                 const std::vector<SegmentTarget>& segs,
                                 bool useSewLine) {
    double total = 0.0;
    for (const auto& st : segs) {
        const Piece* p = doc.findPiece(st.pieceId);
        if (!p || p->boundary.size() < 2) continue;
        total += measureOneSegmentTarget(*p, st.segIdx, useSewLine);
    }
    return total;
}

CompareGroupEvaluation evaluateCompareGroup(const PatternDocument& doc,
                                            const CompareLengthGroup& group) {
    CompareGroupEvaluation ev;
    ev.groupId = group.id;
    ev.name = group.name;
    ev.totalPlusMm = measureSegmentChainLength(doc, group.plusSegments, group.useSewLine);
    ev.totalMinusMm = measureSegmentChainLength(doc, group.minusSegments, group.useSewLine);
    ev.diffMm = ev.totalPlusMm - ev.totalMinusMm;
    if (ev.totalMinusMm > 1e-6) {
        ev.easeRatio = ev.totalPlusMm / ev.totalMinusMm;
        ev.easePercent = (ev.diffMm / ev.totalMinusMm) * 100.0;
    } else {
        ev.easeRatio = 1.0;
        ev.easePercent = 0.0;
    }
    return ev;
}

double evaluatePomItem(const PatternDocument& doc, const PomMeasurementItem& item) {
    switch (item.kind) {
        case PomKind::PointToPoint: {
            const Piece* pA = doc.findPiece(item.pieceA);
            const Piece* pB = doc.findPiece(item.pieceB != kInvalidId ? item.pieceB : item.pieceA);
            if (!pA || !pB) return 0.0;
            Vec2 wA, wB;
            if (!findEntityWorldPoint(*pA, item.pointA, wA) ||
                !findEntityWorldPoint(*pB, item.pointB, wB)) {
                return 0.0;
            }
            return (wB - wA).length();
        }
        case PomKind::SegmentChain: {
            return measureSegmentChainLength(doc, item.segments, true);
        }
        case PomKind::PiecePerimeter: {
            const Piece* p = doc.findPiece(item.pieceA);
            return p ? pieceTotalPerimeter(*p) : 0.0;
        }
        case PomKind::PieceArea: {
            const Piece* p = doc.findPiece(item.pieceA);
            // Area reported in cm^2 per Tier 2 contract (1 cm^2 = 100 mm^2)
            return p ? (pieceNetAreaMm2(*p) / 100.0) : 0.0;
        }
        default:
            return 0.0;
    }
}

void recomputeAllPomItems(PatternDocument& doc) {
    for (auto& item : doc.pomItems) {
        item.measuredMm = evaluatePomItem(doc, item);
    }
}

std::vector<FabricAreaSummary> computeFabricAreaSummaries(const PatternDocument& doc) {
    std::map<std::string, FabricAreaSummary> grouped;
    for (const auto& piece : doc.pieces) {
        if (!piece.visible) continue;
        if (piece.quantityPerSet <= 0) continue;
        const std::string fabric = piece.fabricType.empty() ? "未指定面料" : piece.fabricType;
        auto& sum = grouped[fabric];
        sum.fabricType = fabric;
        const int mult = std::max(1, piece.quantityPerSet) * (piece.isPairMirrored ? 2 : 1);
        sum.pieceCount += 1;
        sum.totalPiecesPerSet += mult;
        sum.netAreaM2 += (pieceNetAreaMm2(piece) * static_cast<double>(mult)) / 1.0e6;
        const auto cutPoly = pieceWorldCutPolygon(piece, 0.5);
        sum.cutAreaM2 += (polygonArea(cutPoly) * static_cast<double>(mult)) / 1.0e6;
        sum.totalPerimeterM += (pieceTotalPerimeter(piece) * static_cast<double>(mult)) / 1000.0;
    }

    std::vector<FabricAreaSummary> out;
    out.reserve(grouped.size());
    for (auto& [k, v] : grouped) {
        out.push_back(std::move(v));
    }
    return out;
}

} // namespace pds::geo
