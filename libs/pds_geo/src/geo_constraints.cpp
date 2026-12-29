#include "pds_geo/geo_constraints.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <unordered_set>

namespace pds::geo {

namespace {

bool findPointWorld(const Piece& piece, EntityId ptId, Vec2& outWorld, Vec2* outTangentWorld = nullptr) {
    const size_t n = piece.boundary.size();
    for (size_t i = 0; i < n; ++i) {
        if (piece.boundary[i].id == ptId) {
            outWorld = piece.transform.apply(piece.boundary[i].pos);
            if (outTangentWorld && n >= 2) {
                Vec2 tanL = (piece.boundary[(i + 1) % n].pos - piece.boundary[i].pos).normalized();
                *outTangentWorld = piece.transform.applyVector(tanL).normalized();
            }
            return true;
        }
    }
    for (const auto& in : piece.internals) {
        for (size_t i = 0; i < in.points.size(); ++i) {
            if (in.points[i].id == ptId) {
                outWorld = piece.transform.apply(in.points[i].pos);
                if (outTangentWorld && in.points.size() >= 2) {
                    size_t nxt = (i + 1 < in.points.size()) ? (i + 1) : (i - 1);
                    Vec2 tanL = (in.points[nxt].pos - in.points[i].pos).normalized();
                    *outTangentWorld = piece.transform.applyVector(tanL).normalized();
                }
                return true;
            }
        }
    }
    for (const auto& dh : piece.drillHoles) {
        if (dh.id == ptId) {
            outWorld = piece.transform.apply(dh.pos);
            if (outTangentWorld) *outTangentWorld = {1.0, 0.0};
            return true;
        }
    }
    return false;
}

} // namespace

EntityId addEqualSegmentConstraint(PatternDocument& doc, const std::string& name,
                                   const std::vector<SegmentTarget>& targets, double tolMm) {
    if (targets.size() < 2) return kInvalidId;
    EqualSegmentConstraint c;
    c.id = doc.allocId();
    c.name = name.empty() ? ("等长约束 " + std::to_string(doc.equalConstraints.size() + 1)) : name;
    c.targets = targets;
    c.toleranceMm = std::max(0.01, tolMm);
    c.enabled = true;
    doc.equalConstraints.push_back(std::move(c));
    return doc.equalConstraints.back().id;
}

EntityId addPointConnectionConstraint(PatternDocument& doc, const std::string& name,
                                      EntityId pieceA, EntityId ptA,
                                      EntityId pieceB, EntityId ptB) {
    if (pieceA == kInvalidId || pieceB == kInvalidId || ptA == kInvalidId || ptB == kInvalidId) {
        return kInvalidId;
    }
    PointConnectionConstraint c;
    c.id = doc.allocId();
    c.name = name.empty() ? ("点连接约束 " + std::to_string(doc.pointConnections.size() + 1)) : name;
    c.pieceA = pieceA;
    c.pointA = ptA;
    c.pieceB = pieceB;
    c.pointB = ptB;
    c.enabled = true;
    doc.pointConnections.push_back(std::move(c));
    return doc.pointConnections.back().id;
}

bool removeConstraint(PatternDocument& doc, EntityId constraintId) {
    auto it1 = std::remove_if(doc.equalConstraints.begin(), doc.equalConstraints.end(),
                              [&](const EqualSegmentConstraint& c) { return c.id == constraintId; });
    if (it1 != doc.equalConstraints.end()) {
        doc.equalConstraints.erase(it1, doc.equalConstraints.end());
        return true;
    }
    auto it2 = std::remove_if(doc.pointConnections.begin(), doc.pointConnections.end(),
                              [&](const PointConnectionConstraint& c) { return c.id == constraintId; });
    if (it2 != doc.pointConnections.end()) {
        doc.pointConnections.erase(it2, doc.pointConnections.end());
        return true;
    }
    return false;
}

std::vector<ConstraintViolation> evaluateConstraints(const PatternDocument& doc) {
    std::vector<ConstraintViolation> violations;

    for (const auto& c : doc.equalConstraints) {
        if (!c.enabled || c.targets.size() < 2) continue;
        double minL = 1e30;
        double maxL = -1e30;
        int validCount = 0;
        for (const auto& t : c.targets) {
            const Piece* p = doc.findPiece(t.pieceId);
            if (!p || p->boundary.size() < 2) continue;
            double len = segmentArcLength(*p, t.segIdx);
            minL = std::min(minL, len);
            maxL = std::max(maxL, len);
            ++validCount;
        }
        if (validCount < 2) continue;
        double residual = maxL - minL;
        if (residual > c.toleranceMm) {
            ConstraintViolation v;
            v.constraintId = c.id;
            v.kind = "equal_segment";
            v.residualMm = residual;
            std::ostringstream oss;
            oss.precision(2);
            oss << std::fixed << "等长约束 [" << c.name << "] 偏差 " << residual
                << " mm (允许 ±" << c.toleranceMm << " mm)";
            v.message = oss.str();
            violations.push_back(std::move(v));
        }
    }

    for (const auto& c : doc.pointConnections) {
        if (!c.enabled) continue;
        const Piece* pA = doc.findPiece(c.pieceA);
        const Piece* pB = doc.findPiece(c.pieceB);
        if (!pA || !pB) continue;
        Vec2 wA, wB;
        if (!findPointWorld(*pA, c.pointA, wA) || !findPointWorld(*pB, c.pointB, wB)) continue;
        double dist = (wB - wA).length();
        if (dist > 0.25) {
            ConstraintViolation v;
            v.constraintId = c.id;
            v.kind = "point_connection";
            v.residualMm = dist;
            std::ostringstream oss;
            oss.precision(2);
            oss << std::fixed << "点连接约束 [" << c.name << "] 间距 " << dist << " mm";
            v.message = oss.str();
            violations.push_back(std::move(v));
        }
    }

    return violations;
}

ConstraintSolveResult solveConstraints(PatternDocument& doc,
                                       EntityId driverPieceId,
                                       int maxIterations) {
    ConstraintSolveResult result;
    const int iters = std::max(1, maxIterations);
    std::unordered_set<EntityId> modified;

    for (int it = 0; it < iters; ++it) {
        result.iterations = it + 1;
        bool anyChange = false;

        // 1. Solve EqualSegmentConstraints via damped exact segment length adjustment
        for (const auto& c : doc.equalConstraints) {
            if (!c.enabled || c.targets.size() < 2) continue;

            double driverLen = -1.0;
            double lockedLen = -1.0;
            double sumLen = 0.0;
            int validCount = 0;

            for (const auto& t : c.targets) {
                Piece* p = doc.findPiece(t.pieceId);
                if (!p || p->boundary.size() < 3) continue;
                double len = segmentArcLength(*p, t.segIdx);
                sumLen += len;
                ++validCount;
                if (driverPieceId != kInvalidId && p->id == driverPieceId && driverLen < 0.0) {
                    driverLen = len;
                }
                if (p->locked && lockedLen < 0.0) {
                    lockedLen = len;
                }
            }
            if (validCount < 2) continue;

            double refLen = (driverLen > 0.0) ? driverLen
                          : (lockedLen > 0.0) ? lockedLen
                          : (sumLen / static_cast<double>(validCount));

            for (const auto& t : c.targets) {
                Piece* p = doc.findPiece(t.pieceId);
                if (!p || p->boundary.size() < 3) continue;
                if (p->locked) continue;
                if (driverPieceId != kInvalidId && p->id == driverPieceId) continue;

                double curLen = segmentArcLength(*p, t.segIdx);
                double err = refLen - curLen;
                if (std::fabs(err) <= c.toleranceMm * 0.25) continue;

                // Damped relaxation step (0.9 for fast stable convergence even in coupled loops)
                double damp = (it + 1 >= iters) ? 1.0 : 0.9;
                double targetLen = std::max(1.0, curLen + err * damp);
                if (setSegmentLengthExact(*p, t.segIdx, targetLen, true)) {
                    modified.insert(p->id);
                    anyChange = true;
                }
            }
        }

        // 2. Solve PointConnectionConstraints via damped rigid translation (+ optional tangent alignment)
        for (const auto& c : doc.pointConnections) {
            if (!c.enabled) continue;
            Piece* pA = doc.findPiece(c.pieceA);
            Piece* pB = doc.findPiece(c.pieceB);
            if (!pA || !pB) continue;

            Vec2 wA, wB, tanA, tanB;
            if (!findPointWorld(*pA, c.pointA, wA, &tanA) ||
                !findPointWorld(*pB, c.pointB, wB, &tanB)) {
                continue;
            }

            Vec2 delta = wA - wB;
            double dist = delta.length();
            const bool fixA = pA->locked || (driverPieceId != kInvalidId && pA->id == driverPieceId);
            const bool fixB = pB->locked || (driverPieceId != kInvalidId && pB->id == driverPieceId);

            if (dist > 1e-3) {
                double damp = (it + 1 >= iters) ? 1.0 : 0.85;
                if (fixA && !fixB) {
                    pB->transform.translation += delta * damp;
                    modified.insert(pB->id);
                    anyChange = true;
                } else if (fixB && !fixA) {
                    pA->transform.translation -= delta * damp;
                    modified.insert(pA->id);
                    anyChange = true;
                } else if (!fixA && !fixB) {
                    pA->transform.translation -= delta * (0.5 * damp);
                    pB->transform.translation += delta * (0.5 * damp);
                    modified.insert(pA->id);
                    modified.insert(pB->id);
                    anyChange = true;
                }
            }

            if (c.maintainTangent && tanA.lengthSq() > 1e-8 && tanB.lengthSq() > 1e-8 && !fixB) {
                double angA = std::atan2(tanA.y, tanA.x);
                double angB = std::atan2(tanB.y, tanB.x);
                double dAng = angA - angB;
                while (dAng > kPi) dAng -= 2.0 * kPi;
                while (dAng < -kPi) dAng += 2.0 * kPi;
                if (std::fabs(dAng) > 1e-3) {
                    Vec2 pivot;
                    if (findPointWorld(*pB, c.pointB, pivot)) {
                        Vec2 localPt = pB->transform.inverseApply(pivot);
                        pB->transform.rotationRad += dAng * 0.75;
                        Vec2 newW = pB->transform.apply(localPt);
                        pB->transform.translation += (pivot - newW);
                        modified.insert(pB->id);
                        anyChange = true;
                    }
                }
            }
        }

        result.violations = evaluateConstraints(doc);
        result.maxResidualMm = 0.0;
        for (const auto& v : result.violations) {
            result.maxResidualMm = std::max(result.maxResidualMm, v.residualMm);
        }
        if (result.violations.empty() || !anyChange) {
            break;
        }
    }

    result.converged = result.violations.empty();
    result.modifiedPieceIds.assign(modified.begin(), modified.end());
    std::sort(result.modifiedPieceIds.begin(), result.modifiedPieceIds.end());
    return result;
}

} // namespace pds::geo
