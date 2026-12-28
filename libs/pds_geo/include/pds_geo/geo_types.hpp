#pragma once

#include "pds_geo/geo_export.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

namespace pds::geo {

using EntityId = uint64_t;
constexpr EntityId kInvalidId = 0;
constexpr double kPi = 3.14159265358979323846;
constexpr double kEps = 1e-6;

enum class UnitMode : int {
    Mm = 0,
    Cm = 1,
    Inch = 2
};

inline double unitToMm(UnitMode u) {
    switch (u) {
        case UnitMode::Cm: return 10.0;
        case UnitMode::Inch: return 25.4;
        case UnitMode::Mm:
        default: return 1.0;
    }
}

inline const char* unitSuffix(UnitMode u) {
    switch (u) {
        case UnitMode::Cm: return "cm";
        case UnitMode::Inch: return "in";
        case UnitMode::Mm:
        default: return "mm";
    }
}

struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    constexpr Vec2() = default;
    constexpr Vec2(double px, double py) : x(px), y(py) {}

    constexpr Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }
    constexpr Vec2 operator*(double s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(double s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(double s) { x *= s; y *= s; return *this; }

    double dot(const Vec2& o) const { return x * o.x + y * o.y; }
    double cross(const Vec2& o) const { return x * o.y - y * o.x; }
    double lengthSq() const { return x * x + y * y; }
    double length() const { return std::sqrt(lengthSq()); }
    Vec2 perp() const { return {-y, x}; }

    Vec2 normalized() const {
        double len = length();
        if (len < 1e-12) return {0.0, 0.0};
        return {x / len, y / len};
    }

    Vec2 rotated(double rad) const {
        double c = std::cos(rad);
        double s = std::sin(rad);
        return {x * c - y * s, x * s + y * c};
    }

    bool isFinite() const {
        return std::isfinite(x) && std::isfinite(y);
    }

    bool nearlyEqual(const Vec2& o, double eps = 1e-5) const {
        return std::fabs(x - o.x) <= eps && std::fabs(y - o.y) <= eps;
    }
};

struct BBox {
    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();

    bool valid() const {
        return minX <= maxX && minY <= maxY &&
               std::isfinite(minX) && std::isfinite(minY) &&
               std::isfinite(maxX) && std::isfinite(maxY);
    }

    void expand(const Vec2& p) {
        if (!p.isFinite()) return;
        minX = std::min(minX, p.x);
        minY = std::min(minY, p.y);
        maxX = std::max(maxX, p.x);
        maxY = std::max(maxY, p.y);
    }

    void expand(const BBox& b) {
        if (!b.valid()) return;
        minX = std::min(minX, b.minX);
        minY = std::min(minY, b.minY);
        maxX = std::max(maxX, b.maxX);
        maxY = std::max(maxY, b.maxY);
    }

    BBox inflated(double d) const {
        if (!valid()) return {};
        return {minX - d, minY - d, maxX + d, maxY + d};
    }

    double width() const { return valid() ? (maxX - minX) : 0.0; }
    double height() const { return valid() ? (maxY - minY) : 0.0; }
    Vec2 center() const { return valid() ? Vec2{(minX + maxX) * 0.5, (minY + maxY) * 0.5} : Vec2{}; }

    bool contains(const Vec2& p) const {
        return valid() && p.x >= minX && p.x <= maxX && p.y >= minY && p.y <= maxY;
    }

    bool contains(const BBox& o) const {
        return valid() && o.valid() &&
               o.minX >= minX && o.maxX <= maxX &&
               o.minY >= minY && o.maxY <= maxY;
    }

    bool intersects(const BBox& o) const {
        return valid() && o.valid() &&
               !(o.maxX < minX || o.minX > maxX || o.maxY < minY || o.minY > maxY);
    }
};

struct Transform2D {
    Vec2 translation{0.0, 0.0};
    double rotationRad = 0.0;
    bool mirrorX = false;

    Vec2 apply(const Vec2& p) const {
        Vec2 q = mirrorX ? Vec2{-p.x, p.y} : p;
        return q.rotated(rotationRad) + translation;
    }

    Vec2 applyVector(const Vec2& v) const {
        Vec2 q = mirrorX ? Vec2{-v.x, v.y} : v;
        return q.rotated(rotationRad);
    }

    Vec2 inverseApply(const Vec2& p) const {
        Vec2 q = (p - translation).rotated(-rotationRad);
        return mirrorX ? Vec2{-q.x, q.y} : q;
    }

    double rotationDeg() const { return rotationRad * 180.0 / kPi; }
    void setRotationDeg(double deg) { rotationRad = deg * kPi / 180.0; }
};

} // namespace pds::geo
