#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_math.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace pds::geo {

namespace {

std::vector<Vec2> deduplicatePoly(const std::vector<Vec2>& pts, double tol = 1e-4) {
    std::vector<Vec2> out;
    out.reserve(pts.size());
    for (const auto& p : pts) {
        if (!p.isFinite()) continue;
        if (out.empty() || !out.back().nearlyEqual(p, tol)) {
            out.push_back(p);
        }
    }
    while (out.size() >= 2 && out.front().nearlyEqual(out.back(), tol)) {
        out.pop_back();
    }
    // Remove zero-area spikes (A -> B -> A)
    bool changed = true;
    while (changed && out.size() >= 4) {
        changed = false;
        size_t n = out.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec2& prev = out[(i + n - 1) % n];
            const Vec2& curr = out[i];
            const Vec2& next = out[(i + 1) % n];
            if (prev.nearlyEqual(next, tol) || curr.nearlyEqual(prev, tol)) {
                out.erase(out.begin() + static_cast<ptrdiff_t>(i));
                changed = true;
                break;
            }
        }
    }
    return out;
}

struct SelfCrossHit {
    bool found = false;
    size_t i = 0;
    size_t j = 0;
    Vec2 pt;
};

SelfCrossHit findFirstSelfIntersection(const std::vector<Vec2>& poly, double eps = 1e-5) {
    SelfCrossHit hit;
    const size_t n = poly.size();
    if (n < 4) return hit;

    // Precompute edge bboxes for fast rejection
    std::vector<BBox> ebox(n);
    for (size_t i = 0; i < n; ++i) {
        ebox[i].expand(poly[i]);
        ebox[i].expand(poly[(i + 1) % n]);
        ebox[i] = ebox[i].inflated(eps * 2.0);
    }

    for (size_t i = 0; i < n; ++i) {
        const Vec2& a1 = poly[i];
        const Vec2& a2 = poly[(i + 1) % n];
        for (size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) continue; // adjacent wrap-around edges
            if (!ebox[i].intersects(ebox[j])) continue;
            const Vec2& b1 = poly[j];
            const Vec2& b2 = poly[(j + 1) % n];
            auto inter = intersectSegments(a1, a2, b1, b2, eps);
            if (inter.hit) {
                // Exclude numerical touch strictly at shared endpoints (shouldn't happen for non-adjacent unless pinch)
                hit.found = true;
                hit.i = i;
                hit.j = j;
                hit.pt = inter.point;
                return hit;
            }
        }
    }
    return hit;
}

void pushUnique(std::vector<Vec2>& out, const Vec2& p, double tol = 1e-3) {
    if (!p.isFinite()) return;
    if (out.empty() || !out.back().nearlyEqual(p, tol)) {
        out.push_back(p);
    }
}

} // namespace

bool polygonHasSelfIntersection(const std::vector<Vec2>& poly, double eps) {
    auto cleaned = deduplicatePoly(poly, std::max(1e-5, eps));
    if (cleaned.size() < 4) return false;
    return findFirstSelfIntersection(cleaned, eps).found;
}

std::vector<Vec2> cleanSelfIntersectingPolygon(const std::vector<Vec2>& poly, bool keepOuterWinding) {
    std::vector<Vec2> start = deduplicatePoly(poly, 1e-4);
    if (start.size() < 4) return start;
    if (!findFirstSelfIntersection(start, 1e-5).found) return start;

    const double origArea = polygonSignedArea(start);
    const double targetSign = (std::fabs(origArea) > 1e-4) ? ((origArea > 0.0) ? 1.0 : -1.0) : 1.0;

    // Iterative loop excision queue: split every self-crossing into 2 closed sub-loops,
    // discard inverted swallowtail/bowtie loops, and select the largest valid simple loop.
    std::vector<std::vector<Vec2>> work;
    work.push_back(start);
    std::vector<std::vector<Vec2>> simpleLoops;

    int splitGuard = 0;
    constexpr int kMaxSplits = 256;
    while (!work.empty() && splitGuard < kMaxSplits) {
        std::vector<Vec2> cur = std::move(work.back());
        work.pop_back();
        cur = deduplicatePoly(cur, 1e-4);
        if (cur.size() < 3) continue;

        SelfCrossHit hit = findFirstSelfIntersection(cur, 1e-5);
        if (!hit.found) {
            double area = polygonSignedArea(cur);
            if (!keepOuterWinding || area * targetSign > 1e-3) {
                simpleLoops.push_back(std::move(cur));
            }
            continue;
        }
        ++splitGuard;

        const size_t n = cur.size();
        // Loop 1: hit.pt -> cur[i+1] .. cur[j]
        std::vector<Vec2> loop1;
        loop1.reserve(hit.j - hit.i + 2);
        loop1.push_back(hit.pt);
        for (size_t k = hit.i + 1; k <= hit.j; ++k) {
            loop1.push_back(cur[k]);
        }
        loop1 = deduplicatePoly(loop1, 1e-4);

        // Loop 2: hit.pt -> cur[j+1] .. cur[n-1] -> cur[0] .. cur[i]
        std::vector<Vec2> loop2;
        loop2.reserve(n - (hit.j - hit.i) + 2);
        loop2.push_back(hit.pt);
        for (size_t k = hit.j + 1; k < n; ++k) {
            loop2.push_back(cur[k]);
        }
        for (size_t k = 0; k <= hit.i; ++k) {
            loop2.push_back(cur[k]);
        }
        loop2 = deduplicatePoly(loop2, 1e-4);

        double a1 = (loop1.size() >= 3) ? polygonSignedArea(loop1) : 0.0;
        double a2 = (loop2.size() >= 3) ? polygonSignedArea(loop2) : 0.0;

        auto acceptSub = [&](std::vector<Vec2>& lp, double area) {
            if (lp.size() < 3) return;
            if (keepOuterWinding && area * targetSign < -1e-2) {
                // Reversed winding swallowtail loop: only keep if it STILL has an internal crossing
                // that might separate a valid positive island (rare nested case), otherwise discard!
                if (std::fabs(area) < std::fabs(origArea) * 0.25 || !findFirstSelfIntersection(lp, 1e-5).found) {
                    return;
                }
            }
            if (std::fabs(area) < 1e-2) return;
            work.push_back(std::move(lp));
        };

        // Process larger loop preferentially
        if (std::fabs(a1) >= std::fabs(a2)) {
            acceptSub(loop2, a2);
            acceptSub(loop1, a1);
        } else {
            acceptSub(loop1, a1);
            acceptSub(loop2, a2);
        }
    }

    if (!simpleLoops.empty()) {
        size_t bestIdx = 0;
        double bestScore = -1.0;
        for (size_t k = 0; k < simpleLoops.size(); ++k) {
            double sa = polygonSignedArea(simpleLoops[k]);
            double score = keepOuterWinding ? (sa * targetSign) : std::fabs(sa);
            if (score > bestScore) {
                bestScore = score;
                bestIdx = k;
            }
        }
        if (bestScore > 1e-3) {
            return simpleLoops[bestIdx];
        }
    }

    // Fallback: return original deduplicated polygon if nothing survived
    return start;
}

std::vector<Vec2> computeSeamCornerGeometry(
    const Vec2& baseCorner, const Vec2& prevDirRaw, const Vec2& nextDirRaw,
    const Vec2& prevOffsetEnd, const Vec2& nextOffsetStart,
    double prevW, double nextW, CornerType type, double paramMm) {

    std::vector<Vec2> pts;
    const Vec2 prevDir = prevDirRaw.normalized();
    const Vec2 nextDir = nextDirRaw.normalized();
    const double maxW = std::max(prevW, nextW);
    const double minW = std::min(prevW, nextW);

    if (maxW <= 1e-4) {
        pts.push_back(baseCorner);
        return pts;
    }

    // Outward offset normals derived from actual offset endpoints
    Vec2 vPrevOff = prevOffsetEnd - baseCorner;
    Vec2 vNextOff = nextOffsetStart - baseCorner;
    Vec2 nPrev = (vPrevOff.lengthSq() > 1e-10) ? vPrevOff.normalized() : Vec2{prevDir.y, -prevDir.x};
    Vec2 nNext = (vNextOff.lengthSq() > 1e-10) ? vNextOff.normalized() : Vec2{nextDir.y, -nextDir.x};

    // Collinear edge check
    const bool nearlyCollinear = (std::fabs(prevDir.cross(nextDir)) < 1e-4 && prevDir.dot(nextDir) > 0.0);
    if (nearlyCollinear) {
        if (std::fabs(prevW - nextW) <= 1e-3) {
            pts.push_back((prevOffsetEnd + nextOffsetStart) * 0.5);
            return pts;
        }
        // Unequal seam transition on a straight boundary
        if (type == CornerType::Slanted) {
            const double ramp = (paramMm > 0.5) ? paramMm : std::max(6.0, std::fabs(prevW - nextW) * 1.5);
            pts.push_back(prevOffsetEnd - prevDir * (ramp * 0.5));
            pts.push_back(nextOffsetStart + nextDir * (ramp * 0.5));
            return pts;
        }
        // Crisp 90-degree step
        pts.push_back(prevOffsetEnd);
        pts.push_back(nextOffsetStart);
        return pts;
    }

    // Compute miter intersection point M
    auto inter = intersectInfiniteLines(prevOffsetEnd - prevDir * 100.0, prevOffsetEnd,
                                        nextOffsetStart, nextOffsetStart + nextDir * 100.0);
    const double miterLimit = std::max(15.0, maxW * 3.0);
    bool hasValidMiter = inter.hit && inter.point.isFinite() &&
                         ((inter.point - baseCorner).length() <= miterLimit);
    Vec2 M = inter.hit ? inter.point : ((prevOffsetEnd + nextOffsetStart) * 0.5);
    if (!hasValidMiter && inter.hit) {
        Vec2 dirM = (inter.point - baseCorner);
        if (dirM.lengthSq() > 1e-10) {
            M = baseCorner + dirM.normalized() * miterLimit;
        }
    }

    switch (type) {
        case CornerType::Miter: {
            if (hasValidMiter) {
                pushUnique(pts, inter.point);
            } else {
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, nextOffsetStart);
            }
            return pts;
        }

        case CornerType::Square: {
            pushUnique(pts, prevOffsetEnd);
            pushUnique(pts, nextOffsetStart);
            return pts;
        }

        case CornerType::Step: {
            // Crisp rectangular staircase transition at unequal (or equal) widths
            if (prevW > nextW + 0.15) {
                Vec2 p2 = baseCorner + nPrev * nextW;
                auto stepInter = intersectInfiniteLines(p2, p2 + prevDir * 50.0,
                                                        nextOffsetStart, nextOffsetStart + nextDir * 50.0);
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, p2);
                if (stepInter.hit && (stepInter.point - baseCorner).length() <= miterLimit) {
                    pushUnique(pts, stepInter.point);
                }
                pushUnique(pts, nextOffsetStart);
            } else if (nextW > prevW + 0.15) {
                Vec2 p3 = baseCorner + nNext * prevW;
                auto stepInter = intersectInfiniteLines(prevOffsetEnd - prevDir * 50.0, prevOffsetEnd,
                                                        p3, p3 + nextDir * 50.0);
                pushUnique(pts, prevOffsetEnd);
                if (stepInter.hit && (stepInter.point - baseCorner).length() <= miterLimit) {
                    pushUnique(pts, stepInter.point);
                }
                pushUnique(pts, p3);
                pushUnique(pts, nextOffsetStart);
            } else {
                // Equal widths: classic industrial notched step-in at corner
                double stepW = (paramMm > 0.5) ? std::min(paramMm, maxW * 0.8) : (maxW * 0.5);
                Vec2 p2 = baseCorner + nPrev * stepW;
                Vec2 p3 = baseCorner + nNext * stepW;
                auto midStep = intersectInfiniteLines(p2, p2 + prevDir * 50.0,
                                                      p3, p3 + nextDir * 50.0);
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, p2);
                if (midStep.hit && (midStep.point - baseCorner).length() <= miterLimit) {
                    pushUnique(pts, midStep.point);
                }
                pushUnique(pts, p3);
                pushUnique(pts, nextOffsetStart);
            }
            return pts;
        }

        case CornerType::NotchExtend: {
            // Extended miter corner with physical V-notch cut at the miter tip
            double leg1 = (prevOffsetEnd - M).length();
            double leg2 = (nextOffsetStart - M).length();
            double nd = (paramMm > 0.5) ? paramMm : std::min(4.0, std::max(1.5, minW * 0.35));
            nd = std::min({nd, std::max(1.0, leg1 * 0.45), std::max(1.0, leg2 * 0.45)});
            Vec2 u1 = (leg1 > 1e-4) ? (prevOffsetEnd - M).normalized() : -prevDir;
            Vec2 u2 = (leg2 > 1e-4) ? (nextOffsetStart - M).normalized() : nextDir;
            Vec2 inBis = (baseCorner - M);
            inBis = (inBis.lengthSq() > 1e-8) ? inBis.normalized() : -(nPrev + nNext).normalized();
            pushUnique(pts, M + u1 * (nd * 0.7));
            pushUnique(pts, M + inBis * nd);
            pushUnique(pts, M + u2 * (nd * 0.7));
            return pts;
        }

        case CornerType::DoubleMiter: {
            // Blunt sharp miter by cutting perpendicular to the corner bisector
            Vec2 bis = (M - baseCorner);
            double distM = bis.length();
            if (distM < 1e-4) {
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, nextOffsetStart);
                return pts;
            }
            bis = bis / distM;
            double cutDist = (paramMm > 0.5) ? std::min(paramMm, distM * 0.92)
                                             : std::min(maxW * 1.25, distM * 0.76);
            Vec2 cutOrigin = baseCorner + bis * cutDist;
            Vec2 cutTan = bis.perp();
            auto i1 = intersectInfiniteLines(prevOffsetEnd - prevDir * 100.0, prevOffsetEnd,
                                             cutOrigin, cutOrigin + cutTan * 50.0);
            auto i2 = intersectInfiniteLines(nextOffsetStart, nextOffsetStart + nextDir * 100.0,
                                             cutOrigin, cutOrigin + cutTan * 50.0);
            if (i1.hit && i2.hit &&
                (i1.point - baseCorner).length() <= miterLimit &&
                (i2.point - baseCorner).length() <= miterLimit) {
                pushUnique(pts, i1.point);
                pushUnique(pts, i2.point);
            } else {
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, nextOffsetStart);
            }
            return pts;
        }

        case CornerType::FoldedHem: {
            // True garment folded hem reflection:
            // Reflect the side seam offset line across the hem sew line so folding the hem up matches flush!
            const double hemW = (paramMm > 0.5) ? paramMm : maxW;
            if (prevW >= nextW) {
                // prev edge is hem, next edge is side seam
                Vec2 sideUp = nextOffsetStart + nextDir * hemW;
                Vec2 refl = reflectAcrossLine(sideUp, baseCorner, baseCorner + prevDir);
                // Intersect reflected side line (baseCorner->refl? No: nextOffsetStart->refl? Actually refl point is at hem outer edge!)
                // Exact intersection of reflected side-seam-offset line with hem outer offset line:
                Vec2 sideFootRefl = reflectAcrossLine(nextOffsetStart, baseCorner, baseCorner + prevDir);
                auto hemInter = intersectInfiniteLines(prevOffsetEnd - prevDir * 100.0, prevOffsetEnd,
                                                       sideFootRefl, refl);
                Vec2 cornerPt = (hemInter.hit && (hemInter.point - baseCorner).length() <= miterLimit * 1.3)
                                    ? hemInter.point
                                    : refl;
                pushUnique(pts, cornerPt);
                pushUnique(pts, nextOffsetStart);
            } else {
                // next edge is hem, prev edge is side seam
                Vec2 sideUp = prevOffsetEnd - prevDir * hemW;
                Vec2 refl = reflectAcrossLine(sideUp, baseCorner, baseCorner + nextDir);
                Vec2 sideFootRefl = reflectAcrossLine(prevOffsetEnd, baseCorner, baseCorner + nextDir);
                auto hemInter = intersectInfiniteLines(nextOffsetStart, nextOffsetStart + nextDir * 100.0,
                                                       sideFootRefl, refl);
                Vec2 cornerPt = (hemInter.hit && (hemInter.point - baseCorner).length() <= miterLimit * 1.3)
                                    ? hemInter.point
                                    : refl;
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, cornerPt);
            }
            return pts;
        }

        case CornerType::MirrorCorner: {
            // Symmetric mirror corner: reflect baseCorner across the chord (prevOffsetEnd, nextOffsetStart)
            Vec2 refl = reflectAcrossLine(baseCorner, prevOffsetEnd, nextOffsetStart);
            if ((refl - baseCorner).length() > miterLimit) {
                refl = baseCorner + (refl - baseCorner).normalized() * miterLimit;
            }
            pushUnique(pts, prevOffsetEnd);
            pushUnique(pts, refl);
            pushUnique(pts, nextOffsetStart);
            return pts;
        }

        case CornerType::CutSeamAngle: {
            // Cut corner at specified angle (paramMm in degrees, default 45 deg) relative to prevDir
            double angRad = ((std::fabs(paramMm) > 1.0) ? paramMm : 45.0) * kPi / 180.0;
            Vec2 cutDir = prevDir.rotated(angRad);
            Vec2 cutOrigin = baseCorner + (M - baseCorner) * 0.72;
            auto i1 = intersectInfiniteLines(prevOffsetEnd - prevDir * 100.0, prevOffsetEnd,
                                             cutOrigin, cutOrigin + cutDir * 50.0);
            auto i2 = intersectInfiniteLines(nextOffsetStart, nextOffsetStart + nextDir * 100.0,
                                             cutOrigin, cutOrigin + cutDir * 50.0);
            if (i1.hit && i2.hit &&
                (i1.point - baseCorner).length() <= miterLimit &&
                (i2.point - baseCorner).length() <= miterLimit) {
                pushUnique(pts, i1.point);
                pushUnique(pts, i2.point);
            } else {
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, nextOffsetStart);
            }
            return pts;
        }

        case CornerType::Slanted: {
            // Asymmetric slanted ramp transition between unequal seam allowances
            double ratioA = (prevW >= nextW) ? 0.25 : 0.75;
            double ratioB = 1.0 - ratioA;
            Vec2 p1 = prevOffsetEnd + (M - prevOffsetEnd) * ratioA;
            Vec2 p2 = nextOffsetStart + (M - nextOffsetStart) * ratioB;
            pushUnique(pts, p1);
            pushUnique(pts, p2);
            return pts;
        }

        case CornerType::TurnedBack: {
            // Placket / vent turned-back stop shoulder
            double ext = (paramMm > 0.5) ? std::min(paramMm, maxW) : std::max(3.0, minW * 0.45);
            Vec2 pA = M + nNext * ext;
            Vec2 pB = nextOffsetStart + nPrev * (prevW * 0.5) + nNext * ext;
            Vec2 pC = nextOffsetStart + nPrev * (prevW * 0.5);
            pushUnique(pts, prevOffsetEnd);
            pushUnique(pts, pA);
            pushUnique(pts, pB);
            pushUnique(pts, pC);
            pushUnique(pts, nextOffsetStart);
            return pts;
        }

        case CornerType::Envelope: {
            // 45-degree mitered envelope fold corner (symmetric diagonal trim for double-folded corners)
            Vec2 bis = (nPrev + nNext);
            if (bis.lengthSq() < 1e-8) {
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, nextOffsetStart);
                return pts;
            }
            bis = bis.normalized();
            double distM = (M - baseCorner).length();
            double envDist = (paramMm > 0.5) ? std::min(paramMm, distM * 0.9)
                                             : std::min(distM * 0.74, maxW * 1.05);
            Vec2 cutOrigin = baseCorner + bis * envDist;
            Vec2 cutTan = bis.perp();
            auto e1 = intersectInfiniteLines(prevOffsetEnd - prevDir * 100.0, prevOffsetEnd,
                                             cutOrigin, cutOrigin + cutTan * 50.0);
            auto e2 = intersectInfiniteLines(nextOffsetStart, nextOffsetStart + nextDir * 100.0,
                                             cutOrigin, cutOrigin + cutTan * 50.0);
            pushUnique(pts, prevOffsetEnd);
            if (e1.hit && (e1.point - baseCorner).length() <= miterLimit) pushUnique(pts, e1.point);
            if (e2.hit && (e2.point - baseCorner).length() <= miterLimit) pushUnique(pts, e2.point);
            pushUnique(pts, nextOffsetStart);
            return pts;
        }

        case CornerType::MitredNotch: {
            // Sharp miter apex flanked with an exact central V-notch mark
            double leg1 = (prevOffsetEnd - M).length();
            double leg2 = (nextOffsetStart - M).length();
            double nd = (paramMm > 0.5) ? std::min(paramMm, minW * 0.6) : std::min(3.5, std::max(1.5, minW * 0.35));
            nd = std::min({nd, std::max(0.8, leg1 * 0.4), std::max(0.8, leg2 * 0.4)});
            Vec2 u1 = (leg1 > 1e-4) ? (prevOffsetEnd - M).normalized() : -prevDir;
            Vec2 u2 = (leg2 > 1e-4) ? (nextOffsetStart - M).normalized() : nextDir;
            Vec2 inBis = (baseCorner - M);
            inBis = (inBis.lengthSq() > 1e-8) ? inBis.normalized() : -(nPrev + nNext).normalized();
            pushUnique(pts, prevOffsetEnd);
            pushUnique(pts, M + u1 * nd);
            pushUnique(pts, M + inBis * (nd * 1.25));
            pushUnique(pts, M + u2 * nd);
            pushUnique(pts, nextOffsetStart);
            return pts;
        }

        case CornerType::ChamferBevel: {
            // Fixed-length chamfer cut back along both offset legs from miter apex M
            double leg1 = (prevOffsetEnd - M).length();
            double leg2 = (nextOffsetStart - M).length();
            double cutLen = (paramMm > 0.5) ? paramMm : std::max(2.0, minW * 0.5);
            double c1 = std::min(cutLen, leg1 * 0.9);
            double c2 = std::min(cutLen, leg2 * 0.9);
            Vec2 u1 = (leg1 > 1e-4) ? (prevOffsetEnd - M).normalized() : -prevDir;
            Vec2 u2 = (leg2 > 1e-4) ? (nextOffsetStart - M).normalized() : nextDir;
            pushUnique(pts, M + u1 * c1);
            pushUnique(pts, M + u2 * c2);
            return pts;
        }

        default: {
            if (hasValidMiter) pushUnique(pts, inter.point);
            else {
                pushUnique(pts, prevOffsetEnd);
                pushUnique(pts, nextOffsetStart);
            }
            return pts;
        }
    }
}

std::vector<Vec2> computeSeamOutline(const Piece& piece) {
    const auto& bd = piece.boundary;
    size_t n = bd.size();
    if (n < 3) return {};

    bool anySeam = false;
    for (const auto& cp : bd) {
        if (cp.seamAllowance > 1e-4) { anySeam = true; break; }
    }
    if (!anySeam) return tessellateBoundary(bd, true, 0.25);

    // Determine winding so outward normal points outside the polygon
    double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    double windSign = (sArea >= 0.0) ? 1.0 : -1.0; // CCW: outward is right normal (dy, -dx)
    // F5 mode: when cut line is primary (毛样/内缝份), offset INWARD (-1.0) to compute inner sew line
    double dirSign = piece.isCutLinePrimary ? -1.0 : 1.0;

    auto offsetNormal = [&](const Vec2& a, const Vec2& b) -> Vec2 {
        Vec2 d = (b - a).normalized();
        if (d.lengthSq() < 1e-12) return {0.0, 0.0};
        return Vec2{d.y * windSign * dirSign, -d.x * windSign * dirSign};
    };

    // Build tessellated polyline carrying each segment's seam allowance & corner hint
    struct OffsetSeg {
        Vec2 baseA, baseB;
        Vec2 a, b;
        Vec2 dir;
        Vec2 nrm;
        double w;
        CornerType cornerAtStart;
        bool isOriginalCorner;
    };
    std::vector<OffsetSeg> segs;
    segs.reserve(n * 3);

    for (size_t i = 0; i < n; ++i) {
        const auto& pA = bd[i];
        const auto& pB = bd[(i + 1) % n];
        double w = std::max(0.0, pA.seamAllowance);
        if (!pA.isCurve && !pB.isCurve) {
            Vec2 diff = pB.pos - pA.pos;
            if (diff.length() > 1e-6) {
                Vec2 nr = offsetNormal(pA.pos, pB.pos);
                segs.push_back({pA.pos, pB.pos, pA.pos + nr * w, pB.pos + nr * w, diff.normalized(), nr, w, pA.cornerType, true});
            }
        } else {
            Vec2 c1, c2;
            computeSegmentBezier(bd, i, true, c1, c2);
            auto sampled = sampleCubicBezier(pA.pos, c1, c2, pB.pos, 0.15);
            for (size_t k = 0; k + 1 < sampled.size(); ++k) {
                Vec2 diff = sampled[k + 1] - sampled[k];
                if (diff.length() > 1e-6) {
                    Vec2 nr = offsetNormal(sampled[k], sampled[k + 1]);
                    CornerType ct = (k == 0) ? pA.cornerType : CornerType::Miter;
                    segs.push_back({sampled[k], sampled[k + 1], sampled[k] + nr * w, sampled[k + 1] + nr * w,
                                    diff.normalized(), nr, w, ct, (k == 0)});
                }
            }
        }
    }

    size_t m = segs.size();
    if (m < 3) return rawBoundaryPoints(piece);

    std::vector<Vec2> out;
    out.reserve(m * 2);

    for (size_t i = 0; i < m; ++i) {
        const auto& sPrev = segs[(i + m - 1) % m];
        const auto& sCurr = segs[i];
        CornerType effectiveType = piece.isCutLinePrimary ? CornerType::Miter
                                                          : (sCurr.isOriginalCorner ? sCurr.cornerAtStart : CornerType::Miter);

        if (effectiveType != CornerType::Miter) {
            auto cornerPts = computeSeamCornerGeometry(
                sCurr.baseA, sPrev.dir, sCurr.dir,
                sPrev.b, sCurr.a,
                sPrev.w, sCurr.w,
                effectiveType, piece.seamCornerParamMm);
            for (const auto& cp : cornerPts) {
                out.push_back(cp);
            }
        } else {
            auto inter = intersectInfiniteLines(sPrev.a, sPrev.b, sCurr.a, sCurr.b);
            double maxW = std::max(sPrev.w, sCurr.w);
            double miterLimit = std::max(15.0, maxW * (piece.isCutLinePrimary ? 2.2 : 3.0));
            if (std::fabs(sPrev.w - sCurr.w) < 1e-4 && std::fabs(sPrev.nrm.cross(sCurr.nrm)) < 1e-4) {
                out.push_back((sPrev.b + sCurr.a) * 0.5);
            } else if (inter.hit) {
                Vec2 midBase = (sPrev.baseB + sCurr.baseA) * 0.5;
                if ((inter.point - midBase).length() <= miterLimit) {
                    out.push_back(inter.point);
                } else {
                    out.push_back(sPrev.b);
                    out.push_back(sCurr.a);
                }
            } else {
                out.push_back(sCurr.a);
            }
        }
    }

    std::vector<Vec2> cleaned = deduplicatePoly(out, 1e-3);

    // Eliminate bowtie / swallowtail self-intersections on narrow or acute corners
    if (cleaned.size() >= 4 && polygonHasSelfIntersection(cleaned, 1e-4)) {
        auto fixed = cleanSelfIntersectingPolygon(cleaned, true);
        if (fixed.size() >= 3) {
            cleaned = std::move(fixed);
        }
    }

    // Guard for inward offset on very small/narrow pieces: avoid completely inverted/collapsed polygons
    if (piece.isCutLinePrimary && cleaned.size() >= 3) {
        double origSign = sArea >= 0.0 ? 1.0 : -1.0;
        double newArea = polygonSignedArea(cleaned);
        if (newArea * origSign <= 1.0) {
            auto raw = rawBoundaryPoints(piece);
            Vec2 c = polygonCentroid(raw);
            BBox bb = computeBBox(raw);
            double minSpan = std::max(1.0, std::min(bb.width(), bb.height()));
            double avgW = 0.0;
            for (const auto& cp : bd) avgW += std::max(0.0, cp.seamAllowance);
            avgW /= static_cast<double>(n);
            double scale = clampDouble(1.0 - (2.0 * avgW) / minSpan, 0.2, 0.98);
            cleaned.clear();
            cleaned.reserve(raw.size());
            for (const auto& rp : raw) cleaned.push_back(c + (rp - c) * scale);
        }
    }
    return cleaned;
}

void rebuildSeamOutline(Piece& piece) {
    piece.cachedSeamOutline = computeSeamOutline(piece);
}

void setPieceSeam(Piece& piece, double widthMm, CornerType corner) {
    double w = std::max(0.0, widthMm);
    for (auto& cp : piece.boundary) {
        cp.seamAllowance = w;
        cp.cornerType = corner;
    }
    piece.seamVisible = (w > 1e-4);
    rebuildSeamOutline(piece);
}

void setSegmentSeam(Piece& piece, int segIdx, double widthMm, CornerType corner) {
    size_t n = piece.boundary.size();
    if (n == 0) return;
    int idx = ((segIdx % static_cast<int>(n)) + static_cast<int>(n)) % static_cast<int>(n);
    piece.boundary[idx].seamAllowance = std::max(0.0, widthMm);
    piece.boundary[idx].cornerType = corner;
    piece.seamVisible = true;
    rebuildSeamOutline(piece);
}

void removeSeam(Piece& piece) {
    for (auto& cp : piece.boundary) {
        cp.seamAllowance = 0.0;
    }
    piece.cachedSeamOutline.clear();
    piece.seamVisible = false;
    piece.isCutLinePrimary = false;
}

bool toggleSewCutMode(Piece& piece) {
    size_t n = piece.boundary.size();
    bool hasSeam = false;
    for (const auto& cp : piece.boundary) {
        if (cp.seamAllowance > 1e-4) { hasSeam = true; break; }
    }
    if (!hasSeam || n < 3) {
        piece.isCutLinePrimary = !piece.isCutLinePrimary;
        return true;
    }

    auto raw = rawBoundaryPoints(piece);
    double sArea = polygonSignedArea(raw);
    double windSign = (sArea >= 0.0) ? 1.0 : -1.0;
    double dirSign = piece.isCutLinePrimary ? -1.0 : 1.0;

    auto offsetNormal = [&](const Vec2& a, const Vec2& b) -> Vec2 {
        Vec2 d = (b - a).normalized();
        if (d.lengthSq() < 1e-12) return {0.0, 0.0};
        return Vec2{d.y * windSign * dirSign, -d.x * windSign * dirSign};
    };

    std::vector<Vec2> nextPos(n);
    for (size_t i = 0; i < n; ++i) {
        size_t prevIdx = (i + n - 1) % n;
        size_t nextIdx = (i + 1) % n;
        const auto& pPrev = piece.boundary[prevIdx];
        const auto& pCurr = piece.boundary[i];
        const auto& pNext = piece.boundary[nextIdx];

        double wPrev = std::max(0.0, pPrev.seamAllowance);
        double wCurr = std::max(0.0, pCurr.seamAllowance);
        Vec2 nPrev = offsetNormal(pPrev.pos, pCurr.pos);
        Vec2 nCurr = offsetNormal(pCurr.pos, pNext.pos);

        Vec2 a1 = pPrev.pos + nPrev * wPrev;
        Vec2 a2 = pCurr.pos + nPrev * wPrev;
        Vec2 b1 = pCurr.pos + nCurr * wCurr;
        Vec2 b2 = pNext.pos + nCurr * wCurr;

        double maxW = std::max(wPrev, wCurr);
        double miterLimit = std::max(1.0, maxW * 2.5);
        auto inter = intersectInfiniteLines(a1, a2, b1, b2);
        if (inter.hit && (inter.point - pCurr.pos).length() <= miterLimit) {
            nextPos[i] = inter.point;
        } else {
            Vec2 avgShift = (nPrev * wPrev + nCurr * wCurr) * 0.5;
            double len = avgShift.length();
            if (len > miterLimit) avgShift = avgShift.normalized() * miterLimit;
            nextPos[i] = pCurr.pos + avgShift;
        }
    }

    for (size_t i = 0; i < n; ++i) {
        piece.boundary[i].pos = nextPos[i];
    }

    piece.isCutLinePrimary = !piece.isCutLinePrimary;
    piece.seamVisible = true;
    rebuildSeamOutline(piece);
    return true;
}

bool swapSewAndCutGeometry(Piece& piece, uint64_t& nextId) {
    if (piece.boundary.size() < 3) return false;
    if (piece.cachedSeamOutline.size() < 3) {
        rebuildSeamOutline(piece);
    }
    if (piece.cachedSeamOutline.size() < 3) {
        return toggleSewCutMode(piece);
    }

    auto oldPts = rawBoundaryPoints(piece);
    size_t oldN = oldPts.size();
    auto oldBoundary = piece.boundary;
    auto newOutline = piece.cachedSeamOutline;

    std::vector<ContourPoint> nextBoundary;
    nextBoundary.reserve(newOutline.size());
    for (size_t i = 0; i < newOutline.size(); ++i) {
        Vec2 p = newOutline[i];
        Vec2 q = newOutline[(i + 1) % newOutline.size()];
        Vec2 mid = (p + q) * 0.5;
        double bestDist = 1e30;
        size_t bestSeg = 0;
        for (size_t s = 0; s < oldN; ++s) {
            double d = pointToSegment(mid, oldPts[s], oldPts[(s + 1) % oldN]).dist;
            if (d < bestDist) {
                bestDist = d;
                bestSeg = s;
            }
        }
        ContourPoint cp;
        cp.id = nextId++;
        cp.pos = p;
        cp.isCurve = false;
        cp.seamAllowance = oldBoundary[bestSeg].seamAllowance;
        cp.cornerType = oldBoundary[bestSeg].cornerType;
        nextBoundary.push_back(cp);
    }

    double oldSign = polygonSignedArea(oldPts) >= 0.0 ? 1.0 : -1.0;
    double newSign = polygonSignedArea(newOutline) >= 0.0 ? 1.0 : -1.0;
    if (oldSign * newSign < 0.0) {
        std::reverse(nextBoundary.begin(), nextBoundary.end());
    }

    piece.boundary = std::move(nextBoundary);
    piece.isCutLinePrimary = !piece.isCutLinePrimary;
    piece.seamVisible = true;

    size_t newN = piece.boundary.size();
    for (auto& nt : piece.notches) {
        if (oldN >= 2) {
            int os = ((nt.segmentIndex % static_cast<int>(oldN)) + static_cast<int>(oldN)) % static_cast<int>(oldN);
            Vec2 anchor = oldPts[os] + (oldPts[(os + 1) % oldN] - oldPts[os]) * clampDouble(nt.t, 0.0, 1.0);
            int bestS = 0;
            double bestD = 1e30;
            double bestT = 0.5;
            for (size_t s = 0; s < newN; ++s) {
                auto sh = pointToSegment(anchor, piece.boundary[s].pos, piece.boundary[(s + 1) % newN].pos);
                if (sh.dist < bestD) {
                    bestD = sh.dist;
                    bestS = static_cast<int>(s);
                    bestT = sh.t;
                }
            }
            nt.segmentIndex = bestS;
            nt.t = bestT;
        }
    }

    rebuildSeamOutline(piece);
    return true;
}

bool swapSewAndCutLines(Piece& piece) {
    uint64_t maxId = 1;
    for (const auto& cp : piece.boundary) maxId = std::max(maxId, cp.id + 1);
    return swapSewAndCutGeometry(piece, maxId);
}

Vec2 projectNotchToSeam(const Piece& piece, const Notch& notch) {
    Vec2 inward;
    Vec2 anchor = notchAnchorLocal(piece, notch, &inward);
    if (!piece.seamVisible || piece.boundary.empty()) return anchor;
    size_t n = piece.boundary.size();
    int idx = ((notch.segmentIndex % static_cast<int>(n)) + static_cast<int>(n)) % static_cast<int>(n);
    double w = piece.boundary[idx].seamAllowance;
    return piece.isCutLinePrimary ? (anchor + inward * w) : (anchor - inward * w);
}

std::vector<Vec2> computeInternalSeamOutline(const InternalShape& shape) {
    if (!shape.closed || shape.points.size() < 3) return {};
    const double w = std::max(0.0, shape.seamAllowance);
    if (w <= 1e-4) return {};
    Piece proxy;
    proxy.isCutLinePrimary = shape.isCutLinePrimary;
    proxy.seamVisible = true;
    proxy.boundary = shape.points;
    for (auto& cp : proxy.boundary) cp.seamAllowance = w;
    return computeSeamOutline(proxy);
}

void rebuildInternalSeamOutline(InternalShape& shape) {
    if (shape.closed && shape.seamVisible && shape.seamAllowance > 1e-4) {
        shape.cachedSeamOutline = computeInternalSeamOutline(shape);
    } else {
        shape.cachedSeamOutline.clear();
    }
}

bool setInternalSeam(Piece& piece, EntityId internalId, double widthMm) {
    for (auto& in : piece.internals) {
        if (in.id == internalId && in.closed && in.points.size() >= 3) {
            const double w = std::max(0.0, widthMm);
            in.seamAllowance = w;
            in.seamVisible = (w > 1e-4);
            for (auto& cp : in.points) cp.seamAllowance = w;
            rebuildInternalSeamOutline(in);
            return true;
        }
    }
    return false;
}

bool removeInternalSeam(Piece& piece, EntityId internalId) {
    for (auto& in : piece.internals) {
        if (in.id == internalId) {
            in.seamAllowance = 0.0;
            in.seamVisible = false;
            in.isCutLinePrimary = false;
            in.cachedSeamOutline.clear();
            for (auto& cp : in.points) cp.seamAllowance = 0.0;
            return true;
        }
    }
    return false;
}

bool toggleInternalSewCutMode(Piece& piece, EntityId internalId) {
    for (auto& in : piece.internals) {
        if (in.id == internalId && in.closed && in.points.size() >= 3) {
            const double w = std::max(0.0, in.seamAllowance);
            if (w <= 1e-4) {
                in.isCutLinePrimary = !in.isCutLinePrimary;
                return true;
            }
            Piece proxy;
            proxy.isCutLinePrimary = in.isCutLinePrimary;
            proxy.seamVisible = true;
            proxy.boundary = in.points;
            for (auto& cp : proxy.boundary) cp.seamAllowance = w;
            toggleSewCutMode(proxy);
            in.points = std::move(proxy.boundary);
            in.isCutLinePrimary = proxy.isCutLinePrimary;
            in.seamVisible = true;
            in.cachedSeamOutline = std::move(proxy.cachedSeamOutline);
            return true;
        }
    }
    return false;
}

bool setCornerType(Piece& piece, int pointIdx, CornerType type, double paramMm) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return false;
    const int idx = ((pointIdx % n) + n) % n;
    piece.boundary[idx].cornerType = type;
    if (paramMm > 0.0) {
        piece.seamCornerParamMm = paramMm;
    }
    if (piece.seamVisible) {
        rebuildSeamOutline(piece);
    }
    return true;
}

bool copySeamAllowance(const Piece& src, int srcSegIdx, Piece& dst, int dstSegIdx) {
    const int ns = static_cast<int>(src.boundary.size());
    const int nd = static_cast<int>(dst.boundary.size());
    if (ns < 3 || nd < 3) return false;
    const int si = ((srcSegIdx % ns) + ns) % ns;
    const int di = ((dstSegIdx % nd) + nd) % nd;
    dst.boundary[di].seamAllowance = std::max(0.0, src.boundary[si].seamAllowance);
    dst.boundary[di].cornerType = src.boundary[si].cornerType;
    if (dst.boundary[di].seamAllowance > 1e-4) {
        dst.seamVisible = true;
    }
    rebuildSeamOutline(dst);
    return true;
}

bool matchSeamAllowance(const Piece& src, Piece& dst) {
    if (src.boundary.empty() || dst.boundary.empty()) return false;
    if (src.boundary.size() == dst.boundary.size()) {
        for (size_t i = 0; i < src.boundary.size(); ++i) {
            dst.boundary[i].seamAllowance = std::max(0.0, src.boundary[i].seamAllowance);
            dst.boundary[i].cornerType = src.boundary[i].cornerType;
        }
    } else {
        double sum = 0.0;
        int cnt = 0;
        CornerType dominantCorner = CornerType::Miter;
        for (const auto& cp : src.boundary) {
            if (cp.seamAllowance > 1e-4) {
                sum += cp.seamAllowance;
                if (cnt == 0) dominantCorner = cp.cornerType;
                ++cnt;
            }
        }
        double avgW = (cnt > 0) ? (sum / static_cast<double>(cnt)) : 0.0;
        for (auto& cp : dst.boundary) {
            cp.seamAllowance = avgW;
            cp.cornerType = dominantCorner;
        }
    }
    dst.seamVisible = src.seamVisible;
    dst.seamCornerParamMm = src.seamCornerParamMm;
    rebuildSeamOutline(dst);
    return true;
}

bool convertSeamToInternal(Piece& piece, uint64_t& nextId) {
    if (piece.boundary.size() < 3) return false;
    if (piece.cachedSeamOutline.size() < 3) {
        rebuildSeamOutline(piece);
    }
    if (piece.cachedSeamOutline.size() < 3) return false;

    InternalShape sh;
    sh.id = nextId++;
    sh.closed = true;
    sh.kind = InternalKind::Reference;
    sh.name = "缝份转内部线";
    sh.points.reserve(piece.cachedSeamOutline.size());
    for (const auto& pt : piece.cachedSeamOutline) {
        sh.points.push_back({nextId++, pt, false, false, 0.0, CornerType::Miter});
    }
    piece.internals.push_back(std::move(sh));
    return true;
}

bool adjustSeamForLining(Piece& piece, double hemReduceMm, double sideAdjustMm) {
    const size_t n = piece.boundary.size();
    if (n < 3) return false;
    BBox bb = computeBBox(rawBoundaryPoints(piece));
    if (!bb.valid()) return false;

    const double hemBandY = bb.minY + bb.height() * 0.18;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = piece.boundary[i].pos;
        const Vec2& b = piece.boundary[(i + 1) % n].pos;
        Vec2 d = (b - a).normalized();
        Vec2 mid = (a + b) * 0.5;
        const bool isHemEdge = (std::fabs(d.y) < 0.35 && mid.y <= hemBandY);
        if (isHemEdge) {
            piece.boundary[i].seamAllowance = std::max(0.0, piece.boundary[i].seamAllowance - hemReduceMm);
        } else {
            piece.boundary[i].seamAllowance = std::max(0.0, piece.boundary[i].seamAllowance + sideAdjustMm);
        }
    }
    bool anySeam = false;
    for (const auto& cp : piece.boundary) {
        if (cp.seamAllowance > 1e-4) { anySeam = true; break; }
    }
    piece.seamVisible = anySeam;
    rebuildSeamOutline(piece);
    return true;
}

int recalculateAllSeams(PatternDocument& doc) {
    int count = 0;
    auto rebuildOne = [&](Piece& p) {
        if (p.boundary.size() < 3) return;
        if (p.seamVisible) {
            rebuildSeamOutline(p);
        } else {
            p.cachedSeamOutline.clear();
        }
        for (auto& in : p.internals) {
            if (in.closed && in.seamVisible && in.seamAllowance > 1e-4) {
                rebuildInternalSeamOutline(in);
            }
        }
        ++count;
    };
    for (auto& p : doc.pieces) rebuildOne(p);
    for (auto& p : doc.libraryPieces) rebuildOne(p);
    return count;
}

const char* cornerTypeNameZh(CornerType type) {
    switch (type) {
        case CornerType::Miter:        return "尖角延长 (Miter)";
        case CornerType::Step:         return "阶梯角 (Step)";
        case CornerType::Square:       return "平切方角 (Square)";
        case CornerType::NotchExtend:  return "延长带刀口 (Notch Extend)";
        case CornerType::DoubleMiter:  return "双斜切角 (Double Miter)";
        case CornerType::FoldedHem:    return "折边反射角 (Folded Hem)";
        case CornerType::MirrorCorner: return "镜像角 (Mirror Corner)";
        case CornerType::CutSeamAngle: return "定角裁剪角 (Cut Angle)";
        case CornerType::Slanted:      return "斜坡过渡角 (Slanted)";
        case CornerType::TurnedBack:   return "回折止口角 (Turned Back)";
        case CornerType::Envelope:     return "信封包角 (Envelope)";
        case CornerType::MitredNotch:  return "尖角V剪口 (Mitred Notch)";
        case CornerType::ChamferBevel: return "定长倒角 (Chamfer Bevel)";
        default:                       return "未知缝角";
    }
}

} // namespace pds::geo
