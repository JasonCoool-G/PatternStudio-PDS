#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace pds::geo {

int movePoints(Piece& piece, const std::vector<EntityId>& ptIds, Vec2 localDelta) {
    if (ptIds.empty() || !localDelta.isFinite()) return 0;
    std::unordered_set<EntityId> set(ptIds.begin(), ptIds.end());
    int moved = 0;
    for (auto& cp : piece.boundary) {
        if (set.count(cp.id)) {
            cp.pos += localDelta;
            ++moved;
        }
    }
    for (auto& in : piece.internals) {
        for (auto& cp : in.points) {
            if (set.count(cp.id)) {
                cp.pos += localDelta;
                ++moved;
            }
        }
    }
    if (moved > 0) rebuildSeamOutline(piece);
    return moved;
}

int moveSegmentProportional(Piece& piece, int startIdx, int endIdx, Vec2 localDelta) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return 0;
    startIdx = ((startIdx % n) + n) % n;
    endIdx = ((endIdx % n) + n) % n;
    std::vector<int> chain;
    int cur = startIdx;
    for (int guard = 0; guard < n; ++guard) {
        chain.push_back(cur);
        if (cur == endIdx) break;
        cur = (cur + 1) % n;
    }
    if (chain.size() < 2) return 0;
    int count = static_cast<int>(chain.size());
    for (int i = 0; i < count; ++i) {
        double w = static_cast<double>(i) / static_cast<double>(count - 1);
        // Smooth bell/linear weight: anchor start (0), max at end (1)
        piece.boundary[chain[i]].pos += localDelta * w;
    }
    rebuildSeamOutline(piece);
    return count;
}

bool moveSegmentParallel(Piece& piece, int segIdx, double offsetMm) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || std::fabs(offsetMm) < 1e-6) return false;
    segIdx = ((segIdx % n) + n) % n;
    int nextIdx = (segIdx + 1) % n;
    Vec2 a = piece.boundary[segIdx].pos;
    Vec2 b = piece.boundary[nextIdx].pos;
    Vec2 d = (b - a).normalized();
    if (d.lengthSq() < 1e-12) return false;
    double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    double windSign = (sArea >= 0.0) ? 1.0 : -1.0;
    Vec2 outNrm{d.y * windSign, -d.x * windSign};
    Vec2 shift = outNrm * offsetMm;
    piece.boundary[segIdx].pos += shift;
    piece.boundary[nextIdx].pos += shift;
    rebuildSeamOutline(piece);
    return true;
}

bool slidePointAlongContour(Piece& piece, int ptIdx, double deltaArcMm) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || ptIdx < 0 || ptIdx >= n) return false;
    Vec2 cur = piece.boundary[ptIdx].pos;
    int targetIdx = (deltaArcMm >= 0.0) ? ((ptIdx + 1) % n) : ((ptIdx + n - 1) % n);
    Vec2 target = piece.boundary[targetIdx].pos;
    Vec2 seg = target - cur;
    double len = seg.length();
    if (len < 1e-6) return false;
    double step = std::min(std::fabs(deltaArcMm), len * 0.9);
    piece.boundary[ptIdx].pos = cur + seg.normalized() * step;
    rebuildSeamOutline(piece);
    return true;
}

EntityId addPointOnSegment(Piece& piece, int segIdx, double t, bool isCurve, uint64_t& nextId) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 2) return kInvalidId;
    segIdx = ((segIdx % n) + n) % n;
    int nextIdx = (segIdx + 1) % n;
    t = clampDouble(t, 0.02, 0.98);
    ContourPoint np;
    np.id = nextId++;
    np.pos = piece.boundary[segIdx].pos + (piece.boundary[nextIdx].pos - piece.boundary[segIdx].pos) * t;
    np.isCurve = isCurve;
    np.seamAllowance = piece.boundary[segIdx].seamAllowance;
    np.cornerType = piece.boundary[segIdx].cornerType;
    piece.boundary.insert(piece.boundary.begin() + segIdx + 1, np);
    // Adjust notch indices after insertion
    for (auto& notch : piece.notches) {
        if (notch.segmentIndex > segIdx) {
            notch.segmentIndex += 1;
        } else if (notch.segmentIndex == segIdx) {
            if (notch.t > t) {
                notch.segmentIndex += 1;
                notch.t = clampDouble((notch.t - t) / (1.0 - t), 0.0, 1.0);
            } else {
                notch.t = clampDouble(notch.t / t, 0.0, 1.0);
            }
        }
    }
    rebuildSeamOutline(piece);
    return np.id;
}

int deletePoints(Piece& piece, const std::vector<EntityId>& ptIds) {
    if (ptIds.empty() || piece.boundary.size() <= 3) return 0;
    std::unordered_set<EntityId> set(ptIds.begin(), ptIds.end());
    int deleted = 0;
    std::vector<ContourPoint> next;
    next.reserve(piece.boundary.size());
    for (size_t i = 0; i < piece.boundary.size(); ++i) {
        if (set.count(piece.boundary[i].id) && (piece.boundary.size() - deleted > 3)) {
            ++deleted;
        } else {
            next.push_back(piece.boundary[i]);
        }
    }
    if (deleted > 0) {
        piece.boundary = std::move(next);
        int m = static_cast<int>(piece.boundary.size());
        for (auto& notch : piece.notches) {
            notch.segmentIndex = notch.segmentIndex % m;
        }
        rebuildSeamOutline(piece);
    }
    return deleted;
}

int togglePointCurve(Piece& piece, const std::vector<EntityId>& ptIds) {
    std::unordered_set<EntityId> set(ptIds.begin(), ptIds.end());
    int changed = 0;
    for (auto& cp : piece.boundary) {
        if (set.count(cp.id)) {
            cp.isCurve = !cp.isCurve;
            ++changed;
        }
    }
    if (changed > 0) rebuildSeamOutline(piece);
    return changed;
}

bool createArcBetweenPoints(Piece& piece, int idxA, int idxB, double bulgeHeightMm, uint64_t& nextId, int segments) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || idxA < 0 || idxA >= n || idxB < 0 || idxB >= n || idxA == idxB) return false;
    Vec2 a = piece.boundary[idxA].pos;
    Vec2 b = piece.boundary[idxB].pos;
    double chordLen = (b - a).length();
    if (chordLen < 1e-4) return false;
    double bulge = (2.0 * bulgeHeightMm) / chordLen;
    auto arcPts = sampleArcByBulge(a, b, bulge, 0.25);
    if (arcPts.size() < 3) return false;
    // Downsample to requested count
    int segs = std::max(2, segments);
    double seam = piece.boundary[idxA].seamAllowance;
    std::vector<ContourPoint> inserted;
    for (int i = 1; i < segs; ++i) {
        double frac = static_cast<double>(i) / segs;
        size_t sIdx = std::min(arcPts.size() - 1, static_cast<size_t>(std::round(frac * (arcPts.size() - 1))));
        inserted.push_back({nextId++, arcPts[sIdx], true, false, seam, CornerType::Miter});
    }
    // Insert right after idxA (if idxB is next in order, keep simple)
    if (idxA < idxB) {
        piece.boundary.erase(piece.boundary.begin() + idxA + 1, piece.boundary.begin() + idxB);
        piece.boundary.insert(piece.boundary.begin() + idxA + 1, inserted.begin(), inserted.end());
    } else {
        piece.boundary.insert(piece.boundary.begin() + idxA + 1, inserted.begin(), inserted.end());
    }
    rebuildSeamOutline(piece);
    return true;
}

bool roundCorner(Piece& piece, int ptIdx, double radiusMm, uint64_t& nextId, int segments) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || ptIdx < 0 || ptIdx >= n || radiusMm <= 0.1) return false;
    int prevIdx = (ptIdx + n - 1) % n;
    int nextIdx = (ptIdx + 1) % n;
    Vec2 p = piece.boundary[ptIdx].pos;
    Vec2 prev = piece.boundary[prevIdx].pos;
    Vec2 next = piece.boundary[nextIdx].pos;
    Vec2 u1 = (prev - p).normalized();
    Vec2 u2 = (next - p).normalized();
    double len1 = (prev - p).length();
    double len2 = (next - p).length();
    double dot = clampDouble(u1.dot(u2), -0.999, 0.999);
    double halfAng = std::acos(dot) * 0.5;
    if (halfAng < 0.05 || halfAng > 1.52) return false;
    double trim = std::min({radiusMm / std::tan(halfAng), len1 * 0.45, len2 * 0.45});
    if (trim < 0.2) return false;
    Vec2 t1 = p + u1 * trim;
    Vec2 t2 = p + u2 * trim;
    double seam = piece.boundary[ptIdx].seamAllowance;
    int segs = std::max(3, segments);
    std::vector<ContourPoint> arc;
    for (int i = 0; i <= segs; ++i) {
        double s = static_cast<double>(i) / segs;
        double oms = 1.0 - s;
        // Quadratic Bezier fillet tangent to both edges
        Vec2 q = t1 * (oms * oms) + p * (2.0 * oms * s) + t2 * (s * s);
        arc.push_back({nextId++, q, (i > 0 && i < segs), false, seam, CornerType::Miter});
    }
    piece.boundary.erase(piece.boundary.begin() + ptIdx);
    piece.boundary.insert(piece.boundary.begin() + ptIdx, arc.begin(), arc.end());
    rebuildSeamOutline(piece);
    return true;
}

int alignPoints(Piece& piece, const std::vector<EntityId>& ptIds, bool alignHorizontal, double refCoord) {
    std::unordered_set<EntityId> set(ptIds.begin(), ptIds.end());
    int changed = 0;
    for (auto& cp : piece.boundary) {
        if (set.count(cp.id)) {
            if (alignHorizontal) cp.pos.y = refCoord;
            else cp.pos.x = refCoord;
            ++changed;
        }
    }
    if (changed > 0) rebuildSeamOutline(piece);
    return changed;
}

EntityId addNotch(Piece& piece, int segIdx, double t, NotchType type, double depthMm, double widthMm, uint64_t& nextId) {
    if (piece.boundary.size() < 2) return kInvalidId;
    int n = static_cast<int>(piece.boundary.size());
    Notch nt;
    nt.id = nextId++;
    nt.segmentIndex = ((segIdx % n) + n) % n;
    nt.t = clampDouble(t, 0.0, 1.0);
    nt.type = type;
    nt.depthMm = std::max(1.0, depthMm);
    nt.widthMm = std::max(1.0, widthMm);
    piece.notches.push_back(nt);
    return nt.id;
}

bool deleteNotch(Piece& piece, EntityId notchId) {
    auto it = std::remove_if(piece.notches.begin(), piece.notches.end(), [&](const Notch& n) { return n.id == notchId; });
    if (it == piece.notches.end()) return false;
    piece.notches.erase(it, piece.notches.end());
    return true;
}

EntityId addDrillHole(Piece& piece, Vec2 localPos, double radiusMm, const std::string& label, uint64_t& nextId) {
    DrillHole h;
    h.id = nextId++;
    h.pos = localPos;
    h.radiusMm = std::max(0.5, radiusMm);
    h.label = label;
    piece.drillHoles.push_back(h);
    return h.id;
}

bool deleteDrillHole(Piece& piece, EntityId holeId) {
    auto it = std::remove_if(piece.drillHoles.begin(), piece.drillHoles.end(), [&](const DrillHole& h) { return h.id == holeId; });
    if (it == piece.drillHoles.end()) return false;
    piece.drillHoles.erase(it, piece.drillHoles.end());
    return true;
}

EntityId addInternalLine(Piece& piece, const std::vector<Vec2>& localPts, bool closed, InternalKind kind, const std::string& name, uint64_t& nextId) {
    if (localPts.size() < 2) return kInvalidId;
    InternalShape sh;
    sh.id = nextId++;
    sh.closed = closed;
    sh.kind = kind;
    sh.name = name;
    for (const auto& p : localPts) {
        sh.points.push_back({nextId++, p, false, false, 0.0, CornerType::Miter});
    }
    piece.internals.push_back(sh);
    return sh.id;
}

EntityId addInternalCircle(Piece& piece, Vec2 centerLocal, double radiusMm, uint64_t& nextId, int segments) {
    double r = std::max(1.0, radiusMm);
    int segs = std::max(8, segments);
    std::vector<Vec2> pts;
    pts.reserve(segs);
    for (int i = 0; i < segs; ++i) {
        double ang = (2.0 * kPi * i) / segs;
        pts.emplace_back(centerLocal.x + r * std::cos(ang), centerLocal.y + r * std::sin(ang));
    }
    return addInternalLine(piece, pts, true, InternalKind::Cutout, "内部圆", nextId);
}

EntityId addParallelInternal(Piece& piece, int segIdx, double offsetMm, uint64_t& nextId) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return kInvalidId;
    segIdx = ((segIdx % n) + n) % n;
    Vec2 a = piece.boundary[segIdx].pos;
    Vec2 b = piece.boundary[(segIdx + 1) % n].pos;
    Vec2 d = (b - a).normalized();
    if (d.lengthSq() < 1e-12) return kInvalidId;
    double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    Vec2 inward = (sArea >= 0.0) ? Vec2{-d.y, d.x} : Vec2{d.y, -d.x};
    Vec2 shift = inward * offsetMm;
    return addInternalLine(piece, {a + shift, b + shift}, false, InternalKind::Reference, "平行内部线", nextId);
}

bool extendInternalToBoundary(Piece& piece, EntityId internalId, bool extendStart, bool extendEnd) {
    InternalShape* target = nullptr;
    for (auto& in : piece.internals) {
        if (in.id == internalId) { target = &in; break; }
    }
    if (!target || target->points.size() < 2 || target->closed) return false;
    auto poly = rawBoundaryPoints(piece);
    size_t n = poly.size();
    if (n < 3) return false;
    bool changed = false;

    auto castRay = [&](Vec2 origin, Vec2 dir, Vec2& outHit) -> bool {
        double bestT = 1e18;
        bool found = false;
        Vec2 farPt = origin + dir * 10000.0;
        for (size_t i = 0; i < n; ++i) {
            auto inter = intersectSegments(origin, farPt, poly[i], poly[(i + 1) % n], 1e-5);
            if (inter.hit && inter.tA > 1e-4 && inter.tA * 10000.0 < bestT) {
                bestT = inter.tA * 10000.0;
                outHit = inter.point;
                found = true;
            }
        }
        return found;
    };

    if (extendStart) {
        Vec2 dir = (target->points[0].pos - target->points[1].pos).normalized();
        Vec2 hit;
        if (castRay(target->points[0].pos, dir, hit)) {
            target->points[0].pos = hit;
            changed = true;
        }
    }
    if (extendEnd) {
        size_t m = target->points.size();
        Vec2 dir = (target->points[m - 1].pos - target->points[m - 2].pos).normalized();
        Vec2 hit;
        if (castRay(target->points[m - 1].pos, dir, hit)) {
            target->points[m - 1].pos = hit;
            changed = true;
        }
    }
    return changed;
}

bool deleteInternal(Piece& piece, EntityId internalId) {
    auto it = std::remove_if(piece.internals.begin(), piece.internals.end(), [&](const InternalShape& s) { return s.id == internalId; });
    if (it == piece.internals.end()) return false;
    piece.internals.erase(it, piece.internals.end());
    return true;
}

EntityId createDart(Piece& piece, int segIdx, double t, double widthMm, double depthMm, uint64_t& nextId) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return kInvalidId;
    segIdx = ((segIdx % n) + n) % n;
    t = clampDouble(t, 0.1, 0.9);
    Vec2 a = piece.boundary[segIdx].pos;
    Vec2 b = piece.boundary[(segIdx + 1) % n].pos;
    Vec2 d = (b - a).normalized();
    if (d.lengthSq() < 1e-12) return kInvalidId;
    double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    Vec2 inward = (sArea >= 0.0) ? Vec2{-d.y, d.x} : Vec2{d.y, -d.x};
    Vec2 center = a + (b - a) * t;
    double halfW = std::max(2.0, widthMm * 0.5);
    Vec2 leg1 = center - d * halfW;
    Vec2 leg2 = center + d * halfW;
    Vec2 apex = center + inward * std::max(10.0, depthMm);
    EntityId id = addInternalLine(piece, {leg1, apex, leg2}, false, InternalKind::Dart, "省道", nextId);
    addDrillHole(piece, apex, 1.5, "省尖钻眼", nextId);
    return id;
}

bool rotateDart(Piece& piece, EntityId dartId, int targetSegIdx, double targetT, uint64_t& nextId) {
    InternalShape* dart = nullptr;
    for (auto& in : piece.internals) {
        if (in.id == dartId && in.kind == InternalKind::Dart && in.points.size() >= 3) {
            dart = &in;
            break;
        }
    }
    if (!dart) return false;
    Vec2 apex = dart->points[1].pos;
    double oldWidth = (dart->points[2].pos - dart->points[0].pos).length();
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return false;
    targetSegIdx = ((targetSegIdx % n) + n) % n;
    Vec2 a = piece.boundary[targetSegIdx].pos;
    Vec2 b = piece.boundary[(targetSegIdx + 1) % n].pos;
    Vec2 d = (b - a).normalized();
    if (d.lengthSq() < 1e-12) return false;
    Vec2 newCenter = a + (b - a) * clampDouble(targetT, 0.1, 0.9);
    dart->points[0].pos = newCenter - d * (oldWidth * 0.5);
    dart->points[1].pos = apex;
    dart->points[2].pos = newCenter + d * (oldWidth * 0.5);
    dart->name = "已转移省道";
    (void)nextId;
    return true;
}

EntityId addTextAnnotation(Piece& piece, Vec2 localPos, const std::string& text, double fontSizeMm, double angleDeg, uint64_t& nextId) {
    TextAnnotation tx;
    tx.id = nextId++;
    tx.pos = localPos;
    tx.text = text;
    tx.fontSizeMm = std::max(4.0, fontSizeMm);
    tx.angleDeg = angleDeg;
    piece.texts.push_back(tx);
    return tx.id;
}

std::optional<std::pair<Piece, Piece>> cutPieceByLine(const Piece& piece, Vec2 localP1, Vec2 localP2, uint64_t& nextId) {
    auto pts = rawBoundaryPoints(piece);
    int n = static_cast<int>(pts.size());
    if (n < 3 || (localP2 - localP1).length() < 1e-4) return std::nullopt;

    Vec2 dir = (localP2 - localP1).normalized();
    Vec2 farA = localP1 - dir * 5000.0;
    Vec2 farB = localP2 + dir * 5000.0;

    struct Hit {
        int segIdx;
        double t;
        Vec2 pos;
    };
    std::vector<Hit> hits;
    for (int i = 0; i < n; ++i) {
        auto inter = intersectSegments(farA, farB, pts[i], pts[(i + 1) % n], 1e-6);
        if (inter.hit) {
            bool dup = false;
            for (const auto& h : hits) {
                if (h.pos.nearlyEqual(inter.point, 0.2)) { dup = true; break; }
            }
            if (!dup) hits.push_back({i, clampDouble(inter.tB, 0.0, 1.0), inter.point});
        }
    }
    if (hits.size() < 2) return std::nullopt;
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (a.segIdx != b.segIdx) return a.segIdx < b.segIdx;
        return a.t < b.t;
    });
    Hit h1 = hits[0];
    Hit h2 = hits[1];

    double seam = piece.boundary[0].seamAllowance;
    auto makeChild = [&](const std::string& suffix, double offsetX) {
        Piece c;
        c.id = nextId++;
        c.name = piece.name + suffix;
        c.code = piece.code;
        c.fabricType = piece.fabricType;
        c.quantityPerSet = piece.quantityPerSet;
        c.isPairMirrored = piece.isPairMirrored;
        c.seamVisible = piece.seamVisible;
        c.transform = piece.transform;
        c.transform.translation.x += offsetX;
        return c;
    };

    Piece pA = makeChild("_A", -15.0);
    Piece pB = makeChild("_B", 15.0);

    // Side A: h1 -> vertices (h1.seg+1 .. h2.seg) -> h2
    pA.boundary.push_back({nextId++, h1.pos, false, false, seam, CornerType::Miter});
    int cur = (h1.segIdx + 1) % n;
    for (int guard = 0; guard < n; ++guard) {
        pA.boundary.push_back({nextId++, pts[cur], piece.boundary[cur].isCurve, false, piece.boundary[cur].seamAllowance, CornerType::Miter});
        if (cur == h2.segIdx) break;
        if (h1.segIdx == h2.segIdx) break;
        cur = (cur + 1) % n;
    }
    pA.boundary.push_back({nextId++, h2.pos, false, false, seam, CornerType::Miter});

    // Side B: h2 -> vertices (h2.seg+1 .. h1.seg) -> h1
    pB.boundary.push_back({nextId++, h2.pos, false, false, seam, CornerType::Miter});
    cur = (h2.segIdx + 1) % n;
    for (int guard = 0; guard < n; ++guard) {
        pB.boundary.push_back({nextId++, pts[cur], piece.boundary[cur].isCurve, false, piece.boundary[cur].seamAllowance, CornerType::Miter});
        if (cur == h1.segIdx) break;
        cur = (cur + 1) % n;
    }
    pB.boundary.push_back({nextId++, h1.pos, false, false, seam, CornerType::Miter});

    auto cleanPoly = [](Piece& pc) {
        std::vector<ContourPoint> out;
        for (const auto& cp : pc.boundary) {
            if (out.empty() || !out.back().pos.nearlyEqual(cp.pos, 0.2)) out.push_back(cp);
        }
        if (out.size() >= 2 && out.front().pos.nearlyEqual(out.back().pos, 0.2)) out.pop_back();
        pc.boundary = std::move(out);
    };
    cleanPoly(pA);
    cleanPoly(pB);
    if (pA.boundary.size() < 3 || pB.boundary.size() < 3) return std::nullopt;
    if (polygonArea(rawBoundaryPoints(pA)) < 1.0 || polygonArea(rawBoundaryPoints(pB)) < 1.0) return std::nullopt;

    ensureCCWWinding(pA);
    ensureCCWWinding(pB);
    resetGrainlineCenter(pA);
    resetGrainlineCenter(pB);
    rebuildSeamOutline(pA);
    rebuildSeamOutline(pB);
    return std::make_pair(std::move(pA), std::move(pB));
}

std::optional<std::pair<Piece, Piece>> cutPieceByInternal(const Piece& piece, EntityId internalId, uint64_t& nextId) {
    for (const auto& in : piece.internals) {
        if (in.id == internalId && in.points.size() >= 2) {
            return cutPieceByLine(piece, in.points.front().pos, in.points.back().pos, nextId);
        }
    }
    return std::nullopt;
}

std::optional<Piece> joinPieces(const Piece& a, int segA, const Piece& b, int segB, uint64_t& nextId) {
    int na = static_cast<int>(a.boundary.size());
    int nb = static_cast<int>(b.boundary.size());
    if (na < 3 || nb < 3) return std::nullopt;
    segA = ((segA % na) + na) % na;
    segB = ((segB % nb) + nb) % nb;

    // Align segment B (reversed) onto segment A in A's local frame
    Vec2 a0 = a.boundary[segA].pos;
    Vec2 a1 = a.boundary[(segA + 1) % na].pos;
    Vec2 b0 = b.boundary[segB].pos;
    Vec2 b1 = b.boundary[(segB + 1) % nb].pos;

    Vec2 dirA = a1 - a0;
    Vec2 dirBRev = b0 - b1; // Match b1->a0 and b0->a1 for outward seam join
    double angA = std::atan2(dirA.y, dirA.x);
    double angB = std::atan2(dirBRev.y, dirBRev.x);
    double rot = angA - angB;

    auto mapB = [&](const Vec2& p) {
        return (p - b1).rotated(rot) + a0;
    };

    Piece merged;
    merged.id = nextId++;
    merged.name = a.name + "+" + b.name;
    merged.fabricType = a.fabricType;
    merged.quantityPerSet = a.quantityPerSet;
    merged.isPairMirrored = a.isPairMirrored;
    merged.seamVisible = a.seamVisible;
    merged.transform = a.transform;

    // Walk A from (segA+1) around to segA
    for (int k = 1; k <= na; ++k) {
        int idx = (segA + k) % na;
        auto cp = a.boundary[idx];
        cp.id = nextId++;
        merged.boundary.push_back(cp);
    }
    // Walk B from (segB+2) around to (segB-1) skipping shared edge (segB, segB+1)
    for (int k = 2; k < nb; ++k) {
        int idx = (segB + k) % nb;
        auto cp = b.boundary[idx];
        cp.id = nextId++;
        cp.pos = mapB(cp.pos);
        merged.boundary.push_back(cp);
    }
    ensureCCWWinding(merged);
    resetGrainlineCenter(merged);
    rebuildSeamOutline(merged);
    return merged;
}

bool foldHalfPiece(Piece& piece, int axisSegIdx) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return false;
    piece.isHalfFolded = true;
    piece.halfAxisSegIndex = ((axisSegIdx % n) + n) % n;
    return true;
}

bool unfoldHalfPiece(Piece& piece, uint64_t& nextId) {
    if (!piece.isHalfFolded || piece.boundary.size() < 3) return false;
    int n = static_cast<int>(piece.boundary.size());
    int ax = ((piece.halfAxisSegIndex % n) + n) % n;
    Vec2 a = piece.boundary[ax].pos;
    Vec2 b = piece.boundary[(ax + 1) % n].pos;

    std::vector<ContourPoint> unfolded;
    unfolded.reserve(n * 2);
    // Original chain starting at ax+1 going around to ax
    for (int k = 1; k <= n; ++k) {
        unfolded.push_back(piece.boundary[(ax + k) % n]);
    }
    // Mirrored chain going back from ax-1 to ax+2
    for (int k = 1; k <= n - 2; ++k) {
        int idx = (ax - k + n) % n;
        ContourPoint mp = piece.boundary[idx];
        mp.id = nextId++;
        mp.pos = reflectAcrossLine(mp.pos, a, b);
        unfolded.push_back(mp);
    }
    piece.boundary = std::move(unfolded);
    piece.isHalfFolded = false;
    piece.halfAxisSegIndex = -1;
    ensureCCWWinding(piece);
    resetGrainlineCenter(piece);
    rebuildSeamOutline(piece);
    return true;
}

std::optional<Piece> buildPieceFromInternal(const Piece& piece, EntityId internalId, uint64_t& nextId) {
    for (const auto& in : piece.internals) {
        if (in.id == internalId && in.points.size() >= 3) {
            Piece np;
            np.id = nextId++;
            np.name = piece.name + "_提取片";
            np.fabricType = piece.fabricType;
            np.seamVisible = true;
            np.transform = piece.transform;
            np.transform.translation.x += 40.0;
            for (const auto& cp : in.points) {
                ContourPoint c = cp;
                c.id = nextId++;
                c.seamAllowance = 10.0;
                np.boundary.push_back(c);
            }
            ensureCCWWinding(np);
            resetGrainlineCenter(np);
            rebuildSeamOutline(np);
            return np;
        }
    }
    return std::nullopt;
}

void rotatePiece(Piece& piece, double deltaDeg) {
    piece.transform.rotationRad += deltaDeg * kPi / 180.0;
}

void flipPieceHorizontal(Piece& piece) {
    piece.transform.mirrorX = !piece.transform.mirrorX;
}

void flipPieceVertical(Piece& piece) {
    piece.transform.mirrorX = !piece.transform.mirrorX;
    piece.transform.rotationRad += kPi;
}

bool rotateSegmentHorizontal(Piece& piece, int segIdx) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 2) return false;
    segIdx = ((segIdx % n) + n) % n;
    Vec2 d = piece.transform.applyVector(piece.boundary[(segIdx + 1) % n].pos - piece.boundary[segIdx].pos);
    double ang = std::atan2(d.y, d.x);
    piece.transform.rotationRad -= ang;
    return true;
}

bool rotateSegmentVertical(Piece& piece, int segIdx) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 2) return false;
    segIdx = ((segIdx % n) + n) % n;
    Vec2 d = piece.transform.applyVector(piece.boundary[(segIdx + 1) % n].pos - piece.boundary[segIdx].pos);
    double ang = std::atan2(d.y, d.x);
    piece.transform.rotationRad += (kPi * 0.5 - ang);
    return true;
}

void alignPieceToGrainline(Piece& piece) {
    Vec2 d = piece.transform.applyVector(piece.grainline.end - piece.grainline.start);
    if (d.lengthSq() < 1e-8) return;
    double ang = std::atan2(d.y, d.x);
    piece.transform.rotationRad -= ang;
}

void setGrainline(Piece& piece, Vec2 localStart, Vec2 localEnd, GrainConstraint constraint) {
    piece.grainline.start = localStart;
    piece.grainline.end = localEnd;
    piece.grainline.constraint = constraint;
    piece.grainline.visible = true;
}

void resetGrainlineCenter(Piece& piece) {
    BBox b = computeBBox(rawBoundaryPoints(piece));
    if (!b.valid()) return;
    Vec2 c = b.center();
    double halfLen = std::max(25.0, b.height() * 0.3);
    piece.grainline.start = {c.x, c.y - halfLen};
    piece.grainline.end = {c.x, c.y + halfLen};
    piece.grainline.visible = true;
}

void setVerticalGrainline(Piece& piece) {
    resetGrainlineCenter(piece);
    BBox b = computeBBox(rawBoundaryPoints(piece));
    if (!b.valid()) return;
    Vec2 c = b.center();
    double halfLen = std::max(25.0, b.height() * 0.32);
    piece.grainline.start = {c.x, c.y - halfLen};
    piece.grainline.end = {c.x, c.y + halfLen};
    piece.grainline.visible = true;
}

EntityId createPleat(Piece& piece, int segIdx, double t, double pleatDepthMm, bool boxPleat, uint64_t& nextId) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return kInvalidId;
    segIdx = ((segIdx % n) + n) % n;
    t = clampDouble(t, 0.1, 0.9);
    const double depth = std::max(4.0, pleatDepthMm);
    const double spreadTotal = boxPleat ? (depth * 4.0) : (depth * 2.0);

    Vec2 a = piece.boundary[segIdx].pos;
    Vec2 b = piece.boundary[(segIdx + 1) % n].pos;
    Vec2 d = (b - a).normalized();
    if (d.lengthSq() < 1e-12) return kInvalidId;
    double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    Vec2 inward = (sArea >= 0.0) ? Vec2{-d.y, d.x} : Vec2{d.y, -d.x};
    Vec2 center = a + (b - a) * t;

    // Shift vertices on the positive half-plane of the pleat axis by spreadTotal along d
    auto sideOfAxis = [&](const Vec2& p) { return (p - center).dot(d); };
    for (auto& cp : piece.boundary) {
        if (sideOfAxis(cp.pos) > 1e-3) {
            cp.pos += d * spreadTotal;
        }
    }
    for (auto& in : piece.internals) {
        for (auto& cp : in.points) {
            if (sideOfAxis(cp.pos) > 1e-3) cp.pos += d * spreadTotal;
        }
    }
    for (auto& dh : piece.drillHoles) {
        if (sideOfAxis(dh.pos) > 1e-3) dh.pos += d * spreadTotal;
    }

    // Insert pleat fold notch markers along the split edge
    BBox bb = computeBBox(rawBoundaryPoints(piece));
    double lineLen = std::max(40.0, std::min(bb.width(), bb.height()) * 0.85);
    addNotch(piece, segIdx, t, NotchType::Slit, 5.0, 2.0, nextId);
    Vec2 fStart = center + d * (spreadTotal * 0.5);
    Vec2 fEnd = fStart + inward * lineLen;
    EntityId pleatId = addInternalLine(piece, {fStart, fEnd}, false, InternalKind::PleatLine,
                                       boxPleat ? "工字褶线" : "刀褶线", nextId);
    // Side fold guide lines
    addInternalLine(piece, {center, center + inward * lineLen}, false, InternalKind::PleatLine, "褶位边线", nextId);
    addInternalLine(piece, {center + d * spreadTotal, center + d * spreadTotal + inward * lineLen}, false,
                    InternalKind::PleatLine, "褶位边线", nextId);
    if (boxPleat) {
        Vec2 q1 = center + d * (spreadTotal * 0.25);
        Vec2 q3 = center + d * (spreadTotal * 0.75);
        addInternalLine(piece, {q1, q1 + inward * lineLen}, false, InternalKind::PleatLine, "折痕线", nextId);
        addInternalLine(piece, {q3, q3 + inward * lineLen}, false, InternalKind::PleatLine, "折痕线", nextId);
    }

    resetGrainlineCenter(piece);
    rebuildSeamOutline(piece);
    return pleatId;
}

bool addFullnessSlashSpread(Piece& piece, Vec2 localSlashStart, Vec2 localSlashEnd, double spreadMm, uint64_t& nextId) {
    if (piece.boundary.size() < 3 || std::fabs(spreadMm) < 0.5) return false;
    Vec2 axis = localSlashStart - localSlashEnd;
    double slashLen = axis.length();
    if (slashLen < 1.0) return false;
    double theta = 2.0 * std::atan2(spreadMm * 0.5, slashLen);
    Vec2 dir = axis.normalized();
    Vec2 sideN = dir.perp();

    // Rotate all vertices on the positive side of the slash line around hinge localSlashEnd
    int moved = 0;
    for (auto& cp : piece.boundary) {
        if ((cp.pos - localSlashEnd).dot(sideN) > 1e-3) {
            cp.pos = localSlashEnd + (cp.pos - localSlashEnd).rotated(theta);
            ++moved;
        }
    }
    if (moved == 0) return false;
    addInternalLine(piece, {localSlashEnd, localSlashStart}, false, InternalKind::Reference, "加容位剪开线", nextId);
    rebuildSeamOutline(piece);
    return true;
}

bool closeDart(Piece& piece, EntityId dartId) {
    int foundIdx = -1;
    for (size_t i = 0; i < piece.internals.size(); ++i) {
        if (piece.internals[i].id == dartId &&
            piece.internals[i].kind == InternalKind::Dart &&
            piece.internals[i].points.size() >= 3) {
            foundIdx = static_cast<int>(i);
            break;
        }
    }
    if (foundIdx < 0) return false;

    const auto& dart = piece.internals[foundIdx];
    Vec2 leg1 = dart.points[0].pos;
    Vec2 apex = dart.points[1].pos;
    Vec2 leg2 = dart.points[2].pos;
    Vec2 v1 = leg1 - apex;
    Vec2 v2 = leg2 - apex;
    if (v1.lengthSq() < 1e-6 || v2.lengthSq() < 1e-6) return false;

    double a1 = std::atan2(v1.y, v1.x);
    double a2 = std::atan2(v2.y, v2.x);
    double dAng = a1 - a2;
    while (dAng > kPi) dAng -= 2.0 * kPi;
    while (dAng < -kPi) dAng += 2.0 * kPi;

    Vec2 midDir = (v1.normalized() + v2.normalized()).normalized();
    Vec2 sideN = midDir.perp();
    double sideLeg2 = v2.dot(sideN);
    for (auto& cp : piece.boundary) {
        double side = (cp.pos - apex).dot(sideN);
        if (side * sideLeg2 > 1e-3) {
            cp.pos = apex + (cp.pos - apex).rotated(dAng);
        }
    }
    piece.internals.erase(piece.internals.begin() + foundIdx);
    rebuildSeamOutline(piece);
    return true;
}

bool closeHalfPiece(Piece& piece, int axisSegIdx, uint64_t& nextId) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 4) return false;
    BBox bb = computeBBox(rawBoundaryPoints(piece));
    if (!bb.valid() || bb.width() < 2.0 || bb.height() < 2.0) return false;

    // Cut along vertical center axis passing through piece center (or midpoint of axisSegIdx if vertical)
    double midX = bb.center().x;
    Vec2 p1{midX, bb.minY - 50.0};
    Vec2 p2{midX, bb.maxY + 50.0};
    auto cutRes = cutPieceByLine(piece, p1, p2, nextId);
    if (!cutRes.has_value()) {
        // Fallback: try horizontal center line
        double midY = bb.center().y;
        cutRes = cutPieceByLine(piece, {bb.minX - 50.0, midY}, {bb.maxX + 50.0, midY}, nextId);
        if (!cutRes.has_value()) return false;
    }

    // Keep the larger (or left) half cleanly in-place
    Piece half = std::move(cutRes->first);
    half.id = piece.id;
    half.name = piece.name;
    half.transform = piece.transform;
    half.isHalfFolded = true;
    // Locate the cut edge on the centerline
    int bestAx = 0;
    double bestDx = 1e30;
    int hn = static_cast<int>(half.boundary.size());
    for (int i = 0; i < hn; ++i) {
        double cx = 0.5 * (half.boundary[i].pos.x + half.boundary[(i + 1) % hn].pos.x);
        double dx = std::fabs(cx - midX);
        if (dx < bestDx) { bestDx = dx; bestAx = i; }
    }
    half.halfAxisSegIndex = bestAx;
    (void)axisSegIdx;
    ensureCCWWinding(half);
    resetGrainlineCenter(half);
    rebuildSeamOutline(half);
    piece = std::move(half);
    return true;
}

int cleanupRedundantPoints(Piece& piece, double collinearTolMm) {
    if (piece.boundary.size() <= 3) return 0;
    int removed = 0;
    bool changed = true;
    while (changed && piece.boundary.size() > 3) {
        changed = false;
        size_t n = piece.boundary.size();
        for (size_t i = 0; i < n; ++i) {
            const auto& prev = piece.boundary[(i + n - 1) % n];
            const auto& curr = piece.boundary[i];
            const auto& next = piece.boundary[(i + 1) % n];
            // Never remove curve control points or endpoints with different seam allowances
            if (curr.isCurve) continue;
            if ((curr.pos - prev.pos).length() < 0.05) {
                piece.boundary.erase(piece.boundary.begin() + static_cast<ptrdiff_t>(i));
                ++removed;
                changed = true;
                break;
            }
            if (std::fabs(prev.seamAllowance - curr.seamAllowance) < 1e-3 && !prev.isCurve && !next.isCurve) {
                auto sh = pointToSegment(curr.pos, prev.pos, next.pos);
                if (sh.dist <= collinearTolMm && sh.t > 0.0 && sh.t < 1.0) {
                    piece.boundary.erase(piece.boundary.begin() + static_cast<ptrdiff_t>(i));
                    ++removed;
                    changed = true;
                    break;
                }
            }
        }
    }
    if (removed > 0) {
        int m = static_cast<int>(piece.boundary.size());
        for (auto& nt : piece.notches) nt.segmentIndex = nt.segmentIndex % m;
        rebuildSeamOutline(piece);
    }
    return removed;
}

bool convertInternalToSeam(Piece& piece, EntityId internalId, uint64_t& nextId) {
    int foundIdx = -1;
    for (size_t i = 0; i < piece.internals.size(); ++i) {
        if (piece.internals[i].id == internalId && piece.internals[i].points.size() >= 3) {
            foundIdx = static_cast<int>(i);
            break;
        }
    }
    if (foundIdx < 0) return false;
    auto oldCut = rawBoundaryPoints(piece);
    auto inPts = piece.internals[foundIdx].points;
    // Estimate average seam offset between internal loop and existing outer boundary
    double sumDist = 0.0;
    size_t oldN = oldCut.size();
    for (const auto& cp : inPts) {
        double bestD = 1e30;
        for (size_t s = 0; s < oldN; ++s) {
            bestD = std::min(bestD, pointToSegment(cp.pos, oldCut[s], oldCut[(s + 1) % oldN]).dist);
        }
        sumDist += bestD;
    }
    double avgSeam = clampDouble(sumDist / static_cast<double>(inPts.size()), 1.0, 60.0);
    std::vector<ContourPoint> nextBd;
    nextBd.reserve(inPts.size());
    for (auto cp : inPts) {
        cp.id = nextId++;
        cp.seamAllowance = avgSeam;
        cp.cornerType = CornerType::Miter;
        nextBd.push_back(cp);
    }
    piece.boundary = std::move(nextBd);
    piece.internals.erase(piece.internals.begin() + foundIdx);
    piece.isCutLinePrimary = false;
    piece.seamVisible = true;
    ensureCCWWinding(piece);
    rebuildSeamOutline(piece);
    return true;
}

int arrangeWorkspacePieces(PatternDocument& doc, double gapMm, double maxRowWidthMm) {
    const double gap = std::max(5.0, gapMm);
    const double maxW = std::max(300.0, maxRowWidthMm);
    double curX = 0.0;
    double curY = 0.0;
    double rowH = 0.0;
    int moved = 0;

    for (auto& pc : doc.pieces) {
        if (!pc.visible) continue;
        BBox bb = pieceWorldBBox(pc);
        if (!bb.valid()) continue;
        double pw = bb.width();
        double ph = bb.height();
        if (curX > 0.0 && curX + pw > maxW) {
            curX = 0.0;
            curY += rowH + gap;
            rowH = 0.0;
        }
        Vec2 delta{curX - bb.minX, curY - bb.minY};
        pc.transform.translation += delta;
        curX += pw + gap;
        rowH = std::max(rowH, ph);
        ++moved;
    }
    return moved;
}

int mirrorInternalsAcrossSegment(Piece& piece, int segIdx, uint64_t& nextId) {
    int n = static_cast<int>(piece.boundary.size());
    if (n < 2 || piece.internals.empty()) return 0;
    segIdx = ((segIdx % n) + n) % n;
    Vec2 a = piece.boundary[segIdx].pos;
    Vec2 b = piece.boundary[(segIdx + 1) % n].pos;
    size_t origCount = piece.internals.size();
    int added = 0;
    for (size_t i = 0; i < origCount; ++i) {
        InternalShape copy = piece.internals[i];
        copy.id = nextId++;
        copy.name += "_镜像";
        for (auto& cp : copy.points) {
            cp.id = nextId++;
            cp.pos = reflectAcrossLine(cp.pos, a, b);
        }
        piece.internals.push_back(std::move(copy));
        ++added;
    }
    return added;
}

MeasureResult measureDistance(Vec2 a, Vec2 b) {
    MeasureResult r;
    Vec2 d = b - a;
    r.dxMm = d.x;
    r.dyMm = d.y;
    r.straightDistMm = d.length();
    r.angleDeg = normalizeAngleDeg(std::atan2(d.y, d.x) * 180.0 / kPi);
    return r;
}

SegmentCompareResult compareSegments(const Piece& a, int segA, const Piece& b, int segB) {
    SegmentCompareResult r;
    r.lengthAMm = segmentArcLength(a, segA);
    r.lengthBMm = segmentArcLength(b, segB);
    r.diffMm = r.lengthBMm - r.lengthAMm;
    if (r.lengthAMm > 1e-6) {
        r.easePercent = (r.diffMm / r.lengthAMm) * 100.0;
    }
    return r;
}

WalkResult computeWalkPose(const Piece& stationary, int segS, double distS,
                           const Piece& walking, int segW, double distW, bool clockwise) {
    WalkResult res;
    int ns = static_cast<int>(stationary.boundary.size());
    int nw = static_cast<int>(walking.boundary.size());
    if (ns < 2 || nw < 2) return res;
    segS = ((segS % ns) + ns) % ns;
    segW = ((segW % nw) + nw) % nw;

    Vec2 sA = stationary.transform.apply(stationary.boundary[segS].pos);
    Vec2 sB = stationary.transform.apply(stationary.boundary[(segS + 1) % ns].pos);
    double sLen = (sB - sA).length();
    if (sLen < 1e-6) return res;
    double ts = clampDouble(distS / sLen, 0.0, 1.0);
    Vec2 contactS = sA + (sB - sA) * ts;
    Vec2 tanS = (sB - sA).normalized() * (clockwise ? 1.0 : -1.0);

    Vec2 wA = walking.boundary[segW].pos;
    Vec2 wB = walking.boundary[(segW + 1) % nw].pos;
    double wLen = (wB - wA).length();
    if (wLen < 1e-6) return res;
    double tw = clampDouble(distW / wLen, 0.0, 1.0);
    Vec2 contactWLocal = wA + (wB - wA) * tw;
    Vec2 tanWLocal = (wB - wA).normalized();

    double targetAngle = std::atan2(tanS.y, tanS.x);
    double localAngle = std::atan2(tanWLocal.y, tanWLocal.x);
    Transform2D wt;
    wt.rotationRad = targetAngle - localAngle;
    wt.mirrorX = walking.transform.mirrorX;
    Vec2 rotatedLocal = wt.applyVector(contactWLocal);
    wt.translation = contactS - rotatedLocal;

    res.valid = true;
    res.walkingWorldTransform = wt;
    res.contactPointWorld = contactS;
    res.stationaryLengthMm = segmentArcLength(stationary, segS);
    res.walkingLengthMm = segmentArcLength(walking, segW);
    res.diffMm = res.walkingLengthMm - res.stationaryLengthMm;
    return res;
}

namespace {

struct ContourPolylineTable {
    std::vector<Vec2> ptsLocal;
    std::vector<double> cumArc; // size = n + 1, cumArc[n] = total perimeter
    std::vector<int> segIdx;    // boundary segment index for each sub-edge
    std::vector<double> segT0;
    std::vector<double> segT1;
    double windSign = 1.0;      // +1 CCW, -1 CW (in local coords)
    double totalArc = 0.0;
};

double wrapArcLen(double s, double total) {
    if (total <= 1e-9) return 0.0;
    double r = std::fmod(s, total);
    if (r < 0.0) r += total;
    return r;
}

ContourPolylineTable buildContourTable(const Piece& piece, bool useSewLine) {
    ContourPolylineTable tbl;
    const auto& bd = piece.boundary;
    size_t n = bd.size();
    if (n < 2) return tbl;

    // For consistent segment/t notch mapping, tessellate primary boundary when not swapped
    // (or when cut-primary and caller requested sew line, use sew line polyline directly).
    const bool useSecondary = useSewLine && piece.isCutLinePrimary && piece.seamVisible && piece.cachedSeamOutline.size() >= 3;
    if (useSecondary) {
        tbl.ptsLocal = piece.cachedSeamOutline;
        size_t m = tbl.ptsLocal.size();
        tbl.windSign = polygonSignedArea(tbl.ptsLocal) >= 0.0 ? 1.0 : -1.0;
        tbl.cumArc.push_back(0.0);
        for (size_t i = 0; i < m; ++i) {
            const Vec2& a = tbl.ptsLocal[i];
            const Vec2& b = tbl.ptsLocal[(i + 1) % m];
            double len = (b - a).length();
            tbl.cumArc.push_back(tbl.cumArc.back() + len);
            // Map to nearest primary boundary segment
            Vec2 mid = (a + b) * 0.5;
            int bestS = 0;
            double bestD = 1e30;
            double bestT = 0.5;
            for (size_t s = 0; s < n; ++s) {
                auto sh = pointToSegment(mid, bd[s].pos, bd[(s + 1) % n].pos);
                if (sh.dist < bestD) { bestD = sh.dist; bestS = static_cast<int>(s); bestT = sh.t; }
            }
            tbl.segIdx.push_back(bestS);
            tbl.segT0.push_back(bestT);
            tbl.segT1.push_back(bestT);
        }
        tbl.totalArc = tbl.cumArc.back();
        return tbl;
    }

    auto raw = rawBoundaryPoints(piece);
    tbl.windSign = (raw.size() >= 3 && polygonSignedArea(raw) >= 0.0) ? 1.0 : -1.0;
    tbl.cumArc.push_back(0.0);
    for (size_t i = 0; i < n; ++i) {
        const auto& a = bd[i];
        const auto& b = bd[(i + 1) % n];
        std::vector<Vec2> sub;
        if (!a.isCurve && !b.isCurve) {
            sub = {a.pos, b.pos};
        } else {
            Vec2 prev = a.isCurve ? bd[(i + n - 1) % n].pos : a.pos;
            Vec2 next = b.isCurve ? bd[(i + 2) % n].pos : b.pos;
            Vec2 c1 = a.isCurve ? (a.pos + (b.pos - prev) * (1.0 / 6.0)) : (a.pos + (b.pos - a.pos) * (1.0 / 3.0));
            Vec2 c2 = b.isCurve ? (b.pos - (next - a.pos) * (1.0 / 6.0)) : (b.pos - (b.pos - a.pos) * (1.0 / 3.0));
            double segLen = (b.pos - a.pos).length();
            double maxH = segLen * 0.45;
            if ((c1 - a.pos).length() > maxH && segLen > 1e-6) c1 = a.pos + (c1 - a.pos).normalized() * maxH;
            if ((c2 - b.pos).length() > maxH && segLen > 1e-6) c2 = b.pos + (c2 - b.pos).normalized() * maxH;
            sub = sampleCubicBezier(a.pos, c1, c2, b.pos, 0.5);
        }
        size_t m = sub.size();
        // True arc-length parameterization within segment i so segT matches notchAnchorLocal exactly!
        std::vector<double> subCum(m, 0.0);
        for (size_t k = 0; k + 1 < m; ++k) {
            subCum[k + 1] = subCum[k] + (sub[k + 1] - sub[k]).length();
        }
        double segTotal = subCum.back();
        if (segTotal <= 1e-9) continue;
        for (size_t k = 0; k + 1 < m; ++k) {
            double len = subCum[k + 1] - subCum[k];
            if (len < 1e-6) continue;
            tbl.ptsLocal.push_back(sub[k]);
            tbl.cumArc.push_back(tbl.cumArc.back() + len);
            tbl.segIdx.push_back(static_cast<int>(i));
            tbl.segT0.push_back(subCum[k] / segTotal);
            tbl.segT1.push_back(subCum[k + 1] / segTotal);
        }
    }
    tbl.totalArc = tbl.cumArc.back();
    return tbl;
}

struct LocalArcSample {
    Vec2 pos;
    Vec2 tangent;
    Vec2 outwardNormal;
    int segIdx = -1;
    double segT = 0.0;
};

LocalArcSample sampleTableAt(const ContourPolylineTable& tbl, double arcMm) {
    LocalArcSample out;
    size_t m = tbl.ptsLocal.size();
    if (m < 2 || tbl.totalArc <= 1e-9) return out;
    double s = wrapArcLen(arcMm, tbl.totalArc);
    auto it = std::upper_bound(tbl.cumArc.begin(), tbl.cumArc.end(), s);
    size_t idx = (it == tbl.cumArc.begin()) ? 0 : static_cast<size_t>((it - tbl.cumArc.begin()) - 1);
    if (idx >= m) idx = m - 1;
    double s0 = tbl.cumArc[idx];
    double s1 = tbl.cumArc[idx + 1];
    double frac = (s1 - s0 > 1e-9) ? clampDouble((s - s0) / (s1 - s0), 0.0, 1.0) : 0.0;
    Vec2 a = tbl.ptsLocal[idx];
    Vec2 b = tbl.ptsLocal[(idx + 1) % m];
    out.pos = a + (b - a) * frac;
    out.tangent = (b - a).normalized();
    // CCW local: outward normal is (dy, -dx); CW: (-dy, dx)
    out.outwardNormal = {out.tangent.y * tbl.windSign, -out.tangent.x * tbl.windSign};
    out.segIdx = tbl.segIdx[idx];
    out.segT = tbl.segT0[idx] + (tbl.segT1[idx] - tbl.segT0[idx]) * frac;
    return out;
}

std::vector<Vec2> extractTableTrail(const ContourPolylineTable& tbl, double startArc, double deltaArc) {
    std::vector<Vec2> pts;
    if (tbl.ptsLocal.size() < 2 || tbl.totalArc <= 1e-9) return pts;
    double absD = std::min(std::fabs(deltaArc), tbl.totalArc);
    if (absD < 1e-3) {
        pts.push_back(sampleTableAt(tbl, startArc).pos);
        return pts;
    }
    int steps = std::max(2, std::min(240, static_cast<int>(std::ceil(absD / 4.0))));
    pts.reserve(steps + 1);
    double sign = (deltaArc >= 0.0) ? 1.0 : -1.0;
    for (int i = 0; i <= steps; ++i) {
        double s = startArc + sign * absD * (static_cast<double>(i) / static_cast<double>(steps));
        pts.push_back(sampleTableAt(tbl, s).pos);
    }
    return pts;
}

} // namespace

ContourArcSample projectPointOntoPieceContour(const Piece& piece, Vec2 worldPos, bool useSewLine) {
    ContourArcSample res;
    auto tbl = buildContourTable(piece, useSewLine);
    size_t m = tbl.ptsLocal.size();
    if (m < 2 || tbl.totalArc <= 1e-9) return res;

    Vec2 localP = piece.transform.inverseApply(worldPos);
    double bestDist = 1e30;
    size_t bestIdx = 0;
    double bestFrac = 0.0;
    for (size_t i = 0; i < m; ++i) {
        auto sh = pointToSegment(localP, tbl.ptsLocal[i], tbl.ptsLocal[(i + 1) % m]);
        if (sh.dist < bestDist) {
            bestDist = sh.dist;
            bestIdx = i;
            bestFrac = sh.t;
        }
    }
    double arc = tbl.cumArc[bestIdx] + (tbl.cumArc[bestIdx + 1] - tbl.cumArc[bestIdx]) * bestFrac;
    auto ls = sampleTableAt(tbl, arc);
    res.valid = true;
    res.arcMm = arc;
    res.totalArcMm = tbl.totalArc;
    res.posWorld = piece.transform.apply(ls.pos);
    res.tangentWorld = piece.transform.applyVector(ls.tangent).normalized();
    res.outwardNormalWorld = piece.transform.applyVector(ls.outwardNormal).normalized();
    res.segIdx = ls.segIdx;
    res.segT = ls.segT;
    return res;
}

ContinuousWalkResult computeContinuousWalkPose(const Piece& stationary, double startArcS, double deltaArcMm,
                                               const Piece& walking, double startArcW, bool clockwise,
                                               bool useSewLine,
                                               double ratioMoving, double ratioStationary,
                                               double extraPivotRad) {
    ContinuousWalkResult res;
    auto tblS = buildContourTable(stationary, useSewLine);
    auto tblW = buildContourTable(walking, useSewLine);
    if (tblS.ptsLocal.size() < 2 || tblW.ptsLocal.size() < 2 ||
        tblS.totalArc <= 1e-9 || tblW.totalArc <= 1e-9) {
        return res;
    }

    const double safeRatioS = (std::fabs(ratioStationary) < 1e-6) ? 1.0 : ratioStationary;
    const double walkScale = ratioMoving / safeRatioS;
    const double absWalkDelta = deltaArcMm * walkScale;

    double sArc = startArcS + deltaArcMm;
    // Outside-to-outside rolling without slip: walking piece advances in opposite arc orientation when mirrored=false
    double wDelta = clockwise ? -absWalkDelta : absWalkDelta;
    double wArc = startArcW + wDelta;

    auto sSample = sampleTableAt(tblS, sArc);
    auto wSample = sampleTableAt(tblW, wArc);

    Vec2 sPosW = stationary.transform.apply(sSample.pos);
    Vec2 sOutW = stationary.transform.applyVector(sSample.outwardNormal).normalized();

    Transform2D wt;
    wt.mirrorX = walking.transform.mirrorX;
    wt.rotationRad = 0.0;
    wt.translation = {0.0, 0.0};

    // Orient walking piece's outward normal to EXACTLY oppose stationary's outward normal (zero overlap!)
    Vec2 wOutBase = wt.applyVector(wSample.outwardNormal).normalized();
    Vec2 targetN = -sOutW;
    double targetAng = std::atan2(targetN.y, targetN.x);
    double curAng = std::atan2(wOutBase.y, wOutBase.x);
    wt.rotationRad = (targetAng - curAng) + extraPivotRad;

    Vec2 wPosRot = wt.applyVector(wSample.pos);
    wt.translation = sPosW - wPosRot;

    res.valid = true;
    res.walkingWorldTransform = wt;
    res.contactPointWorld = sPosW;
    res.walkedArcMm = deltaArcMm;
    res.walkingMovedArcMm = absWalkDelta;
    res.stationaryTotalArcMm = tblS.totalArc;
    res.walkingTotalArcMm = tblW.totalArc;
    res.stationarySegIdx = sSample.segIdx;
    res.stationarySegT = sSample.segT;
    res.walkingSegIdx = wSample.segIdx;
    res.walkingSegT = wSample.segT;

    // Exact distances to nearest prev/next boundary vertices (mirrors Optitex PDS Ctrl+W readouts!)
    double sSegLen = segmentArcLength(stationary, sSample.segIdx);
    double wSegLen = segmentArcLength(walking, wSample.segIdx);
    if (useSewLine && stationary.isCutLinePrimary && stationary.seamVisible && stationary.cachedSeamOutline.size() >= 3) {
        sSegLen = std::max(sSegLen, 0.0);
    }
    if (useSewLine && walking.isCutLinePrimary && walking.seamVisible && walking.cachedSeamOutline.size() >= 3) {
        wSegLen = std::max(wSegLen, 0.0);
    }
    res.stationaryDistPrevPtMm = clampDouble(sSample.segT, 0.0, 1.0) * sSegLen;
    res.stationaryDistNextPtMm = clampDouble(1.0 - sSample.segT, 0.0, 1.0) * sSegLen;
    res.walkingDistPrevPtMm = clampDouble(wSample.segT, 0.0, 1.0) * wSegLen;
    res.walkingDistNextPtMm = clampDouble(1.0 - wSample.segT, 0.0, 1.0) * wSegLen;

    auto sTrailL = extractTableTrail(tblS, startArcS, deltaArcMm);
    res.stationaryTrailWorld.reserve(sTrailL.size());
    for (const auto& lp : sTrailL) res.stationaryTrailWorld.push_back(stationary.transform.apply(lp));

    auto wTrailL = extractTableTrail(tblW, startArcW, wDelta);
    res.walkingTrailWorld.reserve(wTrailL.size());
    for (const auto& lp : wTrailL) res.walkingTrailWorld.push_back(wt.apply(lp));

    return res;
}

} // namespace pds::geo
