#include "pds_geo/geo_math.hpp"
#include <algorithm>
#include <cmath>

namespace pds::geo {

double clampDouble(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}

double normalizeAngleDeg(double deg) {
    double r = std::fmod(deg, 360.0);
    if (r < 0.0) r += 360.0;
    return r;
}

SegmentHit pointToSegment(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 ab = b - a;
    double lenSq = ab.lengthSq();
    SegmentHit h;
    if (lenSq < 1e-12) {
        h.t = 0.0;
        h.closest = a;
        h.dist = (p - a).length();
        return h;
    }
    h.t = clampDouble((p - a).dot(ab) / lenSq, 0.0, 1.0);
    h.closest = a + ab * h.t;
    h.dist = (p - h.closest).length();
    return h;
}

LineIntersect intersectInfiniteLines(const Vec2& a1, const Vec2& a2, const Vec2& b1, const Vec2& b2) {
    LineIntersect res;
    Vec2 r = a2 - a1;
    Vec2 s = b2 - b1;
    double denom = r.cross(s);
    if (std::fabs(denom) < 1e-9) {
        res.parallel = true;
        return res;
    }
    Vec2 qp = b1 - a1;
    res.tA = qp.cross(s) / denom;
    res.tB = qp.cross(r) / denom;
    res.point = a1 + r * res.tA;
    res.hit = res.point.isFinite();
    return res;
}

LineIntersect intersectSegments(const Vec2& a1, const Vec2& a2, const Vec2& b1, const Vec2& b2, double eps) {
    LineIntersect res = intersectInfiniteLines(a1, a2, b1, b2);
    if (!res.hit) return res;
    if (res.tA < -eps || res.tA > 1.0 + eps || res.tB < -eps || res.tB > 1.0 + eps) {
        res.hit = false;
    }
    return res;
}

double polygonSignedArea(const std::vector<Vec2>& poly) {
    size_t n = poly.size();
    if (n < 3) return 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % n];
        sum += a.cross(b);
    }
    return 0.5 * sum;
}

double polygonArea(const std::vector<Vec2>& poly) {
    return std::fabs(polygonSignedArea(poly));
}

double polygonPerimeter(const std::vector<Vec2>& poly, bool closed) {
    size_t n = poly.size();
    if (n < 2) return 0.0;
    double sum = 0.0;
    size_t limit = closed ? n : (n - 1);
    for (size_t i = 0; i < limit; ++i) {
        sum += (poly[(i + 1) % n] - poly[i]).length();
    }
    return sum;
}

Vec2 polygonCentroid(const std::vector<Vec2>& poly) {
    size_t n = poly.size();
    if (n == 0) return {};
    if (n < 3) {
        Vec2 sum;
        for (const auto& p : poly) sum += p;
        return sum / static_cast<double>(n);
    }
    double area2 = 0.0;
    double cx = 0.0, cy = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % n];
        double cr = a.cross(b);
        area2 += cr;
        cx += (a.x + b.x) * cr;
        cy += (a.y + b.y) * cr;
    }
    if (std::fabs(area2) < 1e-9) {
        Vec2 sum;
        for (const auto& p : poly) sum += p;
        return sum / static_cast<double>(n);
    }
    return {cx / (3.0 * area2), cy / (3.0 * area2)};
}

BBox computeBBox(const std::vector<Vec2>& pts) {
    BBox b;
    for (const auto& p : pts) b.expand(p);
    return b;
}

bool pointInPolygon(const Vec2& p, const std::vector<Vec2>& poly) {
    size_t n = poly.size();
    if (n < 3) return false;
    bool inside = false;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[j];
        bool cond = ((a.y > p.y) != (b.y > p.y)) &&
                    (p.x < (b.x - a.x) * (p.y - a.y) / ((b.y - a.y) == 0.0 ? 1e-12 : (b.y - a.y)) + a.x);
        if (cond) inside = !inside;
    }
    return inside;
}

bool segmentIntersectsRect(const Vec2& a, const Vec2& b, const BBox& rect) {
    if (!rect.valid()) return false;
    if (rect.contains(a) || rect.contains(b)) return true;
    BBox segBox;
    segBox.expand(a);
    segBox.expand(b);
    if (!segBox.intersects(rect)) return false;
    Vec2 tl{rect.minX, rect.maxY};
    Vec2 tr{rect.maxX, rect.maxY};
    Vec2 br{rect.maxX, rect.minY};
    Vec2 bl{rect.minX, rect.minY};
    return intersectSegments(a, b, tl, tr).hit ||
           intersectSegments(a, b, tr, br).hit ||
           intersectSegments(a, b, br, bl).hit ||
           intersectSegments(a, b, bl, tl).hit;
}

bool polygonsOverlap(const std::vector<Vec2>& a, const std::vector<Vec2>& b, double eps) {
    if (a.size() < 3 || b.size() < 3) return false;
    BBox ba = computeBBox(a);
    BBox bb = computeBBox(b);
    if (ba.maxX <= bb.minX + eps || bb.maxX <= ba.minX + eps ||
        ba.maxY <= bb.minY + eps || bb.maxY <= ba.minY + eps) {
        return false;
    }
    // Check strict edge crossings
    size_t na = a.size(), nb = b.size();
    for (size_t i = 0; i < na; ++i) {
        const Vec2& a1 = a[i];
        const Vec2& a2 = a[(i + 1) % na];
        for (size_t j = 0; j < nb; ++j) {
            const Vec2& b1 = b[j];
            const Vec2& b2 = b[(j + 1) % nb];
            auto inter = intersectSegments(a1, a2, b1, b2, -1e-5);
            if (inter.hit && inter.tA > 1e-4 && inter.tA < 1.0 - 1e-4 &&
                inter.tB > 1e-4 && inter.tB < 1.0 - 1e-4) {
                return true;
            }
        }
    }
    // Check strict interior containment via eroded centroid / vertex test
    auto pointStrictlyInside = [&](const Vec2& p, const std::vector<Vec2>& poly) {
        if (!pointInPolygon(p, poly)) return false;
        size_t n = poly.size();
        for (size_t i = 0; i < n; ++i) {
            if (pointToSegment(p, poly[i], poly[(i + 1) % n]).dist <= eps * 2.0) return false;
        }
        return true;
    };
    for (const auto& p : a) {
        if (pointStrictlyInside(p, b)) return true;
    }
    for (const auto& p : b) {
        if (pointStrictlyInside(p, a)) return true;
    }
    Vec2 ca = polygonCentroid(a);
    Vec2 cb = polygonCentroid(b);
    if (pointStrictlyInside(ca, b) || pointStrictlyInside(cb, a)) return true;
    return false;
}

static void subdivideCubic(const Vec2& p0, const Vec2& p1, const Vec2& p2, const Vec2& p3,
                           double tolSq, int depth, std::vector<Vec2>& out) {
    if (depth >= 8) {
        out.push_back(p3);
        return;
    }
    auto d1 = pointToSegment(p1, p0, p3).dist;
    auto d2 = pointToSegment(p2, p0, p3).dist;
    double maxD = std::max(d1, d2);
    if (maxD * maxD <= tolSq) {
        out.push_back(p3);
        return;
    }
    Vec2 p01 = (p0 + p1) * 0.5;
    Vec2 p12 = (p1 + p2) * 0.5;
    Vec2 p23 = (p2 + p3) * 0.5;
    Vec2 p012 = (p01 + p12) * 0.5;
    Vec2 p123 = (p12 + p23) * 0.5;
    Vec2 p0123 = (p012 + p123) * 0.5;
    subdivideCubic(p0, p01, p012, p0123, tolSq, depth + 1, out);
    subdivideCubic(p0123, p123, p23, p3, tolSq, depth + 1, out);
}

std::vector<Vec2> sampleCubicBezier(const Vec2& p0, const Vec2& p1, const Vec2& p2, const Vec2& p3, double chordTolMm) {
    std::vector<Vec2> out;
    out.push_back(p0);
    double tol = std::max(0.05, chordTolMm);
    subdivideCubic(p0, p1, p2, p3, tol * tol, 0, out);
    return out;
}

std::vector<Vec2> sampleArcByBulge(const Vec2& a, const Vec2& b, double bulge, double maxStepAngleRad) {
    std::vector<Vec2> out;
    if (std::fabs(bulge) < 1e-6) {
        out.push_back(a);
        out.push_back(b);
        return out;
    }
    double theta = 4.0 * std::atan(bulge);
    Vec2 chord = b - a;
    double chordLen = chord.length();
    if (chordLen < 1e-7) {
        out.push_back(a);
        return out;
    }
    double sinHalf = std::sin(std::fabs(theta) * 0.5);
    if (sinHalf < 1e-7) {
        out.push_back(a);
        out.push_back(b);
        return out;
    }
    double radius = (chordLen * 0.5) / sinHalf;
    double d = radius * std::cos(theta * 0.5);
    Vec2 mid = (a + b) * 0.5;
    Vec2 normal = chord.perp().normalized();
    double sign = (bulge >= 0.0) ? 1.0 : -1.0;
    Vec2 center = mid + normal * (d * sign);

    double startAngle = std::atan2(a.y - center.y, a.x - center.x);
    int steps = std::max(2, static_cast<int>(std::ceil(std::fabs(theta) / std::max(0.05, maxStepAngleRad))));
    out.reserve(steps + 1);
    for (int i = 0; i <= steps; ++i) {
        double ang = startAngle + theta * (static_cast<double>(i) / steps);
        out.emplace_back(center.x + radius * std::cos(ang), center.y + radius * std::sin(ang));
    }
    return out;
}

Vec2 projectOntoLine(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 ab = b - a;
    double lenSq = ab.lengthSq();
    if (lenSq < 1e-12) return a;
    double t = (p - a).dot(ab) / lenSq;
    return a + ab * t;
}

Vec2 reflectAcrossLine(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 proj = projectOntoLine(p, a, b);
    return proj * 2.0 - p;
}

} // namespace pds::geo
