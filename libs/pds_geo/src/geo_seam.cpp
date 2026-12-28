#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_math.hpp"
#include <algorithm>
#include <cmath>

namespace pds::geo {

std::vector<Vec2> computeSeamOutline(const Piece& piece) {
    const auto& bd = piece.boundary;
    size_t n = bd.size();
    if (n < 3) return {};

    bool anySeam = false;
    for (const auto& cp : bd) {
        if (cp.seamAllowance > 1e-4) { anySeam = true; break; }
    }
    if (!anySeam) return rawBoundaryPoints(piece);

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
        Vec2 a, b;
        Vec2 nrm;
        double w;
        CornerType cornerAtStart;
    };
    std::vector<OffsetSeg> segs;
    segs.reserve(n * 3);

    for (size_t i = 0; i < n; ++i) {
        const auto& pA = bd[i];
        const auto& pB = bd[(i + 1) % n];
        double w = std::max(0.0, pA.seamAllowance);
        if (!pA.isCurve && !pB.isCurve) {
            if ((pB.pos - pA.pos).length() > 1e-6) {
                Vec2 nr = offsetNormal(pA.pos, pB.pos);
                segs.push_back({pA.pos + nr * w, pB.pos + nr * w, nr, w, pA.cornerType});
            }
        } else {
            Vec2 prev = pA.isCurve ? bd[(i + n - 1) % n].pos : pA.pos;
            Vec2 next = pB.isCurve ? bd[(i + 2) % n].pos : pB.pos;
            Vec2 c1 = pA.isCurve ? (pA.pos + (pB.pos - prev) * (1.0 / 6.0)) : (pA.pos + (pB.pos - pA.pos) * (1.0 / 3.0));
            Vec2 c2 = pB.isCurve ? (pB.pos - (next - pA.pos) * (1.0 / 6.0)) : (pB.pos - (pB.pos - pA.pos) * (1.0 / 3.0));
            double segLen = (pB.pos - pA.pos).length();
            double maxH = segLen * 0.45;
            if ((c1 - pA.pos).length() > maxH && segLen > 1e-6) c1 = pA.pos + (c1 - pA.pos).normalized() * maxH;
            if ((c2 - pB.pos).length() > maxH && segLen > 1e-6) c2 = pB.pos + (c2 - pB.pos).normalized() * maxH;
            auto sampled = sampleCubicBezier(pA.pos, c1, c2, pB.pos, 0.8);
            for (size_t k = 0; k + 1 < sampled.size(); ++k) {
                if ((sampled[k + 1] - sampled[k]).length() > 1e-6) {
                    Vec2 nr = offsetNormal(sampled[k], sampled[k + 1]);
                    CornerType ct = (k == 0) ? pA.cornerType : CornerType::Miter;
                    segs.push_back({sampled[k] + nr * w, sampled[k + 1] + nr * w, nr, w, ct});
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
        auto inter = intersectInfiniteLines(sPrev.a, sPrev.b, sCurr.a, sCurr.b);
        double maxW = std::max(sPrev.w, sCurr.w);
        double miterLimit = std::max(15.0, maxW * (piece.isCutLinePrimary ? 2.2 : 3.0));

        if (!piece.isCutLinePrimary && sCurr.cornerAtStart == CornerType::Square && sCurr.w > 1e-4 && sPrev.w > 1e-4) {
            out.push_back(sPrev.b);
            out.push_back(sCurr.a);
        } else if (!piece.isCutLinePrimary && sCurr.cornerAtStart == CornerType::Step && std::fabs(sPrev.w - sCurr.w) > 0.2) {
            out.push_back(sPrev.b);
            out.push_back(sCurr.a);
        } else if (inter.hit) {
            Vec2 midBase = (sPrev.b - sPrev.nrm * sPrev.w + sCurr.a - sCurr.nrm * sCurr.w) * 0.5;
            if ((inter.point - midBase).length() <= miterLimit) {
                out.push_back(inter.point);
            } else {
                // Clamp long acute miter spikes cleanly (bevel/square)
                out.push_back(sPrev.b);
                out.push_back(sCurr.a);
            }
        } else {
            out.push_back(sCurr.a);
        }
    }

    // Deduplicate near-identical consecutive vertices
    std::vector<Vec2> cleaned;
    cleaned.reserve(out.size());
    for (const auto& p : out) {
        if (!p.isFinite()) continue;
        if (cleaned.empty() || !cleaned.back().nearlyEqual(p, 1e-3)) {
            cleaned.push_back(p);
        }
    }
    if (cleaned.size() >= 2 && cleaned.front().nearlyEqual(cleaned.back(), 1e-3)) {
        cleaned.pop_back();
    }

    // Guard for inward offset on very small/narrow pieces: avoid completely inverted/collapsed polygons
    if (piece.isCutLinePrimary && cleaned.size() >= 3) {
        double origSign = sArea >= 0.0 ? 1.0 : -1.0;
        double newArea = polygonSignedArea(cleaned);
        if (newArea * origSign <= 1.0) {
            // Safely scale raw boundary toward centroid by conservative fraction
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

    // 1-to-1 vertex-preserving boundary shift (true Optitex PDS F5):
    // Keeps exact vertex count, IDs, isCurve flags, seam widths, and corner types.
    // Physical sew & cut contours stay at the EXACT same location across unlimited F5 toggles!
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
            // Smooth clamped average fallback for collinear or ultra-acute vertices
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

    // Preserve seam widths from nearest old boundary segment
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

    // Check winding matches original
    double oldSign = polygonSignedArea(oldPts) >= 0.0 ? 1.0 : -1.0;
    double newSign = polygonSignedArea(newOutline) >= 0.0 ? 1.0 : -1.0;
    if (oldSign * newSign < 0.0) {
        std::reverse(nextBoundary.begin(), nextBoundary.end());
    }

    piece.boundary = std::move(nextBoundary);
    piece.isCutLinePrimary = !piece.isCutLinePrimary;
    piece.seamVisible = true;

    // Remap notches onto nearest segment of the new primary boundary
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
    // Outward when sew-primary, inward when cut-primary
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
            // Reuse exact 1-to-1 vertex-preserving shift via proxy Piece!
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

} // namespace pds::geo
