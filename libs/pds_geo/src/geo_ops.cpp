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
    t = clampDouble(t, 0.0005, 0.9995);
    ContourPoint np;
    np.id = nextId++;
    if (piece.boundary[segIdx].isCurve || piece.boundary[nextIdx].isCurve) {
        Notch probe;
        probe.segmentIndex = segIdx;
        probe.t = t;
        np.pos = notchAnchorLocal(piece, probe);
    } else {
        np.pos = piece.boundary[segIdx].pos + (piece.boundary[nextIdx].pos - piece.boundary[segIdx].pos) * t;
    }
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
            Vec2 c1, c2;
            computeSegmentBezier(bd, i, true, c1, c2);
            sub = sampleCubicBezier(a.pos, c1, c2, b.pos, 0.25);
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

// ============================================================================
// Tier 2: M21 Dart Rigid Transformations & True Reflected Dart Caps
// ============================================================================

namespace {

int findBoundaryIndexById(const Piece& piece, EntityId ptId) {
    if (ptId == kInvalidId) return -1;
    for (size_t i = 0; i < piece.boundary.size(); ++i) {
        if (piece.boundary[i].id == ptId) return static_cast<int>(i);
    }
    return -1;
}

DartSpec* findDartSpec(Piece& piece, EntityId dartId) {
    for (auto& d : piece.darts) {
        if (d.id == dartId || d.internalId == dartId) return &d;
    }
    return nullptr;
}

InternalShape* findInternalById(Piece& piece, EntityId id) {
    for (auto& in : piece.internals) {
        if (in.id == id) return &in;
    }
    return nullptr;
}

double wrapAnglePi(double rad) {
    while (rad > kPi) rad -= 2.0 * kPi;
    while (rad < -kPi) rad += 2.0 * kPi;
    return rad;
}

Vec2 computeDartCapPoint(const Vec2& outerPrev, const Vec2& leg1,
                         const Vec2& apex, const Vec2& leg2,
                         const Vec2& outerNext, DartFoldDir foldDir) {
    Vec2 mouthMid = (leg1 + leg2) * 0.5;
    Vec2 v1 = (leg1 - apex).normalized();
    Vec2 v2 = (leg2 - apex).normalized();
    Vec2 outDir = (v1 + v2);
    if (outDir.lengthSq() < 1e-8) {
        outDir = (mouthMid - apex).normalized();
    } else {
        outDir = outDir.normalized();
        if (outDir.dot(mouthMid - apex) < 0.0) outDir = -outDir;
    }
    double dartW = (leg2 - leg1).length();
    double maxCapBulge = std::max(3.0, dartW * 0.75);

    auto calcSideCap = [&](const Vec2& outerRef, const Vec2& legPt) -> Vec2 {
        Vec2 refl = reflectAcrossLine(outerRef, apex, legPt);
        auto inter = intersectInfiniteLines(legPt, refl, apex, apex + outDir * 100.0);
        if (inter.hit && inter.point.isFinite()) {
            double proj = (inter.point - mouthMid).dot(outDir);
            if (proj >= -dartW * 0.35 && proj <= maxCapBulge) {
                return inter.point;
            }
        }
        // Geometric cosine-rule cap fallback: h = (w/2) * tan(theta/2)
        double depth = std::max(5.0, (legPt - apex).length());
        double capH = clampDouble((dartW * dartW) / (4.0 * depth), 1.0, maxCapBulge);
        return mouthMid + outDir * capH;
    };

    if (foldDir == DartFoldDir::TowardsLeg1) {
        return calcSideCap(outerPrev, leg1);
    }
    if (foldDir == DartFoldDir::TowardsLeg2) {
        return calcSideCap(outerNext, leg2);
    }
    Vec2 c1 = calcSideCap(outerPrev, leg1);
    Vec2 c2 = calcSideCap(outerNext, leg2);
    return (c1 + c2) * 0.5;
}

void shiftNotchesForInsert(Piece& piece, int insertAfterSeg, int countInserted) {
    for (auto& nt : piece.notches) {
        if (nt.segmentIndex > insertAfterSeg) {
            nt.segmentIndex += countInserted;
        }
    }
}

void clampNotchesToBoundary(Piece& piece) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n <= 0) return;
    for (auto& nt : piece.notches) {
        nt.segmentIndex = ((nt.segmentIndex % n) + n) % n;
    }
}

} // namespace

EntityId createDartWithCap(Piece& piece, int segIdx, double t,
                           double widthMm, double depthMm,
                           DartFoldDir foldDir, uint64_t& nextId) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return kInvalidId;
    segIdx = ((segIdx % n) + n) % n;
    const int nextIdx = (segIdx + 1) % n;

    const Vec2 a = piece.boundary[segIdx].pos;
    const Vec2 b = piece.boundary[nextIdx].pos;
    const double segLen = (b - a).length();
    if (segLen < 4.0) return kInvalidId;

    const Vec2 d = (b - a) / segLen;
    const double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    const Vec2 inward = (sArea >= 0.0) ? Vec2{-d.y, d.x} : Vec2{d.y, -d.x};

    const double w = clampDouble(widthMm, 2.0, segLen * 0.8);
    const double hw = w * 0.5;
    const double minT = clampDouble((hw + 1.0) / segLen, 0.05, 0.45);
    const double maxT = clampDouble(1.0 - (hw + 1.0) / segLen, 0.55, 0.95);
    const double tc = clampDouble(t, minT, maxT);

    const Vec2 center = a + (b - a) * tc;
    const Vec2 leg1 = center - d * hw;
    const Vec2 leg2 = center + d * hw;
    const double depth = std::max(8.0, depthMm);
    const Vec2 apex = center + inward * depth;
    const Vec2 capPos = computeDartCapPoint(a, leg1, apex, leg2, b, foldDir);

    const double seam = piece.boundary[segIdx].seamAllowance;
    const CornerType ct = piece.boundary[segIdx].cornerType;

    ContourPoint cpLeg1{nextId++, leg1, false, false, seam, ct};
    ContourPoint cpCap{nextId++, capPos, false, false, seam, CornerType::Miter};
    ContourPoint cpLeg2{nextId++, leg2, false, false, seam, ct};

    std::vector<ContourPoint> inserted = {cpLeg1, cpCap, cpLeg2};
    piece.boundary.insert(piece.boundary.begin() + segIdx + 1, inserted.begin(), inserted.end());
    shiftNotchesForInsert(piece, segIdx, 3);

    EntityId internalId = addInternalLine(piece, {leg1, apex, leg2}, false, InternalKind::Dart, "省道", nextId);
    EntityId drillId = addDrillHole(piece, apex, 1.5, "省尖钻眼", nextId);

    DartSpec spec;
    spec.id = nextId++;
    spec.name = "省道 " + std::to_string(piece.darts.size() + 1);
    spec.apexLocal = apex;
    spec.leg1PointId = cpLeg1.id;
    spec.leg2PointId = cpLeg2.id;
    spec.capPointId = cpCap.id;
    spec.internalId = internalId;
    spec.drillId = drillId;
    spec.foldDir = foldDir;
    spec.widthMm = w;
    spec.depthMm = depth;
    spec.isClosed = false;
    spec.hasCap = true;
    piece.darts.push_back(spec);

    rebuildSeamOutline(piece);
    return spec.id;
}

bool closeDartRigid(Piece& piece, EntityId dartId) {
    DartSpec* spec = findDartSpec(piece, dartId);
    if (!spec) {
        return closeDart(piece, dartId);
    }
    if (spec->isClosed) return false;

    const int i1 = findBoundaryIndexById(piece, spec->leg1PointId);
    const int i2 = findBoundaryIndexById(piece, spec->leg2PointId);
    const int iCap = findBoundaryIndexById(piece, spec->capPointId);
    if (i1 < 0 || i2 < 0) return false;

    const Vec2 apex = spec->apexLocal;
    const Vec2 leg1 = piece.boundary[i1].pos;
    const Vec2 leg2 = piece.boundary[i2].pos;
    const Vec2 v1 = leg1 - apex;
    const Vec2 v2 = leg2 - apex;
    if (v1.lengthSq() < 1e-6 || v2.lengthSq() < 1e-6) return false;

    const double dAng = wrapAnglePi(std::atan2(v1.y, v1.x) - std::atan2(v2.y, v2.x));
    const Vec2 midDir = (v1.normalized() + v2.normalized()).normalized();
    const Vec2 sideN = midDir.perp();
    const double sideLeg2 = v2.dot(sideN);

    for (size_t i = 0; i < piece.boundary.size(); ++i) {
        if (static_cast<int>(i) == i1 || static_cast<int>(i) == iCap) continue;
        double side = (piece.boundary[i].pos - apex).dot(sideN);
        if (static_cast<int>(i) == i2 || side * sideLeg2 > 1e-3) {
            piece.boundary[i].pos = apex + (piece.boundary[i].pos - apex).rotated(dAng);
        }
    }
    for (auto& in : piece.internals) {
        if (in.id == spec->internalId) continue;
        for (auto& cp : in.points) {
            if ((cp.pos - apex).dot(sideN) * sideLeg2 > 1e-3) {
                cp.pos = apex + (cp.pos - apex).rotated(dAng);
            }
        }
    }
    for (auto& dh : piece.drillHoles) {
        if (dh.id == spec->drillId) continue;
        if ((dh.pos - apex).dot(sideN) * sideLeg2 > 1e-3) {
            dh.pos = apex + (dh.pos - apex).rotated(dAng);
        }
    }

    // Remove cap and collapsed leg2 points from boundary
    std::unordered_set<EntityId> toRemove;
    if (spec->capPointId != kInvalidId) toRemove.insert(spec->capPointId);
    if (spec->leg2PointId != kInvalidId) toRemove.insert(spec->leg2PointId);
    piece.boundary.erase(
        std::remove_if(piece.boundary.begin(), piece.boundary.end(),
                       [&](const ContourPoint& cp) { return toRemove.count(cp.id) > 0; }),
        piece.boundary.end());
    clampNotchesToBoundary(piece);

    if (InternalShape* in = findInternalById(piece, spec->internalId)) {
        if (in->points.size() >= 3) {
            in->points[0].pos = leg1;
            in->points[1].pos = apex;
            in->points[2].pos = leg1;
        }
    }

    spec->capPointId = kInvalidId;
    spec->leg2PointId = kInvalidId;
    spec->isClosed = true;
    spec->hasCap = false;
    rebuildSeamOutline(piece);
    return true;
}

bool reopenDartRigid(Piece& piece, EntityId dartId, uint64_t& nextId) {
    DartSpec* spec = findDartSpec(piece, dartId);
    if (!spec || !spec->isClosed) return false;
    const int i1 = findBoundaryIndexById(piece, spec->leg1PointId);
    if (i1 < 0 || piece.boundary.size() < 3) return false;

    const int n = static_cast<int>(piece.boundary.size());
    const Vec2 apex = spec->apexLocal;
    const Vec2 leg1 = piece.boundary[i1].pos;
    const Vec2 v1 = leg1 - apex;
    const double depth = std::max(5.0, v1.length());
    const double halfSin = clampDouble(spec->widthMm / (2.0 * depth), 0.01, 0.85);
    const double openAng = 2.0 * std::asin(halfSin);

    // Determine CCW forward direction along boundary from leg1
    const Vec2 nextPos = piece.boundary[(i1 + 1) % n].pos;
    const Vec2 prevPos = piece.boundary[(i1 + n - 1) % n].pos;
    const Vec2 sideN = v1.normalized().perp();
    const double nextSide = (nextPos - apex).dot(sideN);
    const double rotSign = (nextSide >= 0.0) ? 1.0 : -1.0;
    const double dAng = rotSign * openAng;

    for (int i = 0; i < n; ++i) {
        if (i == i1) continue;
        double side = (piece.boundary[i].pos - apex).dot(sideN);
        if (side * rotSign > 1e-3) {
            piece.boundary[i].pos = apex + (piece.boundary[i].pos - apex).rotated(dAng);
        }
    }
    for (auto& in : piece.internals) {
        if (in.id == spec->internalId) continue;
        for (auto& cp : in.points) {
            if ((cp.pos - apex).dot(sideN) * rotSign > 1e-3) {
                cp.pos = apex + (cp.pos - apex).rotated(dAng);
            }
        }
    }
    for (auto& dh : piece.drillHoles) {
        if (dh.id == spec->drillId) continue;
        if ((dh.pos - apex).dot(sideN) * rotSign > 1e-3) {
            dh.pos = apex + (dh.pos - apex).rotated(dAng);
        }
    }

    const Vec2 leg2 = apex + v1.rotated(dAng);
    const Vec2 outerNextRot = piece.boundary[(i1 + 1) % n].pos;
    const Vec2 capPos = computeDartCapPoint(prevPos, leg1, apex, leg2, outerNextRot, spec->foldDir);

    const double seam = piece.boundary[i1].seamAllowance;
    const CornerType ct = piece.boundary[i1].cornerType;
    ContourPoint cpCap{nextId++, capPos, false, false, seam, CornerType::Miter};
    ContourPoint cpLeg2{nextId++, leg2, false, false, seam, ct};

    std::vector<ContourPoint> ins = {cpCap, cpLeg2};
    piece.boundary.insert(piece.boundary.begin() + i1 + 1, ins.begin(), ins.end());
    shiftNotchesForInsert(piece, i1, 2);

    if (InternalShape* in = findInternalById(piece, spec->internalId)) {
        if (in->points.size() >= 3) {
            in->points[0].pos = leg1;
            in->points[1].pos = apex;
            in->points[2].pos = leg2;
        }
    }

    spec->capPointId = cpCap.id;
    spec->leg2PointId = cpLeg2.id;
    spec->isClosed = false;
    spec->hasCap = true;
    rebuildSeamOutline(piece);
    return true;
}

bool rotateDartRigid(Piece& piece, EntityId dartId,
                     int targetSegIdx, double targetT,
                     DartFoldDir foldDir, uint64_t& nextId) {
    DartSpec* spec = findDartSpec(piece, dartId);
    if (!spec) {
        // Fallback for legacy internal-only dart
        return rotateDart(piece, dartId, targetSegIdx, targetT, nextId);
    }
    if (spec->isClosed) return false;
    if (piece.boundary.size() < 4) return false;

    const int n0 = static_cast<int>(piece.boundary.size());
    targetSegIdx = ((targetSegIdx % n0) + n0) % n0;
    targetT = clampDouble(targetT, 0.08, 0.92);

    // Ensure target slash isn't on the old dart cap itself
    int i1Init = findBoundaryIndexById(piece, spec->leg1PointId);
    int i2Init = findBoundaryIndexById(piece, spec->leg2PointId);
    if (i1Init < 0 || i2Init < 0) return false;

    const Vec2 segA = piece.boundary[targetSegIdx].pos;
    const Vec2 segB = piece.boundary[(targetSegIdx + 1) % n0].pos;
    Vec2 slashPos = segA + (segB - segA) * targetT;
    if (piece.boundary[targetSegIdx].isCurve || piece.boundary[(targetSegIdx + 1) % n0].isCurve) {
        Notch probe;
        probe.segmentIndex = targetSegIdx;
        probe.t = targetT;
        slashPos = notchAnchorLocal(piece, probe);
    }

    const double targetSeam = piece.boundary[targetSegIdx].seamAllowance;
    const CornerType targetCt = piece.boundary[targetSegIdx].cornerType;

    // Insert paired slash vertices T_a (rotating sector end) and T_b (stationary sector start)
    ContourPoint cpTa{nextId++, slashPos, false, false, targetSeam, targetCt};
    ContourPoint cpTb{nextId++, slashPos, false, false, targetSeam, targetCt};
    std::vector<ContourPoint> pairIns = {cpTa, cpTb};
    piece.boundary.insert(piece.boundary.begin() + targetSegIdx + 1, pairIns.begin(), pairIns.end());
    shiftNotchesForInsert(piece, targetSegIdx, 2);

    const int m = static_cast<int>(piece.boundary.size());
    const int i1 = findBoundaryIndexById(piece, spec->leg1PointId);
    const int i2 = findBoundaryIndexById(piece, spec->leg2PointId);
    const int iTa = findBoundaryIndexById(piece, cpTa.id);
    const int iTb = findBoundaryIndexById(piece, cpTb.id);
    if (i1 < 0 || i2 < 0 || iTa < 0 || iTb < 0) return false;

    const Vec2 apex = spec->apexLocal;
    const Vec2 leg1 = piece.boundary[i1].pos;
    const Vec2 leg2 = piece.boundary[i2].pos;
    const Vec2 v1 = leg1 - apex;
    const Vec2 v2 = leg2 - apex;
    if (v1.lengthSq() < 1e-6 || v2.lengthSq() < 1e-6) return false;

    // Exact rigid rotation bringing leg2 -> leg1 around apex
    const double dAng = wrapAnglePi(std::atan2(v1.y, v1.x) - std::atan2(v2.y, v2.x));

    // Rotate the contiguous cyclic arc [i2 .. iTa] rigidly around apex
    std::vector<Vec2> rotSectorPoly;
    rotSectorPoly.push_back(apex);
    int cur = i2;
    for (int guard = 0; guard < m; ++guard) {
        rotSectorPoly.push_back(piece.boundary[cur].pos);
        piece.boundary[cur].pos = apex + (piece.boundary[cur].pos - apex).rotated(dAng);
        if (cur == iTa) break;
        cur = (cur + 1) % m;
    }

    // Rotate non-dart internals/drills inside the rotating sector
    for (auto& in : piece.internals) {
        if (in.id == spec->internalId) continue;
        if (!in.points.empty() && pointInPolygon(in.points[0].pos, rotSectorPoly)) {
            for (auto& cp : in.points) {
                cp.pos = apex + (cp.pos - apex).rotated(dAng);
            }
        }
    }
    for (auto& dh : piece.drillHoles) {
        if (dh.id == spec->drillId) continue;
        if (pointInPolygon(dh.pos, rotSectorPoly)) {
            dh.pos = apex + (dh.pos - apex).rotated(dAng);
        }
    }

    // Remove old cap and closed old leg2 (now coincident with leg1)
    std::unordered_set<EntityId> removeOld;
    if (spec->capPointId != kInvalidId) removeOld.insert(spec->capPointId);
    removeOld.insert(spec->leg2PointId);
    piece.boundary.erase(
        std::remove_if(piece.boundary.begin(), piece.boundary.end(),
                       [&](const ContourPoint& cp) { return removeOld.count(cp.id) > 0; }),
        piece.boundary.end());
    clampNotchesToBoundary(piece);

    // Insert reflected dart cap between new dart legs [T_a_rot, T_b]
    const int kN = static_cast<int>(piece.boundary.size());
    const int newI1 = findBoundaryIndexById(piece, cpTa.id);
    const int newI2 = findBoundaryIndexById(piece, cpTb.id);
    if (newI1 < 0 || newI2 < 0) return false;

    const Vec2 newLeg1 = piece.boundary[newI1].pos;
    const Vec2 newLeg2 = piece.boundary[newI2].pos;
    const Vec2 prevOuter = piece.boundary[(newI1 + kN - 1) % kN].pos;
    const Vec2 nextOuter = piece.boundary[(newI2 + 1) % kN].pos;
    const Vec2 newCapPos = computeDartCapPoint(prevOuter, newLeg1, apex, newLeg2, nextOuter, foldDir);

    ContourPoint cpNewCap{nextId++, newCapPos, false, false, targetSeam, CornerType::Miter};
    piece.boundary.insert(piece.boundary.begin() + newI1 + 1, cpNewCap);
    shiftNotchesForInsert(piece, newI1, 1);

    // Update DartSpec and internal dart polyline
    spec->leg1PointId = cpTa.id;
    spec->capPointId = cpNewCap.id;
    spec->leg2PointId = cpTb.id;
    spec->foldDir = foldDir;
    spec->widthMm = (newLeg2 - newLeg1).length();
    spec->depthMm = 0.5 * ((newLeg1 - apex).length() + (newLeg2 - apex).length());
    spec->hasCap = true;
    spec->isClosed = false;

    if (InternalShape* in = findInternalById(piece, spec->internalId)) {
        in->name = "已刚体转移省道";
        in->points.clear();
        in->points.push_back({nextId++, newLeg1, false, false, 0.0, CornerType::Miter});
        in->points.push_back({nextId++, apex, false, false, 0.0, CornerType::Miter});
        in->points.push_back({nextId++, newLeg2, false, false, 0.0, CornerType::Miter});
    } else {
        spec->internalId = addInternalLine(piece, {newLeg1, apex, newLeg2}, false, InternalKind::Dart, "已刚体转移省道", nextId);
    }

    ensureCCWWinding(piece);
    rebuildSeamOutline(piece);
    return true;
}

std::vector<EntityId> createMultipleDarts(Piece& piece, int segIdx, int count,
                                          double widthMm, double depthMm,
                                          DartFoldDir foldDir, uint64_t& nextId) {
    std::vector<EntityId> ids;
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || count <= 0) return ids;
    count = std::min(count, 20);
    segIdx = ((segIdx % n) + n) % n;

    const Vec2 origA = piece.boundary[segIdx].pos;
    const Vec2 origB = piece.boundary[(segIdx + 1) % n].pos;
    const double origLen = (origB - origA).length();
    if (origLen < 4.0) return ids;

    // Clamp width so all darts fit comfortably along the segment
    const double maxEachW = (origLen * 0.78) / static_cast<double>(count);
    const double w = std::min(std::max(2.0, widthMm), std::max(2.0, maxEachW));

    // Insert from highest t down to lowest t so segIdx always remains the leading sub-segment [origA, prevLeg1]
    for (int k = count; k >= 1; --k) {
        double targetDist = origLen * (static_cast<double>(k) / static_cast<double>(count + 1));
        Vec2 curA = piece.boundary[segIdx].pos;
        Vec2 curB = piece.boundary[(segIdx + 1) % static_cast<int>(piece.boundary.size())].pos;
        double curLen = (curB - curA).length();
        if (curLen < w + 2.0) continue;
        double tLocal = clampDouble(targetDist / curLen, 0.08, 0.92);
        EntityId id = createDartWithCap(piece, segIdx, tLocal, w, depthMm, foldDir, nextId);
        if (id != kInvalidId) ids.push_back(id);
    }
    std::reverse(ids.begin(), ids.end());
    return ids;
}

bool createDartByPivot(Piece& piece, Vec2 pivotLocal, int targetSegIdx,
                       double targetT, double openAngleDeg, uint64_t& nextId) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || std::fabs(openAngleDeg) < 0.2) return false;
    targetSegIdx = ((targetSegIdx % n) + n) % n;
    targetT = clampDouble(targetT, 0.05, 0.95);

    const Vec2 a = piece.boundary[targetSegIdx].pos;
    const Vec2 b = piece.boundary[(targetSegIdx + 1) % n].pos;
    const Vec2 slashPt = a + (b - a) * targetT;
    const Vec2 slashDir = slashPt - pivotLocal;
    const double depth = slashDir.length();
    if (depth < 2.0) return false;

    const double seam = piece.boundary[targetSegIdx].seamAllowance;
    const CornerType ct = piece.boundary[targetSegIdx].cornerType;
    const double angRad = openAngleDeg * kPi / 180.0;

    // Insert paired vertices at slashPt, rotate the +side half around pivotLocal by angRad
    ContourPoint cpLeg1{nextId++, slashPt, false, false, seam, ct};
    ContourPoint cpLeg2{nextId++, slashPt, false, false, seam, ct};
    std::vector<ContourPoint> pairIns = {cpLeg1, cpLeg2};
    piece.boundary.insert(piece.boundary.begin() + targetSegIdx + 1, pairIns.begin(), pairIns.end());
    shiftNotchesForInsert(piece, targetSegIdx, 2);

    const Vec2 sideN = slashDir.normalized().perp();
    const double bSide = (b - pivotLocal).dot(sideN);
    const double rotSide = (bSide >= 0.0) ? 1.0 : -1.0;

    for (auto& cp : piece.boundary) {
        if (cp.id == cpLeg1.id) continue;
        if (cp.id == cpLeg2.id || (cp.pos - pivotLocal).dot(sideN) * rotSide > 1e-3) {
            cp.pos = pivotLocal + (cp.pos - pivotLocal).rotated(angRad);
        }
    }

    const int m = static_cast<int>(piece.boundary.size());
    const int i1 = findBoundaryIndexById(piece, cpLeg1.id);
    const int i2 = findBoundaryIndexById(piece, cpLeg2.id);
    if (i1 < 0 || i2 < 0) return false;

    const Vec2 leg1 = piece.boundary[i1].pos;
    const Vec2 leg2 = piece.boundary[i2].pos;
    const Vec2 prevOuter = piece.boundary[(i1 + m - 1) % m].pos;
    const Vec2 nextOuter = piece.boundary[(i2 + 1) % m].pos;
    const Vec2 capPos = computeDartCapPoint(prevOuter, leg1, pivotLocal, leg2, nextOuter, DartFoldDir::TowardsLeg1);

    ContourPoint cpCap{nextId++, capPos, false, false, seam, CornerType::Miter};
    piece.boundary.insert(piece.boundary.begin() + i1 + 1, cpCap);
    shiftNotchesForInsert(piece, i1, 1);

    EntityId internalId = addInternalLine(piece, {leg1, pivotLocal, leg2}, false, InternalKind::Dart, "枢轴省道", nextId);
    EntityId drillId = addDrillHole(piece, pivotLocal, 1.5, "省尖钻眼", nextId);

    DartSpec spec;
    spec.id = nextId++;
    spec.name = "枢轴省道 " + std::to_string(piece.darts.size() + 1);
    spec.apexLocal = pivotLocal;
    spec.leg1PointId = cpLeg1.id;
    spec.capPointId = cpCap.id;
    spec.leg2PointId = cpLeg2.id;
    spec.internalId = internalId;
    spec.drillId = drillId;
    spec.foldDir = DartFoldDir::TowardsLeg1;
    spec.widthMm = (leg2 - leg1).length();
    spec.depthMm = depth;
    spec.isClosed = false;
    spec.hasCap = true;
    piece.darts.push_back(spec);

    rebuildSeamOutline(piece);
    return true;
}

bool archAndCutDart(Piece& piece, EntityId dartId, double archBulgeMm, uint64_t& nextId) {
    DartSpec* spec = findDartSpec(piece, dartId);
    InternalShape* in = spec ? findInternalById(piece, spec->internalId) : findInternalById(piece, dartId);
    if (!in || in->points.size() < 3) return false;

    const Vec2 leg1 = in->points.front().pos;
    const Vec2 apex = in->points[in->points.size() / 2].pos;
    const Vec2 leg2 = in->points.back().pos;
    const Vec2 center = (leg1 + leg2) * 0.5;

    // Outward bow perpendicular to each dart leg (for contoured princess/waist darts)
    Vec2 d1 = (apex - leg1).normalized();
    Vec2 n1 = d1.perp();
    if (n1.dot(leg1 - center) < 0.0) n1 = -n1;

    Vec2 d2 = (apex - leg2).normalized();
    Vec2 n2 = d2.perp();
    if (n2.dot(leg2 - center) < 0.0) n2 = -n2;

    const Vec2 mid1 = (leg1 + apex) * 0.5 + n1 * archBulgeMm;
    const Vec2 mid2 = (leg2 + apex) * 0.5 + n2 * archBulgeMm;

    in->points.clear();
    in->points.push_back({nextId++, leg1, false, false, 0.0, CornerType::Miter});
    in->points.push_back({nextId++, mid1, true, false, 0.0, CornerType::Miter});
    in->points.push_back({nextId++, apex, false, false, 0.0, CornerType::Miter});
    in->points.push_back({nextId++, mid2, true, false, 0.0, CornerType::Miter});
    in->points.push_back({nextId++, leg2, false, false, 0.0, CornerType::Miter});
    in->name = "弧形剪省线";

    // Also update contour dart cutout if cap exists
    if (spec && spec->capPointId != kInvalidId) {
        int iCap = findBoundaryIndexById(piece, spec->capPointId);
        if (iCap >= 0) {
            piece.boundary[iCap].pos = apex;
            spec->hasCap = false;
            spec->capPointId = kInvalidId;
        }
    }
    rebuildSeamOutline(piece);
    return true;
}

bool fanSpreadDarts(Piece& piece, Vec2 hingeLocal, const std::vector<Vec2>& slashTargets,
                    double totalSpreadMm, uint64_t& nextId) {
    if (piece.boundary.size() < 3 || slashTargets.empty() || std::fabs(totalSpreadMm) < 0.2) {
        return false;
    }

    const int k = static_cast<int>(slashTargets.size());
    const double perSpread = totalSpreadMm / static_cast<double>(k);

    // Sort slash rays by angle around hingeLocal
    struct RayInfo {
        Vec2 target;
        double ang;
        double len;
    };
    std::vector<RayInfo> rays;
    rays.reserve(slashTargets.size());
    for (const auto& t : slashTargets) {
        Vec2 v = t - hingeLocal;
        if (v.length() < 1.0) continue;
        rays.push_back({t, std::atan2(v.y, v.x), v.length()});
    }
    if (rays.empty()) return false;
    std::sort(rays.begin(), rays.end(), [](const RayInfo& a, const RayInfo& b) {
        return a.ang < b.ang;
    });

    // Compute cumulative rotation angle for each vertex based on how many slash rays lie before its angle
    std::vector<double> rayDelta(rays.size(), 0.0);
    for (size_t i = 0; i < rays.size(); ++i) {
        rayDelta[i] = 2.0 * std::atan2(perSpread * 0.5, std::max(5.0, rays[i].len));
    }

    auto cumulativeAngleFor = [&](const Vec2& p) -> double {
        double a = std::atan2(p.y - hingeLocal.y, p.x - hingeLocal.x);
        double rot = 0.0;
        for (size_t i = 0; i < rays.size(); ++i) {
            if (a > rays[i].ang) rot += rayDelta[i];
        }
        return rot;
    };

    for (auto& cp : piece.boundary) {
        double rot = cumulativeAngleFor(cp.pos);
        if (std::fabs(rot) > 1e-6) {
            cp.pos = hingeLocal + (cp.pos - hingeLocal).rotated(rot);
        }
    }
    for (auto& in : piece.internals) {
        for (auto& cp : in.points) {
            double rot = cumulativeAngleFor(cp.pos);
            if (std::fabs(rot) > 1e-6) {
                cp.pos = hingeLocal + (cp.pos - hingeLocal).rotated(rot);
            }
        }
    }

    // Add radial fan reference slash lines
    double accum = 0.0;
    for (size_t i = 0; i < rays.size(); ++i) {
        Vec2 endRot = hingeLocal + (rays[i].target - hingeLocal).rotated(accum);
        addInternalLine(piece, {hingeLocal, endRot}, false, InternalKind::Reference,
                        "扇形展省线 " + std::to_string(i + 1), nextId);
        accum += rayDelta[i];
    }

    rebuildSeamOutline(piece);
    return true;
}

bool removeDartExcess(Piece& piece, EntityId dartId) {
    DartSpec* spec = findDartSpec(piece, dartId);
    if (!spec) return false;
    if (spec->capPointId != kInvalidId) {
        int iCap = findBoundaryIndexById(piece, spec->capPointId);
        if (iCap >= 0) {
            // Cut away the dart excess triangle by routing boundary directly to apex
            piece.boundary[iCap].pos = spec->apexLocal;
            spec->capPointId = kInvalidId;
            spec->hasCap = false;
            rebuildSeamOutline(piece);
            return true;
        }
    }
    // If no cap vertex, insert apex between leg1 and leg2
    int i1 = findBoundaryIndexById(piece, spec->leg1PointId);
    int i2 = findBoundaryIndexById(piece, spec->leg2PointId);
    if (i1 >= 0 && i2 >= 0) {
        ContourPoint cpApex = piece.boundary[i1];
        cpApex.id = spec->id + 99999; // preserve uniqueness; ensureValidIds normalizes if needed
        cpApex.pos = spec->apexLocal;
        cpApex.isCurve = false;
        piece.boundary.insert(piece.boundary.begin() + i1 + 1, cpApex);
        shiftNotchesForInsert(piece, i1, 1);
        spec->hasCap = false;
        rebuildSeamOutline(piece);
        return true;
    }
    return false;
}

// ============================================================================
// Tier 2: M22 Pleats with Sawtooth Caps, Multi-Pleats, Lossless Toggle, Two-End Fullness
// ============================================================================

namespace {

double pleatSpreadFor(PleatKind kind, double depthMm) {
    const double d = std::max(0.0, depthMm);
    return (kind == PleatKind::Box || kind == PleatKind::InvertedBox) ? (4.0 * d) : (2.0 * d);
}

Vec2 findOppositeEdgeHit(const Piece& piece, const Vec2& origin, const Vec2& inwardDir) {
    auto poly = rawBoundaryPoints(piece);
    const size_t n = poly.size();
    double bestDist = 1e18;
    Vec2 bestPt = origin + inwardDir * 100.0;
    bool found = false;
    Vec2 farPt = origin + inwardDir * 10000.0;
    for (size_t i = 0; i < n; ++i) {
        auto inter = intersectSegments(origin + inwardDir * 0.5, farPt, poly[i], poly[(i + 1) % n], 1e-5);
        if (inter.hit) {
            double dist = (inter.point - origin).length();
            if (dist > 2.0 && dist < bestDist) {
                bestDist = dist;
                bestPt = inter.point;
                found = true;
            }
        }
    }
    if (!found) {
        BBox bb = computeBBox(poly);
        double fallbackLen = bb.valid() ? std::max(40.0, std::min(bb.width(), bb.height()) * 0.85) : 100.0;
        bestPt = origin + inwardDir * fallbackLen;
    }
    return bestPt;
}

std::vector<ContourPoint> buildPleatSawtoothCap(const Vec2& leftPt, const Vec2& d, const Vec2& inward,
                                                double spreadTop, PleatKind kind, bool foldRight,
                                                double seam, CornerType ct, uint64_t& nextId) {
    const double capH = clampDouble(spreadTop * 0.08, 1.5, 6.0);
    std::vector<ContourPoint> cap;
    auto mk = [&](const Vec2& p) -> ContourPoint {
        return {nextId++, p, false, false, seam, ct};
    };

    if (kind == PleatKind::Box) {
        // Double outer fold M-shaped sawtooth cap
        cap.push_back(mk(leftPt));
        cap.push_back(mk(leftPt + d * (spreadTop * 0.25) - inward * capH));
        cap.push_back(mk(leftPt + d * (spreadTop * 0.50)));
        cap.push_back(mk(leftPt + d * (spreadTop * 0.75) - inward * capH));
        cap.push_back(mk(leftPt + d * spreadTop));
    } else if (kind == PleatKind::InvertedBox) {
        // Double inward fold W-shaped sawtooth cap
        cap.push_back(mk(leftPt));
        cap.push_back(mk(leftPt + d * (spreadTop * 0.25) + inward * (capH * 0.5)));
        cap.push_back(mk(leftPt + d * (spreadTop * 0.50) - inward * capH));
        cap.push_back(mk(leftPt + d * (spreadTop * 0.75) + inward * (capH * 0.5)));
        cap.push_back(mk(leftPt + d * spreadTop));
    } else {
        // Knife / Variable single sawtooth peak shifted slightly toward fold direction
        const double peakFrac = foldRight ? 0.55 : 0.45;
        cap.push_back(mk(leftPt));
        cap.push_back(mk(leftPt + d * (spreadTop * peakFrac) - inward * capH));
        cap.push_back(mk(leftPt + d * spreadTop));
    }
    return cap;
}

std::vector<EntityId> addPleatCreaseInternals(Piece& piece, const Vec2& topAnchor, const Vec2& bottomAnchor,
                                              const Vec2& d, double spreadTop, double spreadBot,
                                              PleatKind kind, uint64_t& nextId) {
    std::vector<EntityId> ids;
    const char* mainLabel = (kind == PleatKind::Box) ? "工字褶中线"
                          : (kind == PleatKind::InvertedBox) ? "反工字褶中线"
                          : (kind == PleatKind::Variable) ? "变量褶线" : "刀褶线";
    ids.push_back(addInternalLine(piece, {topAnchor, bottomAnchor}, false, InternalKind::PleatLine, "褶位左线", nextId));
    ids.push_back(addInternalLine(piece, {topAnchor + d * (spreadTop * 0.5), bottomAnchor + d * (spreadBot * 0.5)},
                                  false, InternalKind::PleatLine, mainLabel, nextId));
    ids.push_back(addInternalLine(piece, {topAnchor + d * spreadTop, bottomAnchor + d * spreadBot},
                                  false, InternalKind::PleatLine, "褶位右线", nextId));
    if (kind == PleatKind::Box || kind == PleatKind::InvertedBox) {
        ids.push_back(addInternalLine(piece, {topAnchor + d * (spreadTop * 0.25), bottomAnchor + d * (spreadBot * 0.25)},
                                      false, InternalKind::PleatLine, "折痕线", nextId));
        ids.push_back(addInternalLine(piece, {topAnchor + d * (spreadTop * 0.75), bottomAnchor + d * (spreadBot * 0.75)},
                                      false, InternalKind::PleatLine, "折痕线", nextId));
    }
    return ids;
}

} // namespace

EntityId createPleatWithCap(Piece& piece, int segIdx, double t,
                            PleatKind kind, double topDepthMm, double bottomDepthMm,
                            bool foldRight, uint64_t& nextId) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3) return kInvalidId;
    segIdx = ((segIdx % n) + n) % n;
    t = clampDouble(t, 0.08, 0.92);

    const double dTop = std::max(3.0, topDepthMm);
    const double dBot = (kind == PleatKind::Variable) ? std::max(0.0, bottomDepthMm) : dTop;
    const double spreadTop = pleatSpreadFor(kind, dTop);
    const double spreadBot = pleatSpreadFor(kind, dBot);

    const Vec2 a = piece.boundary[segIdx].pos;
    const Vec2 b = piece.boundary[(segIdx + 1) % n].pos;
    const Vec2 d = (b - a).normalized();
    if (d.lengthSq() < 1e-12) return kInvalidId;

    const double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    const Vec2 inward = (sArea >= 0.0) ? Vec2{-d.y, d.x} : Vec2{d.y, -d.x};
    const Vec2 topAnchor = a + (b - a) * t;
    const Vec2 bottomAnchor = findOppositeEdgeHit(piece, topAnchor, inward);
    const double height = std::max(1.0, (bottomAnchor - topAnchor).length());

    auto spreadAtPoint = [&](const Vec2& p) -> double {
        double h = clampDouble((p - topAnchor).dot(inward) / height, 0.0, 1.0);
        return spreadTop * (1.0 - h) + spreadBot * h;
    };

    // Spread all geometry strictly on the +d side of the pleat line
    for (auto& cp : piece.boundary) {
        if ((cp.pos - topAnchor).dot(d) > 1e-3) {
            cp.pos += d * spreadAtPoint(cp.pos);
        }
    }
    for (auto& in : piece.internals) {
        for (auto& cp : in.points) {
            if ((cp.pos - topAnchor).dot(d) > 1e-3) {
                cp.pos += d * spreadAtPoint(cp.pos);
            }
        }
    }
    for (auto& dh : piece.drillHoles) {
        if ((dh.pos - topAnchor).dot(d) > 1e-3) {
            dh.pos += d * spreadAtPoint(dh.pos);
        }
    }

    const double seam = piece.boundary[segIdx].seamAllowance;
    const CornerType ct = piece.boundary[segIdx].cornerType;
    auto capPts = buildPleatSawtoothCap(topAnchor, d, inward, spreadTop, kind, foldRight, seam, ct, nextId);

    piece.boundary.insert(piece.boundary.begin() + segIdx + 1, capPts.begin(), capPts.end());
    shiftNotchesForInsert(piece, segIdx, static_cast<int>(capPts.size()));

    PleatSpec spec;
    spec.id = nextId++;
    spec.name = (kind == PleatKind::Box) ? ("工字褶 " + std::to_string(piece.pleats.size() + 1))
              : (kind == PleatKind::InvertedBox) ? ("反工字褶 " + std::to_string(piece.pleats.size() + 1))
              : (kind == PleatKind::Variable) ? ("变量褶 " + std::to_string(piece.pleats.size() + 1))
              : ("刀褶 " + std::to_string(piece.pleats.size() + 1));
    spec.kind = kind;
    spec.anchorSegIdx = segIdx;
    spec.anchorT = t;
    spec.topAnchorLocal = topAnchor;
    spec.bottomAnchorLocal = bottomAnchor;
    spec.topDepthMm = dTop;
    spec.bottomDepthMm = dBot;
    spec.foldRight = foldRight;
    spec.isOpen = true;
    for (const auto& cp : capPts) spec.capPointIds.push_back(cp.id);
    spec.internalIds = addPleatCreaseInternals(piece, topAnchor, bottomAnchor, d, spreadTop, spreadBot, kind, nextId);
    spec.notchIds.push_back(addNotch(piece, segIdx + 1, 0.0, NotchType::Slit, 5.0, 2.0, nextId));
    spec.notchIds.push_back(addNotch(piece, segIdx + static_cast<int>(capPts.size()) - 1, 1.0, NotchType::Slit, 5.0, 2.0, nextId));

    piece.pleats.push_back(spec);
    resetGrainlineCenter(piece);
    rebuildSeamOutline(piece);
    return spec.id;
}

std::vector<EntityId> createMultiplePleats(Piece& piece, int segIdx, int count,
                                           PleatKind kind, double depthMm,
                                           double spacingMm, bool foldRight, uint64_t& nextId) {
    std::vector<EntityId> ids;
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || count <= 0) return ids;
    count = std::min(count, 20);
    segIdx = ((segIdx % n) + n) % n;

    const Vec2 origA = piece.boundary[segIdx].pos;
    const Vec2 origB = piece.boundary[(segIdx + 1) % n].pos;
    const double origLen = (origB - origA).length();
    if (origLen < 4.0) return ids;

    // Determine positions along original segment from highest to lowest
    std::vector<double> dists;
    dists.reserve(count);
    const double totalSpan = spacingMm * static_cast<double>(count - 1);
    if (spacingMm > 1.0 && totalSpan < origLen * 0.85) {
        const double startD = (origLen - totalSpan) * 0.5;
        for (int i = 0; i < count; ++i) {
            dists.push_back(startD + spacingMm * static_cast<double>(i));
        }
    } else {
        for (int i = 1; i <= count; ++i) {
            dists.push_back(origLen * (static_cast<double>(i) / static_cast<double>(count + 1)));
        }
    }

    for (int i = count - 1; i >= 0; --i) {
        Vec2 curA = piece.boundary[segIdx].pos;
        Vec2 curB = piece.boundary[(segIdx + 1) % static_cast<int>(piece.boundary.size())].pos;
        double curLen = (curB - curA).length();
        if (curLen < 2.0) continue;
        double tLocal = clampDouble(dists[i] / curLen, 0.08, 0.92);
        EntityId id = createPleatWithCap(piece, segIdx, tLocal, kind, depthMm, depthMm, foldRight, nextId);
        if (id != kInvalidId) ids.push_back(id);
    }
    std::reverse(ids.begin(), ids.end());
    return ids;
}

bool togglePleatOpenClosed(Piece& piece, EntityId pleatId, uint64_t& nextId) {
    PleatSpec* spec = nullptr;
    for (auto& pl : piece.pleats) {
        if (pl.id == pleatId) { spec = &pl; break; }
    }
    if (!spec || spec->capPointIds.empty()) return false;

    const double spreadTop = pleatSpreadFor(spec->kind, spec->topDepthMm);
    const double spreadBot = pleatSpreadFor(spec->kind, spec->bottomDepthMm);
    Vec2 inward = (spec->bottomAnchorLocal - spec->topAnchorLocal);
    const double height = std::max(1.0, inward.length());
    inward = inward / height;

    // Determine exact tangent d along the pleat edge
    Vec2 d{-inward.y, inward.x};
    const double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    if (sArea >= 0.0) {
        // CCW: inward = (-dy, dx) => d = (inward.y, -inward.x)
        d = Vec2{inward.y, -inward.x};
    } else {
        d = Vec2{-inward.y, inward.x};
    }

    std::unordered_set<EntityId> ownInternals(spec->internalIds.begin(), spec->internalIds.end());
    std::unordered_set<EntityId> capSet(spec->capPointIds.begin(), spec->capPointIds.end());

    auto spreadAt = [&](const Vec2& p) -> double {
        double h = clampDouble((p - spec->topAnchorLocal).dot(inward) / height, 0.0, 1.0);
        return spreadTop * (1.0 - h) + spreadBot * h;
    };

    if (spec->isOpen) {
        // Collapse open pleat -> closed preview state
        const int iFirst = findBoundaryIndexById(piece, spec->capPointIds.front());
        const int iLast = findBoundaryIndexById(piece, spec->capPointIds.back());
        if (iFirst < 0) return false;
        if (iLast >= 0) {
            Vec2 span = piece.boundary[iLast].pos - piece.boundary[iFirst].pos;
            if (span.length() > 1e-3) d = span.normalized();
        }
        const Vec2 topA = piece.boundary[iFirst].pos;
        spec->topAnchorLocal = topA;

        // Shift all non-cap vertices on the +d side back by -d * spreadAt(p)
        for (auto& cp : piece.boundary) {
            if (capSet.count(cp.id) > 0) continue;
            double sp = spreadAt(cp.pos);
            if ((cp.pos - topA).dot(d) > sp * 0.5) {
                cp.pos -= d * sp;
            }
        }
        for (auto& in : piece.internals) {
            if (ownInternals.count(in.id) > 0) continue;
            for (auto& cp : in.points) {
                double sp = spreadAt(cp.pos);
                if ((cp.pos - topA).dot(d) > sp * 0.5) {
                    cp.pos -= d * sp;
                }
            }
        }
        for (auto& dh : piece.drillHoles) {
            double sp = spreadAt(dh.pos);
            if ((dh.pos - topA).dot(d) > sp * 0.5) {
                dh.pos -= d * sp;
            }
        }

        // Keep only first anchor vertex from capPointIds
        const EntityId anchorId = spec->capPointIds.front();
        capSet.erase(anchorId);
        piece.boundary.erase(
            std::remove_if(piece.boundary.begin(), piece.boundary.end(),
                           [&](const ContourPoint& cp) { return capSet.count(cp.id) > 0; }),
            piece.boundary.end());
        clampNotchesToBoundary(piece);

        // Replace open crease lines with a single closed pleat marker
        piece.internals.erase(
            std::remove_if(piece.internals.begin(), piece.internals.end(),
                           [&](const InternalShape& s) { return ownInternals.count(s.id) > 0; }),
            piece.internals.end());
        spec->internalIds.clear();
        spec->internalIds.push_back(
            addInternalLine(piece, {topA, spec->bottomAnchorLocal}, false, InternalKind::PleatLine, "闭合褶标记", nextId));

        spec->capPointIds = {anchorId};
        spec->isOpen = false;
        resetGrainlineCenter(piece);
        rebuildSeamOutline(piece);
        return true;
    } else {
        // Reopen closed pleat -> expanded state with sawtooth cap
        const int iAnchor = findBoundaryIndexById(piece, spec->capPointIds.front());
        if (iAnchor < 0) return false;

        const Vec2 topA = piece.boundary[iAnchor].pos;
        const double seam = piece.boundary[iAnchor].seamAllowance;
        const CornerType ct = piece.boundary[iAnchor].cornerType;
        spec->topAnchorLocal = topA;

        for (auto& cp : piece.boundary) {
            if (cp.id == spec->capPointIds.front()) continue;
            if ((cp.pos - topA).dot(d) > 1e-3) {
                cp.pos += d * spreadAt(cp.pos);
            }
        }
        for (auto& in : piece.internals) {
            if (ownInternals.count(in.id) > 0) continue;
            for (auto& cp : in.points) {
                if ((cp.pos - topA).dot(d) > 1e-3) {
                    cp.pos += d * spreadAt(cp.pos);
                }
            }
        }
        for (auto& dh : piece.drillHoles) {
            if ((dh.pos - topA).dot(d) > 1e-3) {
                dh.pos += d * spreadAt(dh.pos);
            }
        }

        // Rebuild sawtooth cap reusing the anchor vertex ID as cap[0]
        auto newCap = buildPleatSawtoothCap(topA, d, inward, spreadTop, spec->kind, spec->foldRight, seam, ct, nextId);
        newCap[0].id = spec->capPointIds.front();
        piece.boundary.insert(piece.boundary.begin() + iAnchor + 1, newCap.begin() + 1, newCap.end());
        shiftNotchesForInsert(piece, iAnchor, static_cast<int>(newCap.size()) - 1);

        // Rebuild open crease internal lines
        piece.internals.erase(
            std::remove_if(piece.internals.begin(), piece.internals.end(),
                           [&](const InternalShape& s) { return ownInternals.count(s.id) > 0; }),
            piece.internals.end());
        spec->internalIds = addPleatCreaseInternals(piece, topA, spec->bottomAnchorLocal, d, spreadTop, spreadBot, spec->kind, nextId);

        spec->capPointIds.clear();
        for (const auto& cp : newCap) spec->capPointIds.push_back(cp.id);
        spec->isOpen = true;
        resetGrainlineCenter(piece);
        rebuildSeamOutline(piece);
        return true;
    }
}

bool addFullnessTwoEnd(Piece& piece, Vec2 slashStartLocal, Vec2 slashEndLocal,
                       double spreadStartMm, double spreadEndMm, uint64_t& nextId) {
    if (piece.boundary.size() < 3) return false;
    if (std::fabs(spreadStartMm) < 0.1 && std::fabs(spreadEndMm) < 0.1) return false;

    const Vec2 axis = slashEndLocal - slashStartLocal;
    const double slashLen = axis.length();
    if (slashLen < 1.0) return false;

    const Vec2 u = axis / slashLen;
    const Vec2 n = u.perp(); // +n side moves away from -n side
    const double sinA = clampDouble((spreadEndMm - spreadStartMm) / slashLen, -0.95, 0.95);
    const double alpha = std::asin(sinA);

    auto transformPlusSide = [&](const Vec2& p) -> Vec2 {
        return (slashStartLocal + n * spreadStartMm) + (p - slashStartLocal).rotated(alpha);
    };

    const Vec2 farA = slashStartLocal - u * 5000.0;
    const Vec2 farB = slashEndLocal + u * 5000.0;
    const size_t bn = piece.boundary.size();

    // Deterministic pass: transform original vertices on +n side, and insert paired split vertices at slash crossings
    std::vector<ContourPoint> finalBoundary;
    finalBoundary.reserve(bn + 4);
    int moved = 0;
    for (size_t i = 0; i < bn; ++i) {
        ContourPoint cA = piece.boundary[i];
        const ContourPoint& cB = piece.boundary[(i + 1) % bn];
        const double sA = (cA.pos - slashStartLocal).dot(n);
        const double sB = (cB.pos - slashStartLocal).dot(n);

        if (sA > 1e-3) {
            cA.pos = transformPlusSide(cA.pos);
            ++moved;
        }
        finalBoundary.push_back(cA);

        auto inter = intersectSegments(farA, farB, piece.boundary[i].pos, cB.pos, 1e-5);
        if (inter.hit && inter.tB > 0.01 && inter.tB < 0.99) {
            ContourPoint pStatic{nextId++, inter.point, false, false, cA.seamAllowance, cA.cornerType};
            ContourPoint pMoved{nextId++, transformPlusSide(inter.point), false, false, cA.seamAllowance, cA.cornerType};
            if (sA <= 0.0 && sB > 0.0) {
                finalBoundary.push_back(pStatic);
                finalBoundary.push_back(pMoved);
            } else if (sA > 0.0 && sB <= 0.0) {
                finalBoundary.push_back(pMoved);
                finalBoundary.push_back(pStatic);
            }
        }
    }
    if (moved == 0) return false;

    piece.boundary = std::move(finalBoundary);
    for (auto& in : piece.internals) {
        for (auto& cp : in.points) {
            if ((cp.pos - slashStartLocal).dot(n) > 1e-3) {
                cp.pos = transformPlusSide(cp.pos);
            }
        }
    }
    for (auto& dh : piece.drillHoles) {
        if ((dh.pos - slashStartLocal).dot(n) > 1e-3) {
            dh.pos = transformPlusSide(dh.pos);
        }
    }

    addInternalLine(piece, {slashStartLocal, slashEndLocal}, false, InternalKind::Reference, "双端加容位线", nextId);
    clampNotchesToBoundary(piece);
    ensureCCWWinding(piece);
    resetGrainlineCenter(piece);
    rebuildSeamOutline(piece);
    return true;
}

// ============================================================================
// Tier 2: M15 Parametric Prototype Piece Generators
// ============================================================================

Piece makePolygonPiece(uint64_t& nextId, const std::string& name, int sides,
                       double radiusMm, const std::string& fabric, double seamMm) {
    Piece p;
    p.id = nextId++;
    p.name = name.empty() ? "多边形裁片" : name;
    p.fabricType = fabric;
    const int n = std::max(3, std::min(sides, 64));
    const double r = std::max(5.0, radiusMm);
    p.boundary.reserve(n);
    for (int i = 0; i < n; ++i) {
        double ang = (2.0 * kPi * static_cast<double>(i)) / static_cast<double>(n) - kPi * 0.5;
        p.boundary.push_back({nextId++, {r * (1.0 + std::cos(ang)), r * (1.0 + std::sin(ang))},
                              false, false, seamMm, CornerType::Miter});
    }
    ensureCCWWinding(p);
    resetGrainlineCenter(p);
    rebuildSeamOutline(p);
    return p;
}

Piece makeSectorPiece(uint64_t& nextId, const std::string& name, double innerRadiusMm,
                      double outerRadiusMm, double sweepDeg, int arcSegs,
                      const std::string& fabric, double seamMm) {
    Piece p;
    p.id = nextId++;
    p.name = name.empty() ? "扇形裁片" : name;
    p.fabricType = fabric;

    const double rIn = std::max(0.0, innerRadiusMm);
    const double rOut = std::max(rIn + 10.0, outerRadiusMm);
    const double sweepRad = clampDouble(sweepDeg, 5.0, 355.0) * kPi / 180.0;
    const int segs = std::max(4, std::min(arcSegs, 128));
    const double a0 = -sweepRad * 0.5;

    // Outer arc CCW from a0 to a0 + sweepRad
    for (int i = 0; i <= segs; ++i) {
        double ang = a0 + sweepRad * (static_cast<double>(i) / static_cast<double>(segs));
        bool curve = (i > 0 && i < segs);
        p.boundary.push_back({nextId++, {rOut * std::cos(ang), rOut * std::sin(ang)},
                              curve, false, seamMm, CornerType::Miter});
    }
    // Inner arc CW from a0 + sweepRad back to a0 (or apex if rIn <= 0.5)
    if (rIn <= 0.5) {
        p.boundary.push_back({nextId++, {0.0, 0.0}, false, false, seamMm, CornerType::Miter});
    } else {
        for (int i = segs; i >= 0; --i) {
            double ang = a0 + sweepRad * (static_cast<double>(i) / static_cast<double>(segs));
            bool curve = (i > 0 && i < segs);
            p.boundary.push_back({nextId++, {rIn * std::cos(ang), rIn * std::sin(ang)},
                                  curve, false, seamMm, CornerType::Miter});
        }
    }

    // Normalize local origin to (0, 0)
    BBox bb = computeBBox(rawBoundaryPoints(p));
    if (bb.valid()) {
        for (auto& cp : p.boundary) cp.pos -= Vec2{bb.minX, bb.minY};
    }
    ensureCCWWinding(p);
    resetGrainlineCenter(p);
    rebuildSeamOutline(p);
    return p;
}

Piece makeArcPiece(uint64_t& nextId, const std::string& name, double bandWidthMm,
                   double topLengthMm, double bottomLengthMm, int arcSegs,
                   const std::string& fabric, double seamMm) {
    const double bw = std::max(5.0, bandWidthMm);
    const double lTop = std::max(10.0, topLengthMm);
    const double lBot = std::max(10.0, bottomLengthMm);
    const double diff = std::fabs(lBot - lTop);
    if (diff < 0.5) {
        return makeRectanglePiece(nextId, name.empty() ? "弧形裁片" : name, lTop, bw, fabric, seamMm);
    }

    const double lMin = std::min(lTop, lBot);
    const double theta = clampDouble(diff / bw, 0.02, 1.95 * kPi);
    const double rIn = lMin / theta;
    const double rOut = rIn + bw;
    return makeSectorPiece(nextId, name.empty() ? "弧形裁片" : name,
                           rIn, rOut, theta * 180.0 / kPi, arcSegs, fabric, seamMm);
}

Piece makeSpiralPiece(uint64_t& nextId, const std::string& name, double turns,
                      double innerRadiusMm, double bandWidthMm, int ptsPerTurn,
                      const std::string& fabric, double seamMm) {
    Piece p;
    p.id = nextId++;
    p.name = name.empty() ? "螺旋形裁片" : name;
    p.fabricType = fabric;

    const double tCount = clampDouble(turns, 0.25, 5.0);
    const double r0 = std::max(5.0, innerRadiusMm);
    const double bw = std::max(5.0, bandWidthMm);
    const double pitch = bw * 1.18; // keeps adjacent spiral turns cleanly separated
    const int steps = std::max(12, static_cast<int>(std::round(tCount * std::max(12, ptsPerTurn))));
    const double totalAng = 2.0 * kPi * tCount;

    // Outer spiral forward
    for (int i = 0; i <= steps; ++i) {
        double u = static_cast<double>(i) / static_cast<double>(steps);
        double ang = u * totalAng;
        double r = r0 + bw + pitch * tCount * u;
        p.boundary.push_back({nextId++, {r * std::cos(ang), r * std::sin(ang)},
                              (i > 0 && i < steps), false, seamMm, CornerType::Miter});
    }
    // Inner spiral backward
    for (int i = steps; i >= 0; --i) {
        double u = static_cast<double>(i) / static_cast<double>(steps);
        double ang = u * totalAng;
        double r = r0 + pitch * tCount * u;
        p.boundary.push_back({nextId++, {r * std::cos(ang), r * std::sin(ang)},
                              (i > 0 && i < steps), false, seamMm, CornerType::Miter});
    }

    BBox bb = computeBBox(rawBoundaryPoints(p));
    if (bb.valid()) {
        for (auto& cp : p.boundary) cp.pos -= Vec2{bb.minX, bb.minY};
    }
    ensureCCWWinding(p);
    resetGrainlineCenter(p);
    rebuildSeamOutline(p);
    return p;
}

// ============================================================================
// Tier 2: M16 / M17 / M18 / M19 Drafting, Trimming, Tracing, Folding, Shrinkage
// ============================================================================

bool trimInternalAtBoundary(Piece& piece, EntityId internalId) {
    InternalShape* target = findInternalById(piece, internalId);
    if (!target || target->closed || target->points.size() < 2) return false;
    auto poly = tessellateBoundary(piece.boundary, true, 0.5);
    const size_t bn = poly.size();
    if (bn < 3) return false;

    // Collect all sub-chains strictly inside the piece boundary
    std::vector<std::vector<Vec2>> chains;
    std::vector<Vec2> curChain;

    auto flushChain = [&]() {
        if (curChain.size() >= 2) chains.push_back(curChain);
        curChain.clear();
    };

    for (size_t s = 0; s + 1 < target->points.size(); ++s) {
        const Vec2 p0 = target->points[s].pos;
        const Vec2 p1 = target->points[s + 1].pos;

        std::vector<double> ts = {0.0, 1.0};
        for (size_t bi = 0; bi < bn; ++bi) {
            auto inter = intersectSegments(p0, p1, poly[bi], poly[(bi + 1) % bn], 1e-6);
            if (inter.hit && inter.tA > 1e-5 && inter.tA < 1.0 - 1e-5) {
                ts.push_back(inter.tA);
            }
        }
        std::sort(ts.begin(), ts.end());
        std::vector<double> uniqTs;
        for (double tv : ts) {
            if (uniqTs.empty() || tv - uniqTs.back() > 1e-4) uniqTs.push_back(tv);
        }

        for (size_t k = 0; k + 1 < uniqTs.size(); ++k) {
            Vec2 a = p0 + (p1 - p0) * uniqTs[k];
            Vec2 b = p0 + (p1 - p0) * uniqTs[k + 1];
            Vec2 mid = (a + b) * 0.5;
            if (pointInPolygon(mid, poly)) {
                if (curChain.empty() || !curChain.back().nearlyEqual(a, 1e-3)) {
                    curChain.push_back(a);
                }
                curChain.push_back(b);
            } else {
                flushChain();
            }
        }
    }
    flushChain();
    if (chains.empty()) return false;

    // Pick longest inside chain
    size_t bestIdx = 0;
    double bestLen = -1.0;
    for (size_t i = 0; i < chains.size(); ++i) {
        double len = polygonPerimeter(chains[i], false);
        if (len > bestLen) { bestLen = len; bestIdx = i; }
    }

    const auto& kept = chains[bestIdx];
    uint64_t nextLocalId = 1;
    for (const auto& cp : target->points) nextLocalId = std::max(nextLocalId, cp.id + 1);
    std::vector<ContourPoint> rebuilt;
    rebuilt.reserve(kept.size());
    for (const auto& pt : kept) {
        rebuilt.push_back({nextLocalId++, pt, false, false, 0.0, CornerType::Miter});
    }
    target->points = std::move(rebuilt);
    return true;
}

bool joinOpenInternals(Piece& piece, EntityId idA, EntityId idB, double tolMm) {
    if (idA == idB) return false;
    int idxA = -1;
    int idxB = -1;
    for (size_t i = 0; i < piece.internals.size(); ++i) {
        if (piece.internals[i].id == idA) idxA = static_cast<int>(i);
        if (piece.internals[i].id == idB) idxB = static_cast<int>(i);
    }
    if (idxA < 0 || idxB < 0) return false;
    auto& sA = piece.internals[idxA];
    auto& sB = piece.internals[idxB];
    if (sA.closed || sB.closed || sA.points.size() < 2 || sB.points.size() < 2) return false;

    double d0 = (sA.points.back().pos - sB.points.front().pos).length();
    double d1 = (sA.points.back().pos - sB.points.back().pos).length();
    double d2 = (sA.points.front().pos - sB.points.front().pos).length();
    double d3 = (sA.points.front().pos - sB.points.back().pos).length();

    int mode = 0;
    double best = d0;
    if (d1 < best) { best = d1; mode = 1; }
    if (d2 < best) { best = d2; mode = 2; }
    if (d3 < best) { best = d3; mode = 3; }

    if (best > std::max(0.01, tolMm)) return false;

    if (mode == 1) {
        std::reverse(sB.points.begin(), sB.points.end());
    } else if (mode == 2) {
        std::reverse(sA.points.begin(), sA.points.end());
    } else if (mode == 3) {
        std::reverse(sA.points.begin(), sA.points.end());
        std::reverse(sB.points.begin(), sB.points.end());
    }

    size_t startB = (sA.points.back().pos.nearlyEqual(sB.points.front().pos, 0.15)) ? 1 : 0;
    for (size_t k = startB; k < sB.points.size(); ++k) {
        sA.points.push_back(sB.points[k]);
    }
    if (sA.points.size() >= 3 && (sA.points.front().pos - sA.points.back().pos).length() <= tolMm) {
        if (sA.points.front().pos.nearlyEqual(sA.points.back().pos, 0.15)) {
            sA.points.pop_back();
        }
        sA.closed = true;
    }

    piece.internals.erase(piece.internals.begin() + idxB);
    return true;
}

bool chamferCorner(Piece& piece, int ptIdx, double cutDistMm, uint64_t& nextId) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || cutDistMm <= 0.1) return false;
    ptIdx = ((ptIdx % n) + n) % n;
    const int prevIdx = (ptIdx + n - 1) % n;
    const int nextIdx = (ptIdx + 1) % n;

    const Vec2 p = piece.boundary[ptIdx].pos;
    const Vec2 prev = piece.boundary[prevIdx].pos;
    const Vec2 next = piece.boundary[nextIdx].pos;
    const double len1 = (prev - p).length();
    const double len2 = (next - p).length();
    if (len1 < 0.5 || len2 < 0.5) return false;

    const double d1 = std::min(cutDistMm, len1 * 0.45);
    const double d2 = std::min(cutDistMm, len2 * 0.45);
    const Vec2 t1 = p + (prev - p).normalized() * d1;
    const Vec2 t2 = p + (next - p).normalized() * d2;

    const double seam = piece.boundary[ptIdx].seamAllowance;
    const CornerType ct = piece.boundary[ptIdx].cornerType;
    ContourPoint c1{nextId++, t1, false, false, seam, ct};
    ContourPoint c2{nextId++, t2, false, false, seam, ct};

    piece.boundary.erase(piece.boundary.begin() + ptIdx);
    piece.boundary.insert(piece.boundary.begin() + ptIdx, {c1, c2});
    shiftNotchesForInsert(piece, ptIdx, 1);
    rebuildSeamOutline(piece);
    return true;
}

bool setSegmentLengthExact(Piece& piece, int segIdx, double newLengthMm, bool moveEndPoint) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 2 || newLengthMm < 0.5) return false;
    segIdx = ((segIdx % n) + n) % n;
    const int nextIdx = (segIdx + 1) % n;

    auto& ptA = piece.boundary[segIdx];
    auto& ptB = piece.boundary[nextIdx];
    const Vec2 diff = ptB.pos - ptA.pos;
    const double chord = diff.length();
    if (chord < 1e-6) return false;
    const Vec2 dir = diff / chord;

    if (!ptA.isCurve && !ptB.isCurve) {
        if (moveEndPoint) ptB.pos = ptA.pos + dir * newLengthMm;
        else ptA.pos = ptB.pos - dir * newLengthMm;
        rebuildSeamOutline(piece);
        return true;
    }

    // Curved segment: damped iterative convergence on endpoint along chord direction
    const Vec2 anchor = moveEndPoint ? ptA.pos : ptB.pos;
    double curChord = chord;
    for (int iter = 0; iter < 16; ++iter) {
        const double curArc = segmentArcLength(piece, segIdx);
        const double err = newLengthMm - curArc;
        if (std::fabs(err) < 0.01) break;
        curChord = std::max(0.5, curChord + err * 0.85);
        if (moveEndPoint) ptB.pos = anchor + dir * curChord;
        else ptA.pos = anchor - dir * curChord;
    }
    rebuildSeamOutline(piece);
    return true;
}

int addSplineSupportPoints(Piece& piece, double maxBulgeMm, uint64_t& nextId) {
    const double tol = std::max(0.2, maxBulgeMm);
    int added = 0;
    for (int pass = 0; pass < 4 && piece.boundary.size() < 400; ++pass) {
        bool splitAny = false;
        for (size_t i = 0; i < piece.boundary.size(); ++i) {
            const size_t n = piece.boundary.size();
            const auto& a = piece.boundary[i];
            const auto& b = piece.boundary[(i + 1) % n];
            if (!a.isCurve && !b.isCurve) continue;

            Vec2 c1, c2;
            computeSegmentBezier(piece.boundary, i, true, c1, c2);
            // Midpoint of cubic Bezier at t=0.5: (p0 + 3*c1 + 3*c2 + p3) / 8
            Vec2 midBezier = (a.pos + c1 * 3.0 + c2 * 3.0 + b.pos) * 0.125;
            double bulge = pointToSegment(midBezier, a.pos, b.pos).dist;
            if (bulge > tol) {
                addPointOnSegment(piece, static_cast<int>(i), 0.5, true, nextId);
                ++added;
                ++i; // skip over newly inserted segment in this pass
                splitAny = true;
            }
        }
        if (!splitAny) break;
    }
    return added;
}

int alignPointsByLine(Piece& piece, const std::vector<EntityId>& ptIds, Vec2 lineA, Vec2 lineB) {
    if (ptIds.empty() || (lineB - lineA).lengthSq() < 1e-10) return 0;
    std::unordered_set<EntityId> set(ptIds.begin(), ptIds.end());
    int moved = 0;
    for (auto& cp : piece.boundary) {
        if (set.count(cp.id)) {
            cp.pos = projectOntoLine(cp.pos, lineA, lineB);
            ++moved;
        }
    }
    for (auto& in : piece.internals) {
        for (auto& cp : in.points) {
            if (set.count(cp.id)) {
                cp.pos = projectOntoLine(cp.pos, lineA, lineB);
                ++moved;
            }
        }
    }
    if (moved > 0) rebuildSeamOutline(piece);
    return moved;
}

bool moveSubsegment(Piece& piece, int startIdx, int endIdx, Vec2 localDelta) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || !localDelta.isFinite()) return false;
    startIdx = ((startIdx % n) + n) % n;
    endIdx = ((endIdx % n) + n) % n;
    int cur = startIdx;
    for (int guard = 0; guard < n; ++guard) {
        piece.boundary[cur].pos += localDelta;
        if (cur == endIdx) break;
        cur = (cur + 1) % n;
    }
    rebuildSeamOutline(piece);
    return true;
}

bool rotateSubsegment(Piece& piece, int startIdx, int endIdx, Vec2 pivotLocal, double deltaDeg) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 3 || !std::isfinite(deltaDeg)) return false;
    startIdx = ((startIdx % n) + n) % n;
    endIdx = ((endIdx % n) + n) % n;
    const double rad = deltaDeg * kPi / 180.0;
    int cur = startIdx;
    for (int guard = 0; guard < n; ++guard) {
        piece.boundary[cur].pos = pivotLocal + (piece.boundary[cur].pos - pivotLocal).rotated(rad);
        if (cur == endIdx) break;
        cur = (cur + 1) % n;
    }
    rebuildSeamOutline(piece);
    return true;
}

bool scalePieceWithShrinkage(Piece& piece, double scaleXPercent, double scaleYPercent,
                             bool preserveNotches, bool preserveDrills) {
    if (piece.boundary.size() < 3 || scaleXPercent <= 0.1 || scaleYPercent <= 0.1) return false;
    const double sx = scaleXPercent / 100.0;
    const double sy = scaleYPercent / 100.0;
    const double sAvg = 0.5 * (sx + sy);
    BBox bb = computeBBox(rawBoundaryPoints(piece));
    Vec2 c = bb.valid() ? bb.center() : Vec2{0.0, 0.0};

    auto scalePt = [&](Vec2& p) {
        p.x = c.x + (p.x - c.x) * sx;
        p.y = c.y + (p.y - c.y) * sy;
    };

    for (auto& cp : piece.boundary) scalePt(cp.pos);
    for (auto& in : piece.internals) {
        for (auto& cp : in.points) scalePt(cp.pos);
        if (in.closed && in.seamVisible) rebuildInternalSeamOutline(in);
    }
    for (auto& dh : piece.drillHoles) {
        scalePt(dh.pos);
        if (!preserveDrills) dh.radiusMm = std::max(0.5, dh.radiusMm * sAvg);
    }
    if (!preserveNotches) {
        for (auto& nt : piece.notches) {
            nt.depthMm = std::max(1.0, nt.depthMm * sAvg);
            nt.widthMm = std::max(1.0, nt.widthMm * sAvg);
        }
    }
    for (auto& tx : piece.texts) scalePt(tx.pos);
    for (auto& d : piece.darts) {
        scalePt(d.apexLocal);
        d.widthMm *= sAvg;
        d.depthMm *= sAvg;
    }
    for (auto& pl : piece.pleats) {
        scalePt(pl.topAnchorLocal);
        scalePt(pl.bottomAnchorLocal);
        pl.topDepthMm *= sx;
        pl.bottomDepthMm *= sx;
    }
    for (auto& tr : piece.trackLines) {
        for (auto& p : tr.localPolyline) scalePt(p);
    }
    scalePt(piece.grainline.start);
    scalePt(piece.grainline.end);

    rebuildSeamOutline(piece);
    return true;
}

std::optional<Piece> tracePieceFromSegments(const PatternDocument& doc,
                                            const std::vector<SegmentTarget>& chain,
                                            uint64_t& nextId) {
    if (chain.empty()) return std::nullopt;
    std::vector<Vec2> worldPts;
    double seamMm = 10.0;
    std::string fabric = "主布";

    for (const auto& st : chain) {
        const Piece* p = doc.findPiece(st.pieceId);
        if (!p || p->boundary.size() < 2) continue;
        const size_t n = p->boundary.size();
        const size_t idx = static_cast<size_t>(((st.segIdx % static_cast<int>(n)) + static_cast<int>(n)) % static_cast<int>(n));
        if (worldPts.empty()) {
            seamMm = p->boundary[idx].seamAllowance;
            fabric = p->fabricType;
        }

        const auto& a = p->boundary[idx];
        const auto& b = p->boundary[(idx + 1) % n];
        std::vector<Vec2> segWorld;
        if (!a.isCurve && !b.isCurve) {
            segWorld = {p->transform.apply(a.pos), p->transform.apply(b.pos)};
        } else {
            Vec2 c1, c2;
            computeSegmentBezier(p->boundary, idx, true, c1, c2);
            auto sampled = sampleCubicBezier(a.pos, c1, c2, b.pos, 0.5);
            segWorld.reserve(sampled.size());
            for (const auto& lp : sampled) segWorld.push_back(p->transform.apply(lp));
        }
        if (st.reverse) {
            std::reverse(segWorld.begin(), segWorld.end());
        }

        // Stitch to accumulated chain (clipping at exact intersection if adjacent segments cross)
        if (!worldPts.empty() && segWorld.size() >= 2 && worldPts.size() >= 2) {
            auto inter = intersectSegments(worldPts[worldPts.size() - 2], worldPts.back(),
                                           segWorld[0], segWorld[1], 1e-4);
            if (inter.hit) {
                worldPts.back() = inter.point;
                segWorld[0] = inter.point;
            }
        }
        for (const auto& wp : segWorld) {
            if (worldPts.empty() || !worldPts.back().nearlyEqual(wp, 0.25)) {
                worldPts.push_back(wp);
            }
        }
    }
    if (worldPts.size() >= 2 && worldPts.front().nearlyEqual(worldPts.back(), 0.5)) {
        worldPts.pop_back();
    }
    if (worldPts.size() < 3 || polygonArea(worldPts) < 1.0) return std::nullopt;

    BBox bb = computeBBox(worldPts);
    Piece traced;
    traced.id = nextId++;
    traced.name = "描绘建片";
    traced.fabricType = fabric;
    traced.seamVisible = (seamMm > 1e-4);
    traced.transform.translation = {bb.minX, bb.minY};
    traced.boundary.reserve(worldPts.size());
    for (const auto& wp : worldPts) {
        traced.boundary.push_back({nextId++, wp - Vec2{bb.minX, bb.minY}, false, false, seamMm, CornerType::Miter});
    }
    ensureCCWWinding(traced);
    resetGrainlineCenter(traced);
    rebuildSeamOutline(traced);
    return traced;
}

std::optional<Piece> foldPieceAlongLine(const Piece& piece, Vec2 lineA, Vec2 lineB,
                                        bool foldLeftSide, uint64_t& nextId) {
    if (piece.boundary.size() < 3 || (lineB - lineA).length() < 1e-4) return std::nullopt;
    const Vec2 lineDir = (lineB - lineA).normalized();

    auto cutRes = cutPieceByLine(piece, lineA, lineB, nextId);
    if (cutRes.has_value()) {
        Piece p1 = std::move(cutRes->first);
        Piece p2 = std::move(cutRes->second);
        Vec2 c1 = polygonCentroid(rawBoundaryPoints(p1));
        Vec2 c2 = polygonCentroid(rawBoundaryPoints(p2));
        double side1 = lineDir.cross(c1 - lineA);
        double side2 = lineDir.cross(c2 - lineA);

        bool p1IsLeft = (side1 >= side2);
        Piece stationary = (foldLeftSide == p1IsLeft) ? std::move(p2) : std::move(p1);
        Piece foldedFlap = (foldLeftSide == p1IsLeft) ? std::move(p1) : std::move(p2);

        stationary.name = piece.name + "_对折";
        stationary.transform = piece.transform;
        // Reflect folded flap across the fold line and embed as an internal reference overlay
        std::vector<Vec2> reflPts;
        reflPts.reserve(foldedFlap.boundary.size());
        for (const auto& cp : foldedFlap.boundary) {
            reflPts.push_back(reflectAcrossLine(cp.pos, lineA, lineB));
        }
        addInternalLine(stationary, reflPts, true, InternalKind::Reference, "折入重叠层", nextId);
        ensureCCWWinding(stationary);
        resetGrainlineCenter(stationary);
        rebuildSeamOutline(stationary);
        return stationary;
    }

    // Fallback when fold line does not slice completely across piece: reflect chosen side vertices directly
    Piece folded = piece;
    folded.id = nextId++;
    folded.name = piece.name + "_对折";
    for (auto& cp : folded.boundary) {
        double side = lineDir.cross(cp.pos - lineA);
        bool isLeft = (side > 0.0);
        if (isLeft == foldLeftSide) {
            cp.pos = reflectAcrossLine(cp.pos, lineA, lineB);
        }
    }
    ensureCCWWinding(folded);
    rebuildSeamOutline(folded);
    return folded;
}

std::optional<Piece> createGussetPiece(double widthMm, double lengthMm, double topCurveMm,
                                       uint64_t& nextId, const std::string& fabric) {
    const double w = std::max(10.0, widthMm);
    const double L = std::max(20.0, lengthMm);
    const double hw = w * 0.5;
    const double hl = L * 0.5;
    const bool curved = std::fabs(topCurveMm) > 0.5;

    Piece p;
    p.id = nextId++;
    p.name = "插角片";
    p.fabricType = fabric;
    if (!curved) {
        p.boundary = {
            {nextId++, {hw, 0.0}, false, false, 10.0, CornerType::Miter},
            {nextId++, {w, hl}, false, false, 10.0, CornerType::Miter},
            {nextId++, {hw, L}, false, false, 10.0, CornerType::Miter},
            {nextId++, {0.0, hl}, false, false, 10.0, CornerType::Miter}
        };
    } else {
        p.boundary = {
            {nextId++, {hw, 0.0}, false, false, 10.0, CornerType::Miter},
            {nextId++, {w, hl}, true, false, 10.0, CornerType::Miter},
            {nextId++, {hw + hw * 0.45, L - hl * 0.22 + topCurveMm * 0.5}, true, false, 10.0, CornerType::Miter},
            {nextId++, {hw, L + topCurveMm}, true, false, 10.0, CornerType::Miter},
            {nextId++, {hw - hw * 0.45, L - hl * 0.22 + topCurveMm * 0.5}, true, false, 10.0, CornerType::Miter},
            {nextId++, {0.0, hl}, true, false, 10.0, CornerType::Miter}
        };
    }
    ensureCCWWinding(p);
    resetGrainlineCenter(p);
    rebuildSeamOutline(p);
    return p;
}

bool liveMirrorHalfSync(Piece& piece, EntityId editedPointId) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 4) return false;
    const int editIdx = findBoundaryIndexById(piece, editedPointId);
    if (editIdx < 0) return false;

    Vec2 axA, axB;
    if (piece.halfAxisSegIndex >= 0 && piece.halfAxisSegIndex < n) {
        axA = piece.boundary[piece.halfAxisSegIndex].pos;
        axB = piece.boundary[(piece.halfAxisSegIndex + 1) % n].pos;
    } else if ((piece.grainline.end - piece.grainline.start).lengthSq() > 1.0) {
        axA = piece.grainline.start;
        axB = piece.grainline.end;
    } else {
        BBox bb = computeBBox(rawBoundaryPoints(piece));
        if (!bb.valid()) return false;
        axA = {bb.center().x, bb.minY};
        axB = {bb.center().x, bb.maxY};
    }
    if ((axB - axA).lengthSq() < 1e-8) return false;

    const Vec2 editedPos = piece.boundary[editIdx].pos;
    if ((editedPos - projectOntoLine(editedPos, axA, axB)).length() < 0.25) {
        return false; // point lies on the symmetry axis itself
    }

    const Vec2 mirroredPos = reflectAcrossLine(editedPos, axA, axB);
    int bestTwin = -1;
    double bestDist = 1e30;
    for (int i = 0; i < n; ++i) {
        if (i == editIdx) continue;
        // Skip axis vertices
        if ((piece.boundary[i].pos - projectOntoLine(piece.boundary[i].pos, axA, axB)).length() < 0.25) {
            continue;
        }
        double d = (piece.boundary[i].pos - mirroredPos).length();
        if (d < bestDist) {
            bestDist = d;
            bestTwin = i;
        }
    }
    if (bestTwin < 0) return false;

    piece.boundary[bestTwin].pos = mirroredPos;
    piece.boundary[bestTwin].isCurve = piece.boundary[editIdx].isCurve;
    rebuildSeamOutline(piece);
    return true;
}

// ============================================================================
// Tier 2: M23 Notches/Buttons/Text Along Segment & Track Lines
// ============================================================================

std::vector<EntityId> addNotchesAlongSegment(Piece& piece, int segIdx, int count,
                                             NotchType type, double depthMm, double widthMm,
                                             double startMarginMm, double endMarginMm, uint64_t& nextId) {
    std::vector<EntityId> ids;
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 2 || count <= 0) return ids;
    segIdx = ((segIdx % n) + n) % n;
    const double segLen = segmentArcLength(piece, segIdx);
    if (segLen < 1e-3) return ids;

    const double t0 = clampDouble(std::max(0.0, startMarginMm) / segLen, 0.0, 0.49);
    const double t1 = clampDouble(1.0 - std::max(0.0, endMarginMm) / segLen, 0.51, 1.0);

    ids.reserve(count);
    for (int i = 0; i < count; ++i) {
        double t = (count == 1) ? (0.5 * (t0 + t1))
                                : (t0 + (t1 - t0) * (static_cast<double>(i) / static_cast<double>(count - 1)));
        ids.push_back(addNotch(piece, segIdx, t, type, depthMm, widthMm, nextId));
    }
    return ids;
}

std::vector<EntityId> addButtonsAlongSegment(Piece& piece, int segIdx, int count,
                                             double radiusMm, double insetMm,
                                             double startMarginMm, double endMarginMm, uint64_t& nextId) {
    std::vector<EntityId> ids;
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 2 || count <= 0) return ids;
    segIdx = ((segIdx % n) + n) % n;
    const double segLen = segmentArcLength(piece, segIdx);
    if (segLen < 1e-3) return ids;

    const double t0 = clampDouble(std::max(0.0, startMarginMm) / segLen, 0.0, 0.49);
    const double t1 = clampDouble(1.0 - std::max(0.0, endMarginMm) / segLen, 0.51, 1.0);

    ids.reserve(count);
    for (int i = 0; i < count; ++i) {
        double t = (count == 1) ? (0.5 * (t0 + t1))
                                : (t0 + (t1 - t0) * (static_cast<double>(i) / static_cast<double>(count - 1)));
        Notch probe;
        probe.segmentIndex = segIdx;
        probe.t = t;
        Vec2 inward;
        Vec2 anchor = notchAnchorLocal(piece, probe, &inward);
        Vec2 pos = anchor + inward * insetMm;
        ids.push_back(addDrillHole(piece, pos, std::max(0.5, radiusMm),
                                   "钮位 " + std::to_string(i + 1), nextId));
    }
    return ids;
}

EntityId addTextAlongSegment(Piece& piece, int segIdx, double t, const std::string& text,
                             double fontSizeMm, double offsetMm, uint64_t& nextId) {
    const int n = static_cast<int>(piece.boundary.size());
    if (n < 2 || text.empty()) return kInvalidId;
    segIdx = ((segIdx % n) + n) % n;
    Notch probe;
    probe.segmentIndex = segIdx;
    probe.t = clampDouble(t, 0.0, 1.0);
    Vec2 inward;
    Vec2 anchor = notchAnchorLocal(piece, probe, &inward);
    Vec2 tangent{inward.y, -inward.x};
    double angleDeg = normalizeAngleDeg(std::atan2(tangent.y, tangent.x) * 180.0 / kPi);
    return addTextAnnotation(piece, anchor + inward * offsetMm, text, fontSizeMm, angleDeg, nextId);
}

EntityId savePieceTrackLine(Piece& piece, const std::string& label, uint64_t& nextId) {
    TrackLineSnapshot snap;
    snap.id = nextId++;
    snap.label = label.empty() ? ("痕迹线 " + std::to_string(piece.trackLines.size() + 1)) : label;
    snap.localPolyline = tessellateBoundary(piece.boundary, true, 0.5);
    snap.closed = true;
    piece.trackLines.push_back(std::move(snap));
    return piece.trackLines.back().id;
}

void clearPieceTrackLines(Piece& piece) {
    piece.trackLines.clear();
}

// ============================================================================
// Tier 2: M26 Multi-Segment Continuous Walk (Walk Segments)
// ============================================================================

namespace {

struct ChainSamplePoint {
    EntityId pieceId = kInvalidId;
    Vec2 localPos;
    Vec2 localOutwardNormal;
    Vec2 worldPos;
    Vec2 worldOutwardNormal;
    double cumArc = 0.0;
};

struct ChainPolyline {
    std::vector<ChainSamplePoint> samples;
    double totalArc = 0.0;
};

ChainPolyline buildSegmentChainPolyline(const PatternDocument& doc,
                                        const std::vector<SegmentTarget>& chain,
                                        bool useSewLine) {
    ChainPolyline out;
    for (const auto& st : chain) {
        const Piece* p = doc.findPiece(st.pieceId);
        if (!p || p->boundary.size() < 2) continue;
        const size_t n = p->boundary.size();
        const size_t idx = static_cast<size_t>(((st.segIdx % static_cast<int>(n)) + static_cast<int>(n)) % static_cast<int>(n));

        double sArea = polygonSignedArea(rawBoundaryPoints(*p));
        double windSign = (sArea >= 0.0) ? 1.0 : -1.0;

        const auto& a = p->boundary[idx];
        const auto& b = p->boundary[(idx + 1) % n];
        std::vector<Vec2> sub;
        if (!a.isCurve && !b.isCurve) {
            sub = {a.pos, b.pos};
        } else {
            Vec2 c1, c2;
            computeSegmentBezier(p->boundary, idx, true, c1, c2);
            sub = sampleCubicBezier(a.pos, c1, c2, b.pos, 0.25);
        }

        // If cut-line is primary and caller requested sew line, shift inward by segment seam allowance
        const bool shiftToSew = useSewLine && p->isCutLinePrimary && p->seamVisible && a.seamAllowance > 1e-4;
        const bool shiftToCut = !useSewLine && !p->isCutLinePrimary && p->seamVisible && a.seamAllowance > 1e-4;

        std::vector<Vec2> subNormals(sub.size());
        for (size_t k = 0; k < sub.size(); ++k) {
            size_t k0 = (k + 1 < sub.size()) ? k : (k - 1);
            Vec2 dir = (sub[k0 + 1] - sub[k0]).normalized();
            Vec2 outN{dir.y * windSign, -dir.x * windSign};
            subNormals[k] = outN;
            if (shiftToSew) sub[k] -= outN * a.seamAllowance;
            else if (shiftToCut) sub[k] += outN * a.seamAllowance;
        }

        if (st.reverse) {
            std::reverse(sub.begin(), sub.end());
            std::reverse(subNormals.begin(), subNormals.end());
        }

        for (size_t k = 0; k < sub.size(); ++k) {
            Vec2 wPos = p->transform.apply(sub[k]);
            Vec2 wOut = p->transform.applyVector(subNormals[k]).normalized();
            if (!out.samples.empty() && k == 0 && out.samples.back().worldPos.nearlyEqual(wPos, 1e-3)) {
                continue;
            }
            double nextArc = out.totalArc;
            if (!out.samples.empty() && k > 0) {
                nextArc += (sub[k] - sub[k - 1]).length();
            } else if (!out.samples.empty() && k == 0) {
                // New segment in chain continues arc-length seamlessly (do not add gap between disconnected pieces)
                nextArc = out.totalArc;
            }
            out.samples.push_back({p->id, sub[k], subNormals[k], wPos, wOut, nextArc});
            out.totalArc = nextArc;
        }
    }
    return out;
}

ChainSamplePoint sampleChainAtArc(const ChainPolyline& chain, double arcMm) {
    if (chain.samples.empty()) return {};
    if (chain.samples.size() == 1 || chain.totalArc <= 1e-9) return chain.samples.front();
    const double s = clampDouble(arcMm, 0.0, chain.totalArc);

    size_t idx = 0;
    for (size_t i = 0; i + 1 < chain.samples.size(); ++i) {
        if (chain.samples[i + 1].cumArc >= s) {
            idx = i;
            break;
        }
        idx = i;
    }
    const auto& a = chain.samples[idx];
    const auto& b = chain.samples[std::min(idx + 1, chain.samples.size() - 1)];
    const double ds = b.cumArc - a.cumArc;
    const double f = (ds > 1e-9) ? clampDouble((s - a.cumArc) / ds, 0.0, 1.0) : 0.0;

    ChainSamplePoint r;
    r.pieceId = a.pieceId;
    r.localPos = a.localPos + (b.localPos - a.localPos) * f;
    r.localOutwardNormal = (a.localOutwardNormal * (1.0 - f) + b.localOutwardNormal * f).normalized();
    r.worldPos = a.worldPos + (b.worldPos - a.worldPos) * f;
    r.worldOutwardNormal = (a.worldOutwardNormal * (1.0 - f) + b.worldOutwardNormal * f).normalized();
    r.cumArc = s;
    return r;
}

} // namespace

MultiWalkResult computeMultiSegmentWalkPose(
    const PatternDocument& doc,
    const std::vector<SegmentTarget>& stationaryChain,
    const std::vector<SegmentTarget>& walkingChain,
    double walkedArcMm, bool clockwise,
    double ratioMoving, double ratioStationary,
    bool useSewLine) {

    MultiWalkResult res;
    auto sPoly = buildSegmentChainPolyline(doc, stationaryChain, useSewLine);
    auto wPoly = buildSegmentChainPolyline(doc, walkingChain, useSewLine);
    if (sPoly.samples.size() < 2 || wPoly.samples.size() < 2 ||
        sPoly.totalArc <= 1e-6 || wPoly.totalArc <= 1e-6) {
        return res;
    }

    res.stationaryTotalMm = sPoly.totalArc;
    res.walkingTotalMm = wPoly.totalArc;
    res.diffMm = res.walkingTotalMm - res.stationaryTotalMm;
    res.easePercent = (res.stationaryTotalMm > 1e-6) ? ((res.diffMm / res.stationaryTotalMm) * 100.0) : 0.0;

    const double sArc = clampDouble(walkedArcMm, 0.0, sPoly.totalArc);
    const double safeRatioS = (std::fabs(ratioStationary) < 1e-6) ? 1.0 : ratioStationary;
    const double wMoved = sArc * (ratioMoving / safeRatioS);
    const double wArc = clockwise
        ? clampDouble(wMoved, 0.0, wPoly.totalArc)
        : clampDouble(wPoly.totalArc - wMoved, 0.0, wPoly.totalArc);

    auto sSample = sampleChainAtArc(sPoly, sArc);
    auto wSample = sampleChainAtArc(wPoly, wArc);
    const Piece* activeWalkPiece = doc.findPiece(wSample.pieceId);
    if (!activeWalkPiece) return res;

    // Align walking piece's outward normal to strictly oppose stationary's outward normal (zero overlap)
    Transform2D wt;
    wt.mirrorX = activeWalkPiece->transform.mirrorX;
    wt.rotationRad = 0.0;
    wt.translation = {0.0, 0.0};

    Vec2 wOutBase = wt.applyVector(wSample.localOutwardNormal).normalized();
    Vec2 targetN = -sSample.worldOutwardNormal;
    double targetAng = std::atan2(targetN.y, targetN.x);
    double curAng = std::atan2(wOutBase.y, wOutBase.x);
    wt.rotationRad = targetAng - curAng;
    Vec2 wPosRot = wt.applyVector(wSample.localPos);
    wt.translation = sSample.worldPos - wPosRot;

    res.valid = true;
    res.walkedArcMm = sArc;
    res.activeWalkingPieceId = activeWalkPiece->id;
    res.activeWalkingTransform = wt;
    res.contactPointWorld = sSample.worldPos;

    res.stationaryChainWorld.reserve(sPoly.samples.size());
    for (const auto& sp : sPoly.samples) res.stationaryChainWorld.push_back(sp.worldPos);

    res.walkingChainWorld.reserve(wPoly.samples.size());
    for (const auto& wp : wPoly.samples) {
        if (wp.pieceId == activeWalkPiece->id) {
            res.walkingChainWorld.push_back(wt.apply(wp.localPos));
        } else {
            res.walkingChainWorld.push_back(wp.worldPos);
        }
    }

    return res;
}

} // namespace pds::geo
