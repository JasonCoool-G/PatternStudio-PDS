#include "pds_geo/pattern_model.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"
#include <algorithm>
#include <cmath>

namespace pds::geo {

Piece* PatternDocument::findPiece(EntityId id) {
    for (auto& p : pieces) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

const Piece* PatternDocument::findPiece(EntityId id) const {
    for (const auto& p : pieces) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

int PatternDocument::findPieceIndex(EntityId id) const {
    for (size_t i = 0; i < pieces.size(); ++i) {
        if (pieces[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

std::vector<Vec2> rawBoundaryPoints(const Piece& piece) {
    std::vector<Vec2> pts;
    pts.reserve(piece.boundary.size());
    for (const auto& cp : piece.boundary) pts.push_back(cp.pos);
    return pts;
}

std::vector<Vec2> tessellateBoundary(const std::vector<ContourPoint>& pts, bool closed, double chordTolMm) {
    std::vector<Vec2> out;
    size_t n = pts.size();
    if (n == 0) return out;
    if (n == 1) { out.push_back(pts[0].pos); return out; }
    if (n == 2) {
        out.push_back(pts[0].pos);
        out.push_back(pts[1].pos);
        return out;
    }
    out.reserve(n * 3);
    size_t segCount = closed ? n : (n - 1);
    for (size_t i = 0; i < segCount; ++i) {
        const auto& a = pts[i];
        const auto& b = pts[(i + 1) % n];
        bool curvedSeg = a.isCurve || b.isCurve;
        if (!curvedSeg) {
            out.push_back(a.pos);
            continue;
        }
        // Smooth Catmull-Rom -> cubic Bezier with tension softened at corner endpoints
        Vec2 prev = a.pos;
        if (a.isCurve && (closed || i > 0)) {
            prev = pts[(i + n - 1) % n].pos;
        }
        Vec2 next = b.pos;
        if (b.isCurve && (closed || i + 2 < n)) {
            next = pts[(i + 2) % n].pos;
        }
        Vec2 c1 = a.isCurve ? (a.pos + (b.pos - prev) * (1.0 / 6.0)) : (a.pos + (b.pos - a.pos) * (1.0 / 3.0));
        Vec2 c2 = b.isCurve ? (b.pos - (next - a.pos) * (1.0 / 6.0)) : (b.pos - (b.pos - a.pos) * (1.0 / 3.0));
        // Clamp handles so extreme spikes never overshoot wildly
        double segLen = (b.pos - a.pos).length();
        double maxH = segLen * 0.45;
        if ((c1 - a.pos).length() > maxH && segLen > 1e-6) {
            c1 = a.pos + (c1 - a.pos).normalized() * maxH;
        }
        if ((c2 - b.pos).length() > maxH && segLen > 1e-6) {
            c2 = b.pos + (c2 - b.pos).normalized() * maxH;
        }
        auto sampled = sampleCubicBezier(a.pos, c1, c2, b.pos, chordTolMm);
        for (size_t k = 0; k + 1 < sampled.size(); ++k) {
            out.push_back(sampled[k]);
        }
    }
    if (!closed) {
        out.push_back(pts.back().pos);
    }
    return out;
}

std::vector<Vec2> pieceWorldSewPolygon(const Piece& piece, double chordTolMm) {
    std::vector<Vec2> local;
    if (piece.isCutLinePrimary && piece.seamVisible && piece.cachedSeamOutline.size() >= 3) {
        local = piece.cachedSeamOutline;
    } else {
        local = tessellateBoundary(piece.boundary, true, chordTolMm);
    }
    for (auto& p : local) p = piece.transform.apply(p);
    return local;
}

std::vector<Vec2> pieceWorldCutPolygon(const Piece& piece, double chordTolMm) {
    std::vector<Vec2> local;
    if (!piece.isCutLinePrimary && piece.seamVisible && piece.cachedSeamOutline.size() >= 3) {
        local = piece.cachedSeamOutline;
    } else {
        local = tessellateBoundary(piece.boundary, true, chordTolMm);
    }
    for (auto& p : local) p = piece.transform.apply(p);
    return local;
}

BBox pieceLocalBBox(const Piece& piece) {
    BBox b;
    for (const auto& cp : piece.boundary) b.expand(cp.pos);
    if (piece.seamVisible) {
        for (const auto& p : piece.cachedSeamOutline) b.expand(p);
    }
    for (const auto& h : piece.drillHoles) {
        b.expand(h.pos - Vec2{h.radiusMm, h.radiusMm});
        b.expand(h.pos + Vec2{h.radiusMm, h.radiusMm});
    }
    for (const auto& in : piece.internals) {
        for (const auto& cp : in.points) b.expand(cp.pos);
    }
    if (piece.grainline.visible) {
        b.expand(piece.grainline.start);
        b.expand(piece.grainline.end);
    }
    return b;
}

BBox pieceWorldBBox(const Piece& piece) {
    BBox b;
    for (const auto& cp : piece.boundary) b.expand(piece.transform.apply(cp.pos));
    if (piece.seamVisible) {
        for (const auto& p : piece.cachedSeamOutline) b.expand(piece.transform.apply(p));
    }
    for (const auto& h : piece.drillHoles) {
        Vec2 wp = piece.transform.apply(h.pos);
        b.expand(wp - Vec2{h.radiusMm, h.radiusMm});
        b.expand(wp + Vec2{h.radiusMm, h.radiusMm});
    }
    for (const auto& in : piece.internals) {
        for (const auto& cp : in.points) b.expand(piece.transform.apply(cp.pos));
    }
    return b;
}

BBox documentWorldBBox(const PatternDocument& doc) {
    BBox b;
    for (const auto& piece : doc.pieces) {
        if (!piece.visible) continue;
        b.expand(pieceWorldBBox(piece));
    }
    return b;
}

void ensureCCWWinding(Piece& piece) {
    auto pts = rawBoundaryPoints(piece);
    if (pts.size() < 3) return;
    if (polygonSignedArea(pts) < 0.0) {
        std::reverse(piece.boundary.begin(), piece.boundary.end());
        int n = static_cast<int>(piece.boundary.size());
        for (auto& notch : piece.notches) {
            notch.segmentIndex = (n - 1 - notch.segmentIndex + n) % n;
            notch.t = 1.0 - notch.t;
        }
    }
}

Vec2 notchAnchorLocal(const Piece& piece, const Notch& notch, Vec2* outInwardNormal) {
    size_t n = piece.boundary.size();
    if (n < 2) return {};
    int idx = ((notch.segmentIndex % static_cast<int>(n)) + static_cast<int>(n)) % static_cast<int>(n);
    const auto& a = piece.boundary[idx];
    const auto& b = piece.boundary[(idx + 1) % n];
    double t = clampDouble(notch.t, 0.0, 1.0);
    double sArea = polygonSignedArea(rawBoundaryPoints(piece));
    double windSign = (sArea >= 0.0) ? 1.0 : -1.0;

    if (!a.isCurve && !b.isCurve) {
        Vec2 pos = a.pos + (b.pos - a.pos) * t;
        if (outInwardNormal) {
            Vec2 dir = (b.pos - a.pos).normalized();
            *outInwardNormal = Vec2{-dir.y * windSign, dir.x * windSign};
        }
        return pos;
    }

    // Arc-length parameterized cubic Bézier matching tessellateBoundary & buildContourTable
    Vec2 prev = a.isCurve ? piece.boundary[(idx + n - 1) % n].pos : a.pos;
    Vec2 next = b.isCurve ? piece.boundary[(idx + 2) % n].pos : b.pos;
    Vec2 c1 = a.isCurve ? (a.pos + (b.pos - prev) * (1.0 / 6.0)) : (a.pos + (b.pos - a.pos) * (1.0 / 3.0));
    Vec2 c2 = b.isCurve ? (b.pos - (next - a.pos) * (1.0 / 6.0)) : (b.pos - (b.pos - a.pos) * (1.0 / 3.0));
    double segLenChord = (b.pos - a.pos).length();
    double maxH = segLenChord * 0.45;
    if ((c1 - a.pos).length() > maxH && segLenChord > 1e-6) c1 = a.pos + (c1 - a.pos).normalized() * maxH;
    if ((c2 - b.pos).length() > maxH && segLenChord > 1e-6) c2 = b.pos + (c2 - b.pos).normalized() * maxH;

    auto sampled = sampleCubicBezier(a.pos, c1, c2, b.pos, 0.5);
    if (sampled.size() < 2) {
        Vec2 pos = a.pos + (b.pos - a.pos) * t;
        if (outInwardNormal) {
            Vec2 dir = (b.pos - a.pos).normalized();
            *outInwardNormal = Vec2{-dir.y * windSign, dir.x * windSign};
        }
        return pos;
    }

    std::vector<double> cum(sampled.size(), 0.0);
    for (size_t k = 0; k + 1 < sampled.size(); ++k) {
        cum[k + 1] = cum[k] + (sampled[k + 1] - sampled[k]).length();
    }
    double total = cum.back();
    if (total <= 1e-9) return sampled.front();

    double targetS = t * total;
    auto it = std::upper_bound(cum.begin(), cum.end(), targetS);
    size_t k = (it == cum.begin()) ? 0 : static_cast<size_t>((it - cum.begin()) - 1);
    if (k + 1 >= sampled.size()) k = sampled.size() - 2;
    double ds = cum[k + 1] - cum[k];
    double f = (ds > 1e-9) ? clampDouble((targetS - cum[k]) / ds, 0.0, 1.0) : 0.0;
    Vec2 pos = sampled[k] + (sampled[k + 1] - sampled[k]) * f;
    if (outInwardNormal) {
        Vec2 dir = (sampled[k + 1] - sampled[k]).normalized();
        *outInwardNormal = Vec2{-dir.y * windSign, dir.x * windSign};
    }
    return pos;
}

void ensureValidIds(PatternDocument& doc) {
    uint64_t maxId = doc.nextId;
    auto fix = [&](EntityId& id) {
        if (id == kInvalidId) id = maxId++;
        else if (id >= maxId) maxId = id + 1;
    };
    for (auto& piece : doc.pieces) {
        fix(piece.id);
        for (auto& cp : piece.boundary) fix(cp.id);
        for (auto& n : piece.notches) fix(n.id);
        for (auto& h : piece.drillHoles) fix(h.id);
        for (auto& in : piece.internals) {
            fix(in.id);
            for (auto& cp : in.points) fix(cp.id);
        }
        for (auto& tx : piece.texts) fix(tx.id);
    }
    for (auto& g : doc.guidelines) fix(g.id);
    doc.nextId = maxId;
}

double segmentArcLength(const Piece& piece, int segIdx) {
    size_t n = piece.boundary.size();
    if (n < 2) return 0.0;
    int idx = ((segIdx % static_cast<int>(n)) + static_cast<int>(n)) % static_cast<int>(n);
    const auto& a = piece.boundary[idx];
    const auto& b = piece.boundary[(idx + 1) % n];
    if (!a.isCurve && !b.isCurve) {
        return (b.pos - a.pos).length();
    }
    Vec2 prev = a.isCurve ? piece.boundary[(idx + n - 1) % n].pos : a.pos;
    Vec2 next = b.isCurve ? piece.boundary[(idx + 2) % n].pos : b.pos;
    Vec2 c1 = a.isCurve ? (a.pos + (b.pos - prev) * (1.0 / 6.0)) : (a.pos + (b.pos - a.pos) * (1.0 / 3.0));
    Vec2 c2 = b.isCurve ? (b.pos - (next - a.pos) * (1.0 / 6.0)) : (b.pos - (b.pos - a.pos) * (1.0 / 3.0));
    double segLen = (b.pos - a.pos).length();
    double maxH = segLen * 0.45;
    if ((c1 - a.pos).length() > maxH && segLen > 1e-6) c1 = a.pos + (c1 - a.pos).normalized() * maxH;
    if ((c2 - b.pos).length() > maxH && segLen > 1e-6) c2 = b.pos + (c2 - b.pos).normalized() * maxH;
    auto sampled = sampleCubicBezier(a.pos, c1, c2, b.pos, 0.25);
    return polygonPerimeter(sampled, false);
}

double pieceTotalPerimeter(const Piece& piece) {
    double sum = 0.0;
    for (size_t i = 0; i < piece.boundary.size(); ++i) {
        sum += segmentArcLength(piece, static_cast<int>(i));
    }
    return sum;
}

double pieceNetAreaMm2(const Piece& piece) {
    return polygonArea(tessellateBoundary(piece.boundary, true, 0.5));
}

Piece makeRectanglePiece(uint64_t& nextId, const std::string& name, double widthMm, double heightMm, const std::string& fabric, double seamMm) {
    Piece p;
    p.id = nextId++;
    p.name = name;
    p.fabricType = fabric;
    p.boundary = {
        {nextId++, {0.0, 0.0}, false, false, seamMm, CornerType::Miter},
        {nextId++, {widthMm, 0.0}, false, false, seamMm, CornerType::Miter},
        {nextId++, {widthMm, heightMm}, false, false, seamMm, CornerType::Miter},
        {nextId++, {0.0, heightMm}, false, false, seamMm, CornerType::Miter}
    };
    p.grainline.start = {widthMm * 0.5, heightMm * 0.2};
    p.grainline.end = {widthMm * 0.5, heightMm * 0.8};
    p.grainline.constraint = GrainConstraint::Allow0And180;
    rebuildSeamOutline(p);
    return p;
}

Piece makeCirclePiece(uint64_t& nextId, const std::string& name, double radiusMm, const std::string& fabric, double seamMm, int segments) {
    Piece p;
    p.id = nextId++;
    p.name = name;
    p.fabricType = fabric;
    const double r = std::max(5.0, radiusMm);
    const int n = std::max(12, segments);
    p.boundary.reserve(n);
    for (int i = 0; i < n; ++i) {
        double ang = (2.0 * kPi * i) / static_cast<double>(n);
        p.boundary.push_back({nextId++, {r * (1.0 + std::cos(ang)), r * (1.0 + std::sin(ang))}, true, false, seamMm, CornerType::Miter});
    }
    p.grainline.start = {r, r * 0.4};
    p.grainline.end = {r, r * 1.6};
    p.grainline.constraint = GrainConstraint::Allow90;
    ensureCCWWinding(p);
    rebuildSeamOutline(p);
    return p;
}

} // namespace pds::geo
