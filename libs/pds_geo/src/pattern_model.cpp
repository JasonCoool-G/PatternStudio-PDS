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

namespace {

Vec2 catmullTangentUnit(const Vec2& prev, const Vec2& curr, const Vec2& next) {
    Vec2 span = next - prev;
    if (span.length() > 1e-6) {
        return span.normalized();
    }
    Vec2 fallback = next - curr;
    return fallback.length() > 1e-6 ? fallback.normalized() : Vec2{1.0, 0.0};
}

} // namespace

void computeSegmentBezier(const std::vector<ContourPoint>& pts, size_t segIdx, bool closed, Vec2& outC1, Vec2& outC2) {
    const size_t n = pts.size();
    if (n < 2) {
        outC1 = outC2 = (n == 1 ? pts[0].pos : Vec2{});
        return;
    }
    const size_t i = segIdx % n;
    const auto& a = pts[i];
    const auto& b = pts[(i + 1) % n];
    const double segLen = (b.pos - a.pos).length();
    if (segLen < 1e-6) {
        outC1 = a.pos;
        outC2 = b.pos;
        return;
    }
    const bool hasPrev = closed || (i > 0);
    const bool hasNext = closed || (i + 2 < n);
    const bool useA = a.isCurve && hasPrev;
    const bool useB = b.isCurve && hasNext;

    const double prevLen = hasPrev ? (a.pos - pts[(i + n - 1) % n].pos).length() : segLen;
    const double nextLen = hasNext ? (pts[(i + 2) % n].pos - b.pos).length() : segLen;
    const double hA = useA ? (std::min(segLen, prevLen) / 3.0) : (segLen / 3.0);
    const double hB = useB ? (std::min(segLen, nextLen) / 3.0) : (segLen / 3.0);

    if (useA && useB) {
        const Vec2 ta = catmullTangentUnit(pts[(i + n - 1) % n].pos, a.pos, b.pos);
        const Vec2 tb = catmullTangentUnit(a.pos, b.pos, pts[(i + 2) % n].pos);
        outC1 = a.pos + ta * hA;
        outC2 = b.pos - tb * hB;
    } else if (useA && !useB) {
        // Natural endpoint at non-curve corner b: B''(1) = 0 => c2 = (b + c1) / 2 (zero spurious inflection)
        const Vec2 ta = catmullTangentUnit(pts[(i + n - 1) % n].pos, a.pos, b.pos);
        outC1 = a.pos + ta * hA;
        outC2 = (b.pos + outC1) * 0.5;
    } else if (!useA && useB) {
        // Natural endpoint at non-curve corner a: B''(0) = 0 => c1 = (a + c2) / 2 (zero spurious inflection)
        const Vec2 tb = catmullTangentUnit(a.pos, b.pos, pts[(i + 2) % n].pos);
        outC2 = b.pos - tb * hB;
        outC1 = (a.pos + outC2) * 0.5;
    } else {
        outC1 = a.pos + (b.pos - a.pos) * (1.0 / 3.0);
        outC2 = b.pos - (b.pos - a.pos) * (1.0 / 3.0);
    }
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
        Vec2 c1, c2;
        computeSegmentBezier(pts, i, closed, c1, c2);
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
        if (!piece.visible || !piece.inWorkspace) continue;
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
    Vec2 c1, c2;
    computeSegmentBezier(piece.boundary, static_cast<size_t>(idx), true, c1, c2);
    auto sampled = sampleCubicBezier(a.pos, c1, c2, b.pos, 0.25);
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

std::vector<std::vector<Vec2>> notchLocalPolylines(const Piece& piece, const Notch& notch, bool projectToSeam) {
    Vec2 inward{0.0, 1.0};
    Vec2 a = notchAnchorLocal(piece, notch, &inward);
    if (projectToSeam) {
        a = projectNotchToSeam(piece, notch);
    }
    if (inward.lengthSq() < 1e-12) inward = {0.0, 1.0};
    inward = inward.normalized();
    Vec2 t{-inward.y, inward.x};

    const double d = std::max(1.0, notch.depthMm);
    const double w = std::max(1.0, notch.widthMm);
    const double hw = std::max(0.5, w * 0.5);

    switch (notch.type) {
        case NotchType::VNotch:
            return {{a - t * hw, a + inward * d, a + t * hw}};
        case NotchType::UNotch: {
            const double r = std::min(hw, d * 0.5);
            const Vec2 center = a + inward * (d - r);
            std::vector<Vec2> poly;
            poly.reserve(15);
            poly.push_back(a - t * hw);
            poly.push_back(center - t * r);
            constexpr int kArcSteps = 12;
            constexpr double kPi = 3.14159265358979323846;
            for (int i = 1; i < kArcSteps; ++i) {
                const double ang = kPi * (static_cast<double>(i) / static_cast<double>(kArcSteps));
                // Sweeps from -t (ang=0) through +inward (ang=pi/2) to +t (ang=pi)
                poly.push_back(center - t * (std::cos(ang) * r) + inward * (std::sin(ang) * r));
            }
            poly.push_back(center + t * r);
            poly.push_back(a + t * hw);
            return {std::move(poly)};
        }
        case NotchType::Castle:
            return {{a - t * hw, a - t * hw + inward * d, a + t * hw + inward * d, a + t * hw}};
        case NotchType::TNotch:
            return {
                {a, a + inward * d},
                {a + inward * d - t * hw, a + inward * d + t * hw}
            };
        case NotchType::LNotch:
            return {{a, a + inward * d, a + inward * d + t * w}};
        case NotchType::Slit:
        default:
            return {{a, a + inward * d}};
    }
}

void ensureValidIds(PatternDocument& doc) {
    uint64_t maxId = doc.nextId;
    auto fix = [&](EntityId& id) {
        if (id == kInvalidId) id = maxId++;
        else if (id >= maxId) maxId = id + 1;
    };
    auto fixPiece = [&](Piece& piece) {
        fix(piece.id);
        for (auto& cp : piece.boundary) fix(cp.id);
        for (auto& n : piece.notches) fix(n.id);
        for (auto& h : piece.drillHoles) fix(h.id);
        for (auto& in : piece.internals) {
            fix(in.id);
            for (auto& cp : in.points) fix(cp.id);
        }
        for (auto& tx : piece.texts) fix(tx.id);
        for (auto& d : piece.darts) fix(d.id);
        for (auto& pl : piece.pleats) fix(pl.id);
        for (auto& tr : piece.trackLines) fix(tr.id);
    };
    for (auto& piece : doc.pieces) fixPiece(piece);
    for (auto& piece : doc.libraryPieces) fixPiece(piece);
    for (auto& g : doc.guidelines) fix(g.id);
    for (auto& c : doc.equalConstraints) fix(c.id);
    for (auto& c : doc.pointConnections) fix(c.id);
    for (auto& bm : doc.savedPlacements) fix(bm.id);
    for (auto& cg : doc.compareGroups) fix(cg.id);
    for (auto& pm : doc.pomItems) fix(pm.id);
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
    Vec2 c1, c2;
    computeSegmentBezier(piece.boundary, static_cast<size_t>(idx), true, c1, c2);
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
