#include "pds_io/dxf_importer.hpp"
#include "io_util.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace pds::io {

namespace {

using namespace pds::geo;

constexpr size_t kMaxDxfPairs = 500000;
constexpr size_t kMaxEntities = 200000;
constexpr size_t kMaxVerticesPerEntity = 50000;
constexpr double kMaxCoordAbs = 1e7;

struct GroupPair {
    int code = -1;
    std::string value;
};

struct RawVertex {
    Vec2 pos;
    double bulge = 0.0;
    int flags = 0;
    bool valid = true;
};

enum class RawEntityKind {
    Polyline,
    Line,
    Arc,
    Circle,
    Spline,
    Point,
    Text,
    Insert
};

struct RawEntity {
    RawEntityKind kind = RawEntityKind::Line;
    std::string layer = "0";
    std::vector<RawVertex> vertices;
    bool closed = false;
    Vec2 p1;
    Vec2 p2;
    double radius = 0.0;
    double startAngleDeg = 0.0;
    double endAngleDeg = 360.0;
    double scaleX = 1.0;
    double scaleY = 1.0;
    double rotationDeg = 0.0;
    double textHeight = 10.0;
    std::string text; // also used for block name on INSERT
    int splineDegree = 3;
    bool valid = true;
};

struct RawBlock {
    std::string name;
    Vec2 basePoint;
    std::vector<RawEntity> entities;
};

struct ParsedPieceData {
    std::vector<RawEntity> entities;
};

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    lines.reserve(std::min<size_t>(kMaxDxfPairs * 2, text.size() / 6 + 16));
    size_t pos = 0;
    const size_t n = text.size();
    while (pos < n && lines.size() < kMaxDxfPairs * 2) {
        size_t eol = pos;
        while (eol < n && text[eol] != '\n' && text[eol] != '\r') {
            ++eol;
        }
        lines.push_back(text.substr(pos, eol - pos));
        pos = eol;
        if (pos < n && text[pos] == '\r') {
            ++pos;
            if (pos < n && text[pos] == '\n') ++pos;
        } else if (pos < n && text[pos] == '\n') {
            ++pos;
        }
    }
    return lines;
}

bool isBinaryLike(const std::string& raw) {
    if (raw.empty()) return true;
    const size_t checkLen = std::min<size_t>(raw.size(), 4096);
    size_t nulCount = 0;
    for (size_t i = 0; i < checkLen; ++i) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == 0) ++nulCount;
    }
    if (nulCount > 0) return true;
    if (raw.size() >= 22 && raw.compare(0, 18, "AutoCAD Binary DXF") == 0) return true;
    return false;
}

std::string normalizeLayer(const std::string& raw) {
    return detail::toUpperAscii(detail::trim(raw));
}

bool isAamaLayerName(const std::string& layer) {
    return layer == "1" || layer == "4" || layer == "7" || layer == "8" ||
           layer == "11" || layer == "14" || layer == "15" || layer == "19";
}

std::string layerRole(const std::string& rawLayer) {
    const std::string l = normalizeLayer(rawLayer);
    if (l == "1" || l == "SEW" || l == "SEWLINE" || l == "BOUNDARY" || l == "OUTLINE") return "SEW";
    if (l == "14" || l == "CUT" || l == "CUTLINE" || l == "SEAM") return "CUT";
    if (l == "4" || l == "NOTCH" || l == "NOTCHES") return "NOTCH";
    if (l == "7" || l == "GRAIN" || l == "GRAINLINE") return "GRAIN";
    if (l == "8" || l == "INTERNAL" || l == "INT" || l == "DART" || l == "CUTOUT") return "INTERNAL";
    if (l == "11" || l == "DRILL" || l == "DRILLHOLE" || l == "HOLE") return "DRILL";
    if (l == "15" || l == "19" || l == "TEXT" || l == "LABEL" || l == "ANNOTATION") return "TEXT";
    return "GENERIC";
}

std::vector<Vec2> sampleSplineOpen(const std::vector<Vec2>& ctrl, int degree) {
    if (ctrl.size() < 2) return {};
    if (ctrl.size() == 2) return ctrl;
    int p = std::clamp(degree, 1, static_cast<int>(ctrl.size()) - 1);
    const int n = static_cast<int>(ctrl.size()) - 1;
    // Uniform clamped knot vector
    const int m = n + p + 1;
    std::vector<double> knots(static_cast<size_t>(m + 1), 0.0);
    for (int i = 0; i <= m; ++i) {
        if (i <= p) knots[static_cast<size_t>(i)] = 0.0;
        else if (i >= m - p) knots[static_cast<size_t>(i)] = 1.0;
        else knots[static_cast<size_t>(i)] = static_cast<double>(i - p) / static_cast<double>(m - 2 * p);
    }

    auto deBoor = [&](double u) -> Vec2 {
        int k = p;
        for (int i = p; i < m - p; ++i) {
            if (u >= knots[static_cast<size_t>(i)] && u <= knots[static_cast<size_t>(i + 1)]) {
                k = i;
                break;
            }
        }
        std::vector<Vec2> d(static_cast<size_t>(p + 1));
        for (int j = 0; j <= p; ++j) {
            int idx = std::clamp(k - p + j, 0, n);
            d[static_cast<size_t>(j)] = ctrl[static_cast<size_t>(idx)];
        }
        for (int r = 1; r <= p; ++r) {
            for (int j = p; j >= r; --j) {
                double k1 = knots[static_cast<size_t>(j + k - p)];
                double k2 = knots[static_cast<size_t>(j + 1 + k - r)];
                double denom = k2 - k1;
                double alpha = (std::fabs(denom) > 1e-12) ? (u - k1) / denom : 0.0;
                d[static_cast<size_t>(j)] = d[static_cast<size_t>(j - 1)] * (1.0 - alpha) + d[static_cast<size_t>(j)] * alpha;
            }
        }
        return d[static_cast<size_t>(p)];
    };

    const int steps = std::clamp(static_cast<int>(ctrl.size()) * 8, 12, 200);
    std::vector<Vec2> out;
    out.reserve(static_cast<size_t>(steps + 1));
    for (int s = 0; s <= steps; ++s) {
        double u = static_cast<double>(s) / static_cast<double>(steps);
        Vec2 pt = deBoor(u);
        if (pt.isFinite() && std::fabs(pt.x) <= kMaxCoordAbs && std::fabs(pt.y) <= kMaxCoordAbs) {
            out.push_back(pt);
        }
    }
    return out;
}

std::vector<Vec2> sampleArcPoints(Vec2 center, double radius, double startDeg, double endDeg) {
    if (!center.isFinite() || !std::isfinite(radius) || radius <= 1e-6 || radius > kMaxCoordAbs) return {};
    if (!std::isfinite(startDeg) || !std::isfinite(endDeg)) return {};
    double sweep = endDeg - startDeg;
    while (sweep <= 0.0) sweep += 360.0;
    while (sweep > 360.0) sweep -= 360.0;
    const int steps = std::clamp(static_cast<int>(std::ceil(sweep / 10.0)), 4, 72);
    std::vector<Vec2> out;
    out.reserve(static_cast<size_t>(steps + 1));
    for (int i = 0; i <= steps; ++i) {
        double ang = (startDeg + sweep * static_cast<double>(i) / static_cast<double>(steps)) * kPi / 180.0;
        Vec2 p{center.x + std::cos(ang) * radius, center.y + std::sin(ang) * radius};
        if (p.isFinite()) out.push_back(p);
    }
    return out;
}

std::vector<Vec2> sampleCirclePoints(Vec2 center, double radius, int segments = 32) {
    if (!center.isFinite() || !std::isfinite(radius) || radius <= 1e-6 || radius > kMaxCoordAbs) return {};
    segments = std::clamp(segments, 8, 64);
    std::vector<Vec2> out;
    out.reserve(static_cast<size_t>(segments));
    for (int i = 0; i < segments; ++i) {
        double ang = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(segments);
        Vec2 p{center.x + std::cos(ang) * radius, center.y + std::sin(ang) * radius};
        if (p.isFinite()) out.push_back(p);
    }
    return out;
}

std::vector<ContourPoint> verticesToContourPoints(const std::vector<RawVertex>& verts,
                                                    bool closed,
                                                    double scale,
                                                    uint64_t& nextId) {
    std::vector<ContourPoint> out;
    if (verts.empty()) return out;
    const size_t n = verts.size();
    bool hasBulge = false;
    for (const auto& v : verts) {
        if (std::fabs(v.bulge) > 1e-6 && std::isfinite(v.bulge)) {
            hasBulge = true;
            break;
        }
    }

    auto appendUnique = [&](Vec2 pos, bool isCurve, bool isGradeMark) {
        if (!pos.isFinite() || std::fabs(pos.x) > kMaxCoordAbs || std::fabs(pos.y) > kMaxCoordAbs) return;
        if (!out.empty() && out.back().pos.nearlyEqual(pos, 1e-4)) return;
        ContourPoint cp;
        cp.id = nextId++;
        cp.pos = pos;
        cp.isCurve = isCurve;
        cp.isGradeMark = isGradeMark;
        cp.seamAllowance = 0.0;
        out.push_back(cp);
    };

    if (!hasBulge) {
        for (const auto& v : verts) {
            bool isCurve = (v.flags & 1) != 0 || (v.flags & 4) != 0 || (v.flags & 8) != 0 || (v.flags & 16) != 0;
            bool isGrade = (v.flags & 2) != 0;
            appendUnique(v.pos * scale, isCurve, isGrade);
        }
    } else {
        const size_t segCount = closed ? n : (n > 0 ? n - 1 : 0);
        for (size_t i = 0; i < segCount; ++i) {
            const RawVertex& a = verts[i];
            const RawVertex& b = verts[(i + 1) % n];
            bool isCurve = (a.flags & 1) != 0 || (std::fabs(a.bulge) > 1e-6);
            bool isGrade = (a.flags & 2) != 0;
            appendUnique(a.pos * scale, isCurve, isGrade);
            if (std::fabs(a.bulge) > 1e-6 && std::isfinite(a.bulge)) {
                auto arc = sampleArcByBulge(a.pos * scale, b.pos * scale, a.bulge, 0.15);
                for (size_t k = 1; k + 1 < arc.size(); ++k) {
                    appendUnique(arc[k], true, false);
                }
            }
        }
        if (!closed && n > 0) {
            const RawVertex& last = verts.back();
            appendUnique(last.pos * scale, (last.flags & 1) != 0, (last.flags & 2) != 0);
        }
    }

    if (closed && out.size() >= 2 && out.back().pos.nearlyEqual(out.front().pos, 1e-4)) {
        out.pop_back();
    }
    return out;
}

std::vector<Vec2> entityToOpenPolyline(const RawEntity& e, double scale) {
    std::vector<Vec2> pts;
    switch (e.kind) {
        case RawEntityKind::Line: {
            Vec2 a = e.p1 * scale;
            Vec2 b = e.p2 * scale;
            if (a.isFinite() && b.isFinite() && (b - a).length() > 1e-4) {
                pts = {a, b};
            }
            break;
        }
        case RawEntityKind::Arc: {
            auto sampled = sampleArcPoints(e.p1 * scale, e.radius * scale, e.startAngleDeg, e.endAngleDeg);
            if (sampled.size() >= 2) pts = std::move(sampled);
            break;
        }
        case RawEntityKind::Spline: {
            std::vector<Vec2> ctrl;
            ctrl.reserve(e.vertices.size());
            for (const auto& v : e.vertices) {
                Vec2 p = v.pos * scale;
                if (p.isFinite() && std::fabs(p.x) <= kMaxCoordAbs && std::fabs(p.y) <= kMaxCoordAbs) {
                    ctrl.push_back(p);
                }
            }
            auto sampled = sampleSplineOpen(ctrl, e.splineDegree);
            if (sampled.size() >= 2) pts = std::move(sampled);
            break;
        }
        case RawEntityKind::Polyline: {
            if (!e.closed && e.vertices.size() >= 2) {
                uint64_t tmpId = 1;
                auto cps = verticesToContourPoints(e.vertices, false, scale, tmpId);
                pts.reserve(cps.size());
                for (const auto& cp : cps) pts.push_back(cp.pos);
            }
            break;
        }
        default:
            break;
    }
    return pts;
}

struct StitchedResult {
    std::vector<std::vector<Vec2>> closedLoops;
    std::vector<std::vector<Vec2>> openChains;
};

StitchedResult stitchOpenChains(std::vector<std::vector<Vec2>> chains, double tolMm = 0.5) {
    StitchedResult res;
    std::vector<bool> used(chains.size(), false);

    // First separate already closed chains
    for (size_t i = 0; i < chains.size(); ++i) {
        auto& c = chains[i];
        if (c.size() >= 3 && c.front().nearlyEqual(c.back(), tolMm)) {
            c.pop_back();
            if (c.size() >= 3) {
                res.closedLoops.push_back(std::move(c));
            }
            used[i] = true;
        }
    }

    for (size_t i = 0; i < chains.size(); ++i) {
        if (used[i] || chains[i].size() < 2) continue;
        used[i] = true;
        std::vector<Vec2> cur = std::move(chains[i]);

        bool extended = true;
        while (extended) {
            extended = false;
            // Check if current chain closed itself
            if (cur.size() >= 3 && cur.front().nearlyEqual(cur.back(), tolMm)) {
                cur.pop_back();
                res.closedLoops.push_back(std::move(cur));
                cur.clear();
                break;
            }
            double bestDist = tolMm;
            int bestIdx = -1;
            int bestMode = 0; // 0: append normal, 1: append reversed, 2: prepend normal, 3: prepend reversed
            for (size_t j = 0; j < chains.size(); ++j) {
                if (used[j] || chains[j].size() < 2) continue;
                const Vec2& s = chains[j].front();
                const Vec2& e = chains[j].back();
                double d0 = (cur.back() - s).length();
                double d1 = (cur.back() - e).length();
                double d2 = (cur.front() - e).length();
                double d3 = (cur.front() - s).length();
                if (d0 <= bestDist) { bestDist = d0; bestIdx = static_cast<int>(j); bestMode = 0; }
                if (d1 <= bestDist) { bestDist = d1; bestIdx = static_cast<int>(j); bestMode = 1; }
                if (d2 <= bestDist) { bestDist = d2; bestIdx = static_cast<int>(j); bestMode = 2; }
                if (d3 <= bestDist) { bestDist = d3; bestIdx = static_cast<int>(j); bestMode = 3; }
            }
            if (bestIdx >= 0) {
                used[static_cast<size_t>(bestIdx)] = true;
                auto& seg = chains[static_cast<size_t>(bestIdx)];
                if (bestMode == 0) {
                    cur.insert(cur.end(), seg.begin() + 1, seg.end());
                } else if (bestMode == 1) {
                    std::reverse(seg.begin(), seg.end());
                    cur.insert(cur.end(), seg.begin() + 1, seg.end());
                } else if (bestMode == 2) {
                    std::vector<Vec2> merged;
                    merged.reserve(seg.size() + cur.size());
                    merged.insert(merged.end(), seg.begin(), seg.end() - 1);
                    merged.insert(merged.end(), cur.begin(), cur.end());
                    cur = std::move(merged);
                } else {
                    std::reverse(seg.begin(), seg.end());
                    std::vector<Vec2> merged;
                    merged.reserve(seg.size() + cur.size());
                    merged.insert(merged.end(), seg.begin(), seg.end() - 1);
                    merged.insert(merged.end(), cur.begin(), cur.end());
                    cur = std::move(merged);
                }
                extended = true;
            }
        }

        if (!cur.empty()) {
            if (cur.size() >= 3 && cur.front().nearlyEqual(cur.back(), tolMm)) {
                cur.pop_back();
                res.closedLoops.push_back(std::move(cur));
            } else if (cur.size() >= 2) {
                res.openChains.push_back(std::move(cur));
            }
        }
    }

    return res;
}

RawEntity transformEntity(const RawEntity& src, Vec2 basePt, Vec2 insertPt,
                          double scaleX, double scaleY, double rotDeg) {
    RawEntity e = src;
    const double rad = rotDeg * kPi / 180.0;
    const double ca = std::cos(rad);
    const double sa = std::sin(rad);
    auto tf = [&](Vec2 p) -> Vec2 {
        Vec2 q{(p.x - basePt.x) * scaleX, (p.y - basePt.y) * scaleY};
        return Vec2{q.x * ca - q.y * sa + insertPt.x, q.x * sa + q.y * ca + insertPt.y};
    };
    for (auto& v : e.vertices) {
        v.pos = tf(v.pos);
    }
    e.p1 = tf(e.p1);
    e.p2 = tf(e.p2);
    if (e.kind == RawEntityKind::Arc || e.kind == RawEntityKind::Circle) {
        e.radius *= std::max(std::fabs(scaleX), std::fabs(scaleY));
        e.startAngleDeg += rotDeg;
        e.endAngleDeg += rotDeg;
    }
    if (e.kind == RawEntityKind::Text) {
        e.rotationDeg += rotDeg;
    }
    return e;
}

void parseMetadataText(Piece& piece, const std::string& rawText, Vec2 pos, double height, double angleDeg, uint64_t& nextId) {
    const std::string t = detail::trim(rawText);
    if (t.empty()) return;

    auto extractAfter = [&](const std::vector<std::string>& prefixes, std::string& out) -> bool {
        const std::string upper = detail::toUpperAscii(t);
        for (const auto& pref : prefixes) {
            const std::string upPref = detail::toUpperAscii(pref);
            if (upper.rfind(upPref, 0) == 0) {
                out = detail::trim(t.substr(pref.size()));
                return !out.empty();
            }
        }
        return false;
    };

    std::string val;
    if (extractAfter({"Piece Name:", "PIECE NAME:", "Name:", "NAME:", "裁片:", "裁片名称:", "片名:"}, val)) {
        piece.name = val;
        return;
    }
    if (extractAfter({"Material:", "MATERIAL:", "Fabric:", "FABRIC:", "面料:", "材质:"}, val)) {
        piece.fabricType = val;
        return;
    }
    if (extractAfter({"Quantity:", "QUANTITY:", "Qty:", "QTY:", "数量:"}, val)) {
        int q = 0;
        if (detail::parseIntStrict(val, q) && q >= 1 && q <= 100) {
            piece.quantityPerSet = q;
        }
        return;
    }
    if (extractAfter({"Code:", "CODE:", "编号:", "代号:"}, val)) {
        piece.code = val;
        return;
    }
    if (extractAfter({"MirrorPair:", "MIRRORPAIR:", "Pair:"}, val)) {
        if (val == "1" || detail::toUpperAscii(val) == "TRUE" || detail::toUpperAscii(val) == "YES") {
            piece.isPairMirrored = true;
        }
        return;
    }

    TextAnnotation ann;
    ann.id = nextId++;
    ann.pos = pos;
    ann.text = t;
    ann.fontSizeMm = std::max(2.0, std::min(100.0, height));
    ann.angleDeg = angleDeg;
    piece.texts.push_back(std::move(ann));
}

void attachNotchToPiece(Piece& piece, Vec2 worldPos, double depthMm, uint64_t& nextId) {
    if (piece.boundary.size() < 3) return;
    int bestSeg = 0;
    double bestT = 0.5;
    double bestDist = std::numeric_limits<double>::infinity();
    const size_t n = piece.boundary.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = piece.boundary[i].pos;
        const Vec2& b = piece.boundary[(i + 1) % n].pos;
        SegmentHit h = pointToSegment(worldPos, a, b);
        if (h.dist < bestDist) {
            bestDist = h.dist;
            bestSeg = static_cast<int>(i);
            bestT = h.t;
        }
    }
    Notch notch;
    notch.id = nextId++;
    notch.segmentIndex = bestSeg;
    notch.t = clampDouble(bestT, 0.0, 1.0);
    notch.type = NotchType::Slit;
    notch.depthMm = std::clamp(depthMm, 2.0, 12.0);
    notch.widthMm = 3.0;
    piece.notches.push_back(notch);
}

void inferSeamAllowancesFromCutOutline(Piece& piece) {
    if (!piece.seamVisible || piece.cachedSeamOutline.size() < 3 || piece.boundary.size() < 3) {
        return;
    }
    const auto& cut = piece.cachedSeamOutline;
    const size_t cn = cut.size();
    const size_t bn = piece.boundary.size();

    for (size_t i = 0; i < bn; ++i) {
        const Vec2& a = piece.boundary[i].pos;
        const Vec2& b = piece.boundary[(i + 1) % bn].pos;
        if ((b - a).length() < 1e-3) {
            piece.boundary[i].seamAllowance = 0.0;
            continue;
        }

        // Sample true curve/line midpoint & outward normal so curved segments match rebuildSeamOutline()
        Notch probe;
        probe.segmentIndex = static_cast<int>(i);
        probe.t = 0.5;
        Vec2 inward{0.0, 0.0};
        Vec2 mid = notchAnchorLocal(piece, probe, &inward);
        Vec2 outward = -inward;
        if (outward.lengthSq() < 1e-6) {
            Vec2 d = b - a;
            outward = Vec2{d.y, -d.x}.normalized(); // CCW outward normal
        }

        double minDist = std::numeric_limits<double>::infinity();
        double rayDist = std::numeric_limits<double>::infinity();
        const Vec2 rayEnd = mid + outward;
        for (size_t k = 0; k < cn; ++k) {
            const Vec2& c0 = cut[k];
            const Vec2& c1 = cut[(k + 1) % cn];
            SegmentHit sh = pointToSegment(mid, c0, c1);
            if (sh.dist < minDist) {
                minDist = sh.dist;
            }
            LineIntersect li = intersectInfiniteLines(mid, rayEnd, c0, c1);
            if (li.hit && !li.parallel && li.tA > 1e-4 && li.tB >= -1e-4 && li.tB <= 1.0 + 1e-4) {
                if (li.tA < rayDist) {
                    rayDist = li.tA;
                }
            }
        }

        double sa = 0.0;
        if (std::isfinite(minDist)) {
            sa = minDist;
            if (std::isfinite(rayDist) && rayDist <= 80.0 && rayDist <= minDist * 1.35 + 0.5) {
                sa = rayDist;
            }
        }
        sa = clampDouble(sa, 0.0, 80.0);
        if (sa < 0.5) sa = 0.0;
        piece.boundary[i].seamAllowance = std::round(sa * 100.0) / 100.0;
    }
}

void attachEntitiesToPiece(Piece& piece,
                           const std::vector<RawEntity>& entities,
                           double scale,
                           bool autoStitch,
                           uint64_t& nextId) {
    std::vector<std::vector<Vec2>> looseInternals;

    for (const auto& e : entities) {
        const std::string role = layerRole(e.layer);
        if (role == "NOTCH") {
            if (e.kind == RawEntityKind::Line) {
                Vec2 a = e.p1 * scale;
                Vec2 b = e.p2 * scale;
                double d = (b - a).length();
                attachNotchToPiece(piece, a, d > 0.5 ? d : 4.0, nextId);
            } else if (e.kind == RawEntityKind::Point) {
                attachNotchToPiece(piece, e.p1 * scale, 4.0, nextId);
            }
        } else if (role == "GRAIN") {
            if (e.kind == RawEntityKind::Line) {
                Vec2 a = e.p1 * scale;
                Vec2 b = e.p2 * scale;
                if (a.isFinite() && b.isFinite() && (b - a).length() > 1e-2) {
                    piece.grainline.start = a;
                    piece.grainline.end = b;
                    piece.grainline.visible = true;
                }
            }
        } else if (role == "DRILL") {
            if (e.kind == RawEntityKind::Circle) {
                Vec2 c = e.p1 * scale;
                if (c.isFinite()) {
                    DrillHole h;
                    h.id = nextId++;
                    h.pos = c;
                    h.radiusMm = std::clamp(e.radius * scale, 0.5, 50.0);
                    piece.drillHoles.push_back(std::move(h));
                }
            } else if (e.kind == RawEntityKind::Point) {
                Vec2 c = e.p1 * scale;
                if (c.isFinite()) {
                    DrillHole h;
                    h.id = nextId++;
                    h.pos = c;
                    h.radiusMm = 1.5;
                    piece.drillHoles.push_back(std::move(h));
                }
            }
        } else if (role == "TEXT") {
            if (e.kind == RawEntityKind::Text) {
                parseMetadataText(piece, e.text, e.p1 * scale, e.textHeight * scale, e.rotationDeg, nextId);
            }
        } else if (role == "INTERNAL") {
            if (e.kind == RawEntityKind::Polyline && e.vertices.size() >= 2) {
                InternalShape s;
                s.id = nextId++;
                s.closed = e.closed;
                s.kind = InternalKind::InternalLine;
                s.points = verticesToContourPoints(e.vertices, e.closed, scale, nextId);
                if (s.points.size() >= 2) piece.internals.push_back(std::move(s));
            } else if (e.kind == RawEntityKind::Circle) {
                auto circle = sampleCirclePoints(e.p1 * scale, e.radius * scale, 24);
                if (circle.size() >= 3) {
                    InternalShape s;
                    s.id = nextId++;
                    s.closed = true;
                    s.kind = InternalKind::Cutout;
                    for (const auto& pt : circle) {
                        ContourPoint cp;
                        cp.id = nextId++;
                        cp.pos = pt;
                        cp.isCurve = true;
                        cp.seamAllowance = 0.0;
                        s.points.push_back(cp);
                    }
                    piece.internals.push_back(std::move(s));
                }
            } else {
                auto chain = entityToOpenPolyline(e, scale);
                if (chain.size() >= 2) {
                    if (autoStitch) {
                        looseInternals.push_back(std::move(chain));
                    } else {
                        InternalShape s;
                        s.id = nextId++;
                        s.closed = false;
                        s.kind = InternalKind::InternalLine;
                        for (const auto& pt : chain) {
                            ContourPoint cp;
                            cp.id = nextId++;
                            cp.pos = pt;
                            cp.seamAllowance = 0.0;
                            s.points.push_back(cp);
                        }
                        piece.internals.push_back(std::move(s));
                    }
                }
            }
        }
    }

    if (!looseInternals.empty()) {
        auto stitched = stitchOpenChains(std::move(looseInternals), 0.5);
        for (const auto& loop : stitched.closedLoops) {
            InternalShape s;
            s.id = nextId++;
            s.closed = true;
            s.kind = InternalKind::InternalLine;
            for (const auto& pt : loop) {
                ContourPoint cp;
                cp.id = nextId++;
                cp.pos = pt;
                cp.seamAllowance = 0.0;
                s.points.push_back(cp);
            }
            piece.internals.push_back(std::move(s));
        }
        for (const auto& ch : stitched.openChains) {
            InternalShape s;
            s.id = nextId++;
            s.closed = false;
            s.kind = InternalKind::InternalLine;
            for (const auto& pt : ch) {
                ContourPoint cp;
                cp.id = nextId++;
                cp.pos = pt;
                cp.seamAllowance = 0.0;
                s.points.push_back(cp);
            }
            piece.internals.push_back(std::move(s));
        }
    }
}

bool buildPieceFromEntityGroup(const std::vector<RawEntity>& group,
                               double scale,
                               bool autoStitch,
                               const std::string& fallbackName,
                               uint64_t& nextId,
                               Piece& outPiece) {
    // Prefer SEW/layer 1 for boundary and CUT/layer 14 for cachedSeamOutline
    std::vector<ContourPoint> sewBoundary;
    std::vector<Vec2> cutOutline;
    std::vector<std::vector<Vec2>> looseSew;
    std::vector<std::vector<Vec2>> looseCut;

    for (const auto& e : group) {
        const std::string role = layerRole(e.layer);
        if (role == "SEW") {
            if (e.kind == RawEntityKind::Polyline && e.vertices.size() >= 3) {
                auto cps = verticesToContourPoints(e.vertices, true, scale, nextId);
                if (cps.size() >= 3 && sewBoundary.empty()) {
                    sewBoundary = std::move(cps);
                }
            } else {
                auto chain = entityToOpenPolyline(e, scale);
                if (chain.size() >= 2) looseSew.push_back(std::move(chain));
            }
        } else if (role == "CUT") {
            if (e.kind == RawEntityKind::Polyline && e.vertices.size() >= 3) {
                auto cps = verticesToContourPoints(e.vertices, true, scale, nextId);
                if (cps.size() >= 3 && cutOutline.empty()) {
                    cutOutline.reserve(cps.size());
                    for (const auto& cp : cps) cutOutline.push_back(cp.pos);
                }
            } else {
                auto chain = entityToOpenPolyline(e, scale);
                if (chain.size() >= 2) looseCut.push_back(std::move(chain));
            }
        }
    }

    if (sewBoundary.empty() && autoStitch && !looseSew.empty()) {
        auto st = stitchOpenChains(std::move(looseSew), 0.5);
        if (!st.closedLoops.empty()) {
            for (const auto& pt : st.closedLoops[0]) {
                ContourPoint cp;
                cp.id = nextId++;
                cp.pos = pt;
                cp.seamAllowance = 0.0;
                sewBoundary.push_back(cp);
            }
        }
    }

    if (cutOutline.empty() && autoStitch && !looseCut.empty()) {
        auto st = stitchOpenChains(std::move(looseCut), 0.5);
        if (!st.closedLoops.empty()) {
            cutOutline = std::move(st.closedLoops[0]);
        }
    }

    Piece piece;
    piece.id = nextId++;
    piece.name = fallbackName;
    piece.fabricType = "主布";
    piece.quantityPerSet = 1;

    if (!sewBoundary.empty()) {
        piece.boundary = std::move(sewBoundary);
        if (cutOutline.size() >= 3) {
            piece.cachedSeamOutline = std::move(cutOutline);
            piece.seamVisible = true;
        } else {
            piece.seamVisible = false;
        }
    } else if (cutOutline.size() >= 3) {
        for (const auto& pt : cutOutline) {
            ContourPoint cp;
            cp.id = nextId++;
            cp.pos = pt;
            cp.seamAllowance = 0.0;
            piece.boundary.push_back(cp);
        }
        piece.seamVisible = false;
    } else {
        return false;
    }

    // Validate non-degenerate area
    std::vector<Vec2> rawPts = rawBoundaryPoints(piece);
    if (rawPts.size() < 3 || polygonArea(rawPts) < 1e-2) {
        return false;
    }

    // Default grainline centered horizontally if none supplied
    BBox lb = computeBBox(rawPts);
    if (lb.valid()) {
        Vec2 c = lb.center();
        double halfLen = std::max(10.0, lb.width() * 0.25);
        piece.grainline.start = {c.x - halfLen, c.y};
        piece.grainline.end = {c.x + halfLen, c.y};
        piece.grainline.visible = false;
    }

    attachEntitiesToPiece(piece, group, scale, autoStitch, nextId);
    ensureCCWWinding(piece);
    inferSeamAllowancesFromCutOutline(piece);
    outPiece = std::move(piece);
    return true;
}

Vec2 entityRefPoint(const RawEntity& e, double scale) {
    if (!e.vertices.empty()) {
        Vec2 sum{0.0, 0.0};
        size_t cnt = 0;
        for (const auto& v : e.vertices) {
            Vec2 p = v.pos * scale;
            if (p.isFinite()) {
                sum += p;
                ++cnt;
            }
        }
        if (cnt > 0) return sum / static_cast<double>(cnt);
    }
    if (e.kind == RawEntityKind::Line) {
        return (e.p1 + e.p2) * (0.5 * scale);
    }
    return e.p1 * scale;
}

} // namespace

DxfImportResult DxfImporter::importString(const std::string& dxfText,
                                          const std::string& styleName,
                                          const DxfImportOptions& opts) {
    DxfImportResult result;
    result.doc.styleName = styleName;
    result.doc.unit = UnitMode::Mm;

    if (dxfText.empty() || isBinaryLike(dxfText)) {
        result.error = "Empty or binary/corrupt DXF content";
        return result;
    }

    const std::string utf8 = detail::ensureUtf8(dxfText);
    const std::vector<std::string> lines = splitLines(utf8);
    if (lines.size() < 4) {
        result.error = "DXF content too short";
        return result;
    }

    std::vector<GroupPair> pairs;
    pairs.reserve(std::min<size_t>(kMaxDxfPairs, lines.size() / 2));
    for (size_t i = 0; i + 1 < lines.size() && pairs.size() < kMaxDxfPairs; i += 2) {
        int code = -1;
        if (!detail::parseIntStrict(lines[i], code)) {
            // Malformed group code: skip gracefully and avoid crashing
            continue;
        }
        pairs.push_back({code, detail::trim(lines[i + 1])});
    }

    if (pairs.empty()) {
        result.error = "No valid DXF group code pairs found";
        return result;
    }

    // State machine to parse HEADER, BLOCKS, ENTITIES
    int insUnits = 4; // default mm
    bool anyAamaLayer = false;

    std::string section;
    std::string currentHeaderVar;
    std::unordered_map<std::string, RawBlock> blocks;
    std::vector<RawEntity> topEntities;

    bool inBlock = false;
    RawBlock currentBlock;
    bool inPolyline = false;
    RawEntity currentPolyline;
    bool inVertex = false;
    RawVertex currentVertex;

    bool inEntity = false;
    RawEntity currentEntity;
    bool hasSplinePoint = false;
    Vec2 pendingSplinePt;

    auto flushEntity = [&](RawEntity e) {
        if (!e.valid) return;
        if (e.kind == RawEntityKind::Spline && hasSplinePoint) {
            if (pendingSplinePt.isFinite()) e.vertices.push_back({pendingSplinePt, 0.0, 0});
            hasSplinePoint = false;
        }
        if (isAamaLayerName(normalizeLayer(e.layer))) {
            anyAamaLayer = true;
        }
        if (inBlock) {
            if (currentBlock.entities.size() < kMaxEntities) {
                currentBlock.entities.push_back(std::move(e));
            }
        } else {
            if (topEntities.size() < kMaxEntities) {
                topEntities.push_back(std::move(e));
            }
        }
    };

    auto commitPendingEntity = [&]() {
        if (inVertex) {
            if (currentVertex.valid && currentPolyline.vertices.size() < kMaxVerticesPerEntity && currentVertex.pos.isFinite()) {
                currentPolyline.vertices.push_back(currentVertex);
            }
            inVertex = false;
        }
        if (inEntity) {
            flushEntity(std::move(currentEntity));
            inEntity = false;
        }
    };

    auto parseEntityKind = [](const std::string& typeStr) -> int {
        const std::string t = detail::toUpperAscii(typeStr);
        if (t == "LINE") return static_cast<int>(RawEntityKind::Line);
        if (t == "ARC") return static_cast<int>(RawEntityKind::Arc);
        if (t == "CIRCLE") return static_cast<int>(RawEntityKind::Circle);
        if (t == "SPLINE") return static_cast<int>(RawEntityKind::Spline);
        if (t == "POINT") return static_cast<int>(RawEntityKind::Point);
        if (t == "TEXT" || t == "MTEXT") return static_cast<int>(RawEntityKind::Text);
        if (t == "INSERT") return static_cast<int>(RawEntityKind::Insert);
        if (t == "LWPOLYLINE") return 100;
        if (t == "POLYLINE") return 101;
        if (t == "VERTEX") return 102;
        if (t == "SEQEND") return 103;
        return -1;
    };

    bool pendingLwVertex = false;
    RawVertex currentLwVertex;

    auto commitLwVertex = [&]() {
        if (pendingLwVertex && inEntity && currentEntity.kind == RawEntityKind::Polyline) {
            if (currentLwVertex.valid && currentEntity.vertices.size() < kMaxVerticesPerEntity && currentLwVertex.pos.isFinite()) {
                currentEntity.vertices.push_back(currentLwVertex);
            }
            pendingLwVertex = false;
            currentLwVertex = RawVertex{};
        }
    };

    for (size_t i = 0; i < pairs.size(); ++i) {
        const int code = pairs[i].code;
        const std::string& val = pairs[i].value;

        if (code == 0) {
            const std::string kw = detail::toUpperAscii(val);
            if (kw == "SECTION") {
                commitLwVertex();
                commitPendingEntity();
                section.clear();
                if (i + 1 < pairs.size() && pairs[i + 1].code == 2) {
                    section = detail::toUpperAscii(pairs[++i].value);
                }
                continue;
            }
            if (kw == "ENDSEC" || kw == "EOF") {
                commitLwVertex();
                commitPendingEntity();
                if (inPolyline) {
                    flushEntity(std::move(currentPolyline));
                    inPolyline = false;
                }
                if (inBlock && !currentBlock.name.empty()) {
                    blocks[detail::toUpperAscii(currentBlock.name)] = std::move(currentBlock);
                    inBlock = false;
                }
                section.clear();
                if (kw == "EOF") break;
                continue;
            }

            if (section == "BLOCKS") {
                if (kw == "BLOCK") {
                    commitLwVertex();
                    commitPendingEntity();
                    if (inPolyline) {
                        flushEntity(std::move(currentPolyline));
                        inPolyline = false;
                    }
                    inBlock = true;
                    currentBlock = RawBlock{};
                    continue;
                }
                if (kw == "ENDBLK") {
                    commitLwVertex();
                    commitPendingEntity();
                    if (inPolyline) {
                        flushEntity(std::move(currentPolyline));
                        inPolyline = false;
                    }
                    if (inBlock && !currentBlock.name.empty()) {
                        blocks[detail::toUpperAscii(currentBlock.name)] = std::move(currentBlock);
                    }
                    inBlock = false;
                    continue;
                }
            }

            if (section == "ENTITIES" || (section == "BLOCKS" && inBlock)) {
                commitLwVertex();
                if (kw == "VERTEX") {
                    if (inVertex && inPolyline) {
                        if (currentPolyline.vertices.size() < kMaxVerticesPerEntity && currentVertex.pos.isFinite()) {
                            currentPolyline.vertices.push_back(currentVertex);
                        }
                    }
                    inVertex = true;
                    currentVertex = RawVertex{};
                    continue;
                }
                if (kw == "SEQEND") {
                    if (inVertex && inPolyline) {
                        if (currentPolyline.vertices.size() < kMaxVerticesPerEntity && currentVertex.pos.isFinite()) {
                            currentPolyline.vertices.push_back(currentVertex);
                        }
                        inVertex = false;
                    }
                    if (inPolyline) {
                        flushEntity(std::move(currentPolyline));
                        inPolyline = false;
                    }
                    continue;
                }

                commitPendingEntity();
                if (inPolyline) {
                    flushEntity(std::move(currentPolyline));
                    inPolyline = false;
                }

                const int kindCode = parseEntityKind(kw);
                if (kindCode == 101) {
                    inPolyline = true;
                    currentPolyline = RawEntity{};
                    currentPolyline.kind = RawEntityKind::Polyline;
                } else if (kindCode == 100) {
                    inEntity = true;
                    currentEntity = RawEntity{};
                    currentEntity.kind = RawEntityKind::Polyline;
                    pendingLwVertex = false;
                } else if (kindCode >= 0 && kindCode < 100) {
                    inEntity = true;
                    currentEntity = RawEntity{};
                    currentEntity.kind = static_cast<RawEntityKind>(kindCode);
                    hasSplinePoint = false;
                }
            }
            continue;
        }

        // Non-0 codes
        if (section == "HEADER") {
            if (code == 9) {
                currentHeaderVar = detail::toUpperAscii(val);
            } else if (currentHeaderVar == "$INSUNITS" && code == 70) {
                int u = 4;
                if (detail::parseIntStrict(val, u)) {
                    insUnits = u;
                }
            }
            continue;
        }

        if (section == "BLOCKS" && inBlock && !inEntity && !inPolyline && !inVertex) {
            double d = 0.0;
            if (code == 2 || code == 3) {
                if (currentBlock.name.empty()) currentBlock.name = val;
            } else if (code == 10 && detail::parseDoubleFinite(val, d, kMaxCoordAbs)) {
                currentBlock.basePoint.x = d;
            } else if (code == 20 && detail::parseDoubleFinite(val, d, kMaxCoordAbs)) {
                currentBlock.basePoint.y = d;
            }
            continue;
        }

        if (inVertex && inPolyline) {
            double d = 0.0;
            int iv = 0;
            if (code == 10) {
                if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentVertex.pos.x = d;
                else currentVertex.valid = false;
            } else if (code == 20) {
                if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentVertex.pos.y = d;
                else currentVertex.valid = false;
            } else if (code == 42 && detail::parseDoubleFinite(val, d, 1e4)) currentVertex.bulge = d;
            else if (code == 70 && detail::parseIntStrict(val, iv)) currentVertex.flags = iv;
            else if (code == 8 && currentPolyline.layer == "0") currentPolyline.layer = val;
            continue;
        }

        if (inPolyline) {
            int iv = 0;
            if (code == 8) currentPolyline.layer = val;
            else if (code == 70 && detail::parseIntStrict(val, iv)) currentPolyline.closed = (iv & 1) != 0;
            continue;
        }

        if (inEntity) {
            double d = 0.0;
            int iv = 0;
            if (code == 8) {
                currentEntity.layer = val;
                continue;
            }
            if (currentEntity.kind == RawEntityKind::Polyline) {
                // LWPOLYLINE
                if (code == 10) {
                    commitLwVertex();
                    currentLwVertex = RawVertex{};
                    if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentLwVertex.pos.x = d;
                    else currentLwVertex.valid = false;
                    pendingLwVertex = true;
                } else if (code == 20) {
                    if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentLwVertex.pos.y = d;
                    else currentLwVertex.valid = false;
                    pendingLwVertex = true;
                } else if (code == 42 && detail::parseDoubleFinite(val, d, 1e4)) {
                    currentLwVertex.bulge = d;
                } else if (code == 70 && detail::parseIntStrict(val, iv)) {
                    currentEntity.closed = (iv & 1) != 0;
                }
            } else if (currentEntity.kind == RawEntityKind::Line) {
                if (code == 10) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.x = d; else currentEntity.valid = false; }
                else if (code == 20) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.y = d; else currentEntity.valid = false; }
                else if (code == 11) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p2.x = d; else currentEntity.valid = false; }
                else if (code == 21) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p2.y = d; else currentEntity.valid = false; }
            } else if (currentEntity.kind == RawEntityKind::Arc) {
                if (code == 10) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.x = d; else currentEntity.valid = false; }
                else if (code == 20) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.y = d; else currentEntity.valid = false; }
                else if (code == 40) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs) && d > 0.0) currentEntity.radius = d; else currentEntity.valid = false; }
                else if (code == 50) { if (detail::parseDoubleFinite(val, d, 1e5)) currentEntity.startAngleDeg = d; else currentEntity.valid = false; }
                else if (code == 51) { if (detail::parseDoubleFinite(val, d, 1e5)) currentEntity.endAngleDeg = d; else currentEntity.valid = false; }
            } else if (currentEntity.kind == RawEntityKind::Circle) {
                if (code == 10) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.x = d; else currentEntity.valid = false; }
                else if (code == 20) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.y = d; else currentEntity.valid = false; }
                else if (code == 40) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs) && d > 0.0) currentEntity.radius = d; else currentEntity.valid = false; }
            } else if (currentEntity.kind == RawEntityKind::Point) {
                if (code == 10) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.x = d; else currentEntity.valid = false; }
                else if (code == 20) { if (detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.y = d; else currentEntity.valid = false; }
            } else if (currentEntity.kind == RawEntityKind::Spline) {
                if (code == 71 && detail::parseIntStrict(val, iv)) {
                    currentEntity.splineDegree = std::clamp(iv, 1, 5);
                } else if (code == 10 && detail::parseDoubleFinite(val, d, kMaxCoordAbs)) {
                    if (hasSplinePoint && currentEntity.vertices.size() < kMaxVerticesPerEntity) {
                        currentEntity.vertices.push_back({pendingSplinePt, 0.0, 0});
                    }
                    pendingSplinePt = Vec2{d, 0.0};
                    hasSplinePoint = true;
                } else if (code == 20 && detail::parseDoubleFinite(val, d, kMaxCoordAbs)) {
                    pendingSplinePt.y = d;
                    hasSplinePoint = true;
                }
            } else if (currentEntity.kind == RawEntityKind::Text) {
                if (code == 10 && detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.x = d;
                else if (code == 20 && detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.y = d;
                else if (code == 40 && detail::parseDoubleFinite(val, d, 1e4)) currentEntity.textHeight = d;
                else if (code == 50 && detail::parseDoubleFinite(val, d, 1e5)) currentEntity.rotationDeg = d;
                else if (code == 1 || code == 3) {
                    if (currentEntity.text.empty()) currentEntity.text = val;
                    else currentEntity.text += val;
                }
            } else if (currentEntity.kind == RawEntityKind::Insert) {
                if (code == 2) currentEntity.text = val;
                else if (code == 10 && detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.x = d;
                else if (code == 20 && detail::parseDoubleFinite(val, d, kMaxCoordAbs)) currentEntity.p1.y = d;
                else if (code == 41 && detail::parseDoubleFinite(val, d, 1e4)) currentEntity.scaleX = d;
                else if (code == 42 && detail::parseDoubleFinite(val, d, 1e4)) currentEntity.scaleY = d;
                else if (code == 50 && detail::parseDoubleFinite(val, d, 1e5)) currentEntity.rotationDeg = d;
            }
        }
    }

    // Flush any unterminated trailing entity
    commitLwVertex();
    commitPendingEntity();
    if (inPolyline) {
        flushEntity(std::move(currentPolyline));
    }

    // Resolve unit scale
    double scale = 1.0;
    result.detectedUnit = "mm";
    switch (insUnits) {
        case 1: scale = 25.4; result.detectedUnit = "in"; break;
        case 2: scale = 304.8; result.detectedUnit = "ft"; break;
        case 4: scale = 1.0; result.detectedUnit = "mm"; break;
        case 5: scale = 10.0; result.detectedUnit = "cm"; break;
        case 6: scale = 1000.0; result.detectedUnit = "m"; break;
        default: scale = 1.0; result.detectedUnit = "mm"; break;
    }
    if (opts.unitScaleOverride > 0.0 && std::isfinite(opts.unitScaleOverride)) {
        scale = opts.unitScaleOverride;
    }

    result.isAamaFormat = opts.detectAamaLayers && anyAamaLayer;

    // Strategy 1: Group pieces from INSERT references to BLOCKS (standard AAMA/ASTM)
    std::vector<RawEntity> flatEntities;
    size_t pieceCounter = 1;
    for (const auto& e : topEntities) {
        if (e.kind == RawEntityKind::Insert) {
            const std::string key = detail::toUpperAscii(e.text);
            auto it = blocks.find(key);
            if (it != blocks.end() && !it->second.entities.empty()) {
                std::vector<RawEntity> transformed;
                transformed.reserve(it->second.entities.size());
                for (const auto& be : it->second.entities) {
                    transformed.push_back(transformEntity(be, it->second.basePoint, e.p1,
                                                          e.scaleX, e.scaleY, e.rotationDeg));
                }
                Piece piece;
                if (buildPieceFromEntityGroup(transformed, scale, opts.autoStitchLooseEntities,
                                              "裁片 " + std::to_string(pieceCounter),
                                              result.doc.nextId, piece)) {
                    result.doc.pieces.push_back(std::move(piece));
                    ++pieceCounter;
                    continue;
                }
                // If block didn't yield a standalone piece, flatten its entities
                for (auto& te : transformed) flatEntities.push_back(std::move(te));
            }
        } else {
            flatEntities.push_back(e);
        }
    }

    // Strategy 2: Extract pieces from flat ENTITIES (Generic AutoCAD or flat AAMA DXF)
    if (!flatEntities.empty()) {
        std::vector<std::vector<Vec2>> sewLoops;
        std::vector<std::vector<Vec2>> cutLoops;
        std::vector<std::vector<Vec2>> genericLoops;
        std::vector<std::vector<ContourPoint>> sewContours;
        std::vector<std::vector<ContourPoint>> cutContours;
        std::vector<std::vector<ContourPoint>> genericContours;
        std::vector<std::vector<Vec2>> looseSewChains;
        std::vector<std::vector<Vec2>> looseCutChains;
        std::vector<std::vector<Vec2>> looseGenericChains;
        std::vector<RawEntity> attachables;

        for (const auto& e : flatEntities) {
            const std::string role = layerRole(e.layer);
            if (role == "NOTCH" || role == "GRAIN" || role == "DRILL" || role == "TEXT" || role == "INTERNAL") {
                attachables.push_back(e);
                continue;
            }
            if (e.kind == RawEntityKind::Polyline && e.closed && e.vertices.size() >= 3) {
                auto cps = verticesToContourPoints(e.vertices, true, scale, result.doc.nextId);
                if (cps.size() >= 3) {
                    std::vector<Vec2> pts;
                    pts.reserve(cps.size());
                    for (const auto& cp : cps) pts.push_back(cp.pos);
                    if (polygonArea(pts) >= 1e-2) {
                        if (role == "SEW") {
                            sewLoops.push_back(std::move(pts));
                            sewContours.push_back(std::move(cps));
                        } else if (role == "CUT") {
                            cutLoops.push_back(std::move(pts));
                            cutContours.push_back(std::move(cps));
                        } else {
                            genericLoops.push_back(std::move(pts));
                            genericContours.push_back(std::move(cps));
                        }
                    }
                }
            } else if (e.kind == RawEntityKind::Circle) {
                auto circle = sampleCirclePoints(e.p1 * scale, e.radius * scale, 32);
                if (circle.size() >= 3 && polygonArea(circle) >= 1e-2) {
                    std::vector<ContourPoint> cps;
                    for (const auto& pt : circle) {
                        ContourPoint cp;
                        cp.id = result.doc.nextId++;
                        cp.pos = pt;
                        cp.isCurve = true;
                        cp.seamAllowance = 0.0;
                        cps.push_back(cp);
                    }
                    if (role == "SEW") {
                        sewLoops.push_back(std::move(circle));
                        sewContours.push_back(std::move(cps));
                    } else if (role == "CUT") {
                        cutLoops.push_back(std::move(circle));
                        cutContours.push_back(std::move(cps));
                    } else {
                        genericLoops.push_back(std::move(circle));
                        genericContours.push_back(std::move(cps));
                    }
                }
            } else if (opts.autoStitchLooseEntities) {
                auto chain = entityToOpenPolyline(e, scale);
                if (chain.size() >= 2) {
                    if (role == "SEW") looseSewChains.push_back(std::move(chain));
                    else if (role == "CUT") looseCutChains.push_back(std::move(chain));
                    else looseGenericChains.push_back(std::move(chain));
                }
            }
        }

        if (opts.autoStitchLooseEntities) {
            auto appendStitched = [&](std::vector<std::vector<Vec2>>& chains,
                                      std::vector<std::vector<Vec2>>& loops,
                                      std::vector<std::vector<ContourPoint>>& contours) {
                if (chains.empty()) return;
                auto st = stitchOpenChains(std::move(chains), 0.5);
                for (auto& lp : st.closedLoops) {
                    if (lp.size() >= 3 && polygonArea(lp) >= 1e-2) {
                        std::vector<ContourPoint> cps;
                        cps.reserve(lp.size());
                        for (const auto& p : lp) {
                            ContourPoint cp;
                            cp.id = result.doc.nextId++;
                            cp.pos = p;
                            cp.seamAllowance = 0.0;
                            cps.push_back(cp);
                        }
                        loops.push_back(std::move(lp));
                        contours.push_back(std::move(cps));
                    }
                }
            };
            appendStitched(looseSewChains, sewLoops, sewContours);
            appendStitched(looseCutChains, cutLoops, cutContours);
            appendStitched(looseGenericChains, genericLoops, genericContours);
        }

        // Choose outer piece candidates:
        // If we have SEW loops, each SEW loop is a piece (and matching enclosing CUT loop becomes cachedSeamOutline).
        // Otherwise if we have CUT loops, use CUT loops. Otherwise use generic loops (largest non-contained = pieces, contained = internals).
        const size_t baseStartIdx = result.doc.pieces.size();
        if (!sewContours.empty()) {
            std::vector<bool> cutUsed(cutLoops.size(), false);
            for (size_t i = 0; i < sewContours.size(); ++i) {
                Piece piece;
                piece.id = result.doc.nextId++;
                piece.name = "裁片 " + std::to_string(pieceCounter++);
                piece.fabricType = "主布";
                piece.quantityPerSet = 1;
                piece.boundary = std::move(sewContours[i]);
                Vec2 c = polygonCentroid(sewLoops[i]);
                double sewArea = polygonArea(sewLoops[i]);
                int bestCut = -1;
                double bestArea = std::numeric_limits<double>::infinity();
                for (size_t k = 0; k < cutLoops.size(); ++k) {
                    if (cutUsed[k]) continue;
                    double ca = polygonArea(cutLoops[k]);
                    if (ca >= sewArea * 0.99 && ca < bestArea && pointInPolygon(c, cutLoops[k])) {
                        bestArea = ca;
                        bestCut = static_cast<int>(k);
                    }
                }
                if (bestCut >= 0) {
                    cutUsed[static_cast<size_t>(bestCut)] = true;
                    piece.cachedSeamOutline = cutLoops[static_cast<size_t>(bestCut)];
                    piece.seamVisible = true;
                } else {
                    piece.seamVisible = false;
                }
                ensureCCWWinding(piece);
                inferSeamAllowancesFromCutOutline(piece);
                result.doc.pieces.push_back(std::move(piece));
            }
            // Any unmatched CUT loops become standalone pieces
            for (size_t k = 0; k < cutContours.size(); ++k) {
                if (cutUsed[k]) continue;
                Piece piece;
                piece.id = result.doc.nextId++;
                piece.name = "裁片 " + std::to_string(pieceCounter++);
                piece.fabricType = "主布";
                piece.quantityPerSet = 1;
                piece.boundary = std::move(cutContours[k]);
                piece.seamVisible = false;
                ensureCCWWinding(piece);
                result.doc.pieces.push_back(std::move(piece));
            }
        } else if (!cutContours.empty()) {
            for (size_t i = 0; i < cutContours.size(); ++i) {
                Piece piece;
                piece.id = result.doc.nextId++;
                piece.name = "裁片 " + std::to_string(pieceCounter++);
                piece.fabricType = "主布";
                piece.quantityPerSet = 1;
                piece.boundary = std::move(cutContours[i]);
                piece.seamVisible = false;
                ensureCCWWinding(piece);
                result.doc.pieces.push_back(std::move(piece));
            }
        } else if (!genericContours.empty()) {
            // Sort indices by area descending; contained loops become internals
            std::vector<size_t> order(genericLoops.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                return polygonArea(genericLoops[a]) > polygonArea(genericLoops[b]);
            });
            std::vector<std::pair<size_t, size_t>> created; // (loopIdx, pieceVecIdx)
            for (size_t idx : order) {
                Vec2 samplePt = polygonCentroid(genericLoops[idx]);
                bool contained = false;
                for (const auto& [outerLoopIdx, pieceIdx] : created) {
                    if (pointInPolygon(samplePt, genericLoops[outerLoopIdx])) {
                        InternalShape s;
                        s.id = result.doc.nextId++;
                        s.closed = true;
                        s.kind = InternalKind::InternalLine;
                        s.points = std::move(genericContours[idx]);
                        result.doc.pieces[pieceIdx].internals.push_back(std::move(s));
                        contained = true;
                        break;
                    }
                }
                if (!contained) {
                    Piece piece;
                    piece.id = result.doc.nextId++;
                    piece.name = "裁片 " + std::to_string(pieceCounter++);
                    piece.fabricType = "主布";
                    piece.quantityPerSet = 1;
                    piece.boundary = std::move(genericContours[idx]);
                    piece.seamVisible = false;
                    ensureCCWWinding(piece);
                    created.push_back({idx, result.doc.pieces.size()});
                    result.doc.pieces.push_back(std::move(piece));
                }
            }
        }

        // Assign attachable entities (notch/grain/drill/internal/text) to enclosing or nearest piece
        if (result.doc.pieces.size() > baseStartIdx && !attachables.empty()) {
            std::vector<std::vector<RawEntity>> perPiece(result.doc.pieces.size() - baseStartIdx);
            for (const auto& e : attachables) {
                Vec2 refPt = entityRefPoint(e, scale);
                if (!refPt.isFinite()) continue;
                int target = -1;
                for (size_t p = baseStartIdx; p < result.doc.pieces.size(); ++p) {
                    const Piece& pc = result.doc.pieces[p];
                    std::vector<Vec2> poly = (pc.seamVisible && pc.cachedSeamOutline.size() >= 3)
                                                 ? pc.cachedSeamOutline
                                                 : rawBoundaryPoints(pc);
                    if (pointInPolygon(refPt, poly)) {
                        target = static_cast<int>(p - baseStartIdx);
                        break;
                    }
                }
                if (target < 0) {
                    // Nearest bbox center fallback (within 200mm)
                    double bestD = 200.0;
                    for (size_t p = baseStartIdx; p < result.doc.pieces.size(); ++p) {
                        BBox bb = pieceLocalBBox(result.doc.pieces[p]);
                        if (bb.valid()) {
                            double d = (refPt - bb.center()).length();
                            if (d < bestD) {
                                bestD = d;
                                target = static_cast<int>(p - baseStartIdx);
                            }
                        }
                    }
                }
                if (target >= 0) {
                    perPiece[static_cast<size_t>(target)].push_back(e);
                }
            }
            for (size_t k = 0; k < perPiece.size(); ++k) {
                if (!perPiece[k].empty()) {
                    attachEntitiesToPiece(result.doc.pieces[baseStartIdx + k], perPiece[k],
                                          scale, opts.autoStitchLooseEntities, result.doc.nextId);
                }
            }
        }
    }

    if (result.doc.pieces.empty()) {
        result.error = "No valid closed pattern pieces found in DXF";
        return result;
    }

    ensureValidIds(result.doc);
    result.ok = true;
    return result;
}

DxfImportResult DxfImporter::importFile(const std::string& filePath, const DxfImportOptions& opts) {
    DxfImportResult res;
    std::string bytes;
    std::string err;
    if (!detail::readFileBytes(filePath, bytes, &err)) {
        res.error = err;
        return res;
    }
    std::string styleName = "DXF导入款式";
    auto p = detail::utf8ToPath(filePath);
    if (p.has_stem()) {
        auto u8 = p.stem().u8string();
        styleName.assign(reinterpret_cast<const char*>(u8.data()), u8.size());
    }
    return importString(bytes, styleName, opts);
}

} // namespace pds::io
