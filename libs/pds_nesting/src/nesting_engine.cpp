#include "pds_nesting/nesting_engine.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace pds::nesting {
namespace {

using pds::geo::BBox;
using pds::geo::GrainConstraint;
using pds::geo::Piece;
using pds::geo::Transform2D;
using pds::geo::Vec2;

constexpr double kOverlapEps = 1e-3;
constexpr double kNumericEps = 1e-5;

inline bool isCancelled(std::atomic<bool>* cancelFlag) {
    return cancelFlag != nullptr && cancelFlag->load(std::memory_order_relaxed);
}

inline void reportProgress(const ProgressCallback& cb, int percent, const std::string& status) {
    if (cb) {
        cb(std::clamp(percent, 0, 100), status);
    }
}

std::string normalizedFabricName(const std::string& raw) {
    return raw.empty() ? std::string("主布") : raw;
}

std::vector<double> allowedAnglesForConstraint(GrainConstraint c) {
    switch (c) {
        case GrainConstraint::Lock0:
            return {0.0};
        case GrainConstraint::Allow0And180:
            return {0.0, 180.0};
        case GrainConstraint::Allow90:
            return {0.0, 90.0, 180.0, 270.0};
        default:
            return {0.0, 180.0};
    }
}

void ensurePolyCCW(std::vector<Vec2>& poly) {
    if (poly.size() >= 3 && pds::geo::polygonSignedArea(poly) < 0.0) {
        std::reverse(poly.begin(), poly.end());
    }
}

// Compute local cut/sew polygons for a piece (in piece's local coordinate frame).
struct PieceLocalGeom {
    const Piece* src = nullptr;
    std::vector<Vec2> localCut;
    std::vector<Vec2> localSew;
    double cutArea = 0.0;
};

PieceLocalGeom extractLocalGeom(const Piece& piece) {
    PieceLocalGeom g;
    g.src = &piece;
    g.localSew = pds::geo::tessellateBoundary(piece.boundary, true, 0.5);
    if (piece.seamVisible && piece.cachedSeamOutline.size() >= 3) {
        g.localCut = piece.cachedSeamOutline;
    } else if (piece.seamVisible && piece.boundary.size() >= 3) {
        auto computed = pds::geo::computeSeamOutline(piece);
        g.localCut = (computed.size() >= 3) ? std::move(computed) : g.localSew;
    } else {
        g.localCut = g.localSew;
    }
    ensurePolyCCW(g.localSew);
    ensurePolyCCW(g.localCut);
    g.cutArea = pds::geo::polygonArea(g.localCut);
    return g;
}

// Precomputed rotated/mirrored orientation of one piece copy, shifted so BBox min is (0,0).
struct OrientationVariant {
    double angleDeg = 0.0;
    Vec2 shift; // added after mirror+rotate so bbox.min = (0,0)
    double width = 0.0;
    double height = 0.0;
    std::vector<Vec2> relCutPoly;
    std::vector<Vec2> relSewPoly;
    std::vector<BBox> edgeBoxes; // bounding box of each edge of relCutPoly for fast distance checks
};

OrientationVariant buildVariant(const PieceLocalGeom& geom, bool copyMirrored, double angleDeg) {
    OrientationVariant v;
    v.angleDeg = angleDeg;

    Transform2D tf;
    tf.mirrorX = geom.src->transform.mirrorX ^ copyMirrored;
    tf.setRotationDeg(angleDeg);
    tf.translation = {0.0, 0.0};

    std::vector<Vec2> cut;
    cut.reserve(geom.localCut.size());
    for (const auto& p : geom.localCut) cut.push_back(tf.apply(p));
    ensurePolyCCW(cut);

    std::vector<Vec2> sew;
    sew.reserve(geom.localSew.size());
    for (const auto& p : geom.localSew) sew.push_back(tf.apply(p));
    ensurePolyCCW(sew);

    BBox bb = pds::geo::computeBBox(cut);
    if (!bb.valid()) return v;

    v.shift = {-bb.minX, -bb.minY};
    v.width = bb.width();
    v.height = bb.height();

    v.relCutPoly.reserve(cut.size());
    for (const auto& p : cut) v.relCutPoly.push_back(p + v.shift);
    v.relSewPoly.reserve(sew.size());
    for (const auto& p : sew) v.relSewPoly.push_back(p + v.shift);

    size_t n = v.relCutPoly.size();
    v.edgeBoxes.resize(n);
    for (size_t i = 0; i < n; ++i) {
        BBox eb;
        eb.expand(v.relCutPoly[i]);
        eb.expand(v.relCutPoly[(i + 1) % n]);
        v.edgeBoxes[i] = eb;
    }
    return v;
}

struct NestItem {
    const PieceLocalGeom* geom = nullptr;
    int setIndex = 1;
    int copyIndex = 1;
    bool mirrored = false;
    double sortArea = 0.0;
    double maxDim = 0.0;
    std::vector<OrientationVariant> variants;
};

struct PlacedRecord {
    BBox bbox;
    const std::vector<Vec2>* poly = nullptr;
    std::vector<BBox> edgeBoxes;
};

// Check whether point p is closer than gapSq to any edge of poly (shifted by offset).
inline bool anyVertexTooClose(const std::vector<Vec2>& verts,
                              const Vec2& vertOffset,
                              const std::vector<Vec2>& poly,
                              const std::vector<BBox>& polyEdgeBoxes,
                              const Vec2& polyOffset,
                              double gap,
                              double gapSq) {
    size_t n = poly.size();
    if (n < 2) return false;
    for (const auto& rv : verts) {
        Vec2 p = rv + vertOffset;
        double px = p.x;
        double py = p.y;
        // Shift query point into poly's local frame so we reuse precomputed edgeBoxes
        double qx = px - polyOffset.x;
        double qy = py - polyOffset.y;
        Vec2 q{qx, qy};
        for (size_t i = 0; i < n; ++i) {
            const BBox& eb = polyEdgeBoxes[i];
            if (qx < eb.minX - gap || qx > eb.maxX + gap ||
                qy < eb.minY - gap || qy > eb.maxY + gap) {
                continue;
            }
            const Vec2& a = poly[i];
            const Vec2& b = poly[(i + 1) % n];
            Vec2 ab = b - a;
            double lenSq = ab.lengthSq();
            double t = (lenSq < 1e-12) ? 0.0 : std::clamp((q - a).dot(ab) / lenSq, 0.0, 1.0);
            Vec2 d = q - (a + ab * t);
            if (d.lengthSq() < gapSq) {
                return true;
            }
        }
    }
    return false;
}

// Fast exact overlap & gap check between candidate variant placed at (posX, posY) and an already placed polygon.
bool variantConflictsWithPlaced(const OrientationVariant& cand,
                                double posX,
                                double posY,
                                const PlacedRecord& placed,
                                const Vec2& placedOffset,
                                double gap) {
    BBox cBox{posX, posY, posX + cand.width, posY + cand.height};
    double effGap = std::max(0.0, gap);
    // Inflated BBox reject
    if (cBox.maxX + effGap <= placed.bbox.minX + kNumericEps ||
        placed.bbox.maxX + effGap <= cBox.minX + kNumericEps ||
        cBox.maxY + effGap <= placed.bbox.minY + kNumericEps ||
        placed.bbox.maxY + effGap <= cBox.minY + kNumericEps) {
        return false;
    }

    Vec2 cOff{posX, posY};
    const auto& pPoly = *placed.poly;
    const auto& cPoly = cand.relCutPoly;

    // 1. Check strict polygon overlap if raw BBoxes intersect
    if (cBox.maxX > placed.bbox.minX - kNumericEps &&
        placed.bbox.maxX > cBox.minX - kNumericEps &&
        cBox.maxY > placed.bbox.minY - kNumericEps &&
        placed.bbox.maxY > cBox.minY - kNumericEps) {
        // Check edge crossings directly without allocating temporary world polygons
        size_t nc = cPoly.size();
        size_t np = pPoly.size();
        for (size_t i = 0; i < nc; ++i) {
            const BBox& ceb = cand.edgeBoxes[i];
            Vec2 a1 = cPoly[i] + cOff;
            Vec2 a2 = cPoly[(i + 1) % nc] + cOff;
            double minAx = ceb.minX + cOff.x;
            double maxAx = ceb.maxX + cOff.x;
            double minAy = ceb.minY + cOff.y;
            double maxAy = ceb.maxY + cOff.y;
            if (maxAx < placed.bbox.minX || minAx > placed.bbox.maxX ||
                maxAy < placed.bbox.minY || minAy > placed.bbox.maxY) {
                continue;
            }
            for (size_t j = 0; j < np; ++j) {
                const BBox& peb = placed.edgeBoxes[j];
                if (maxAx < peb.minX + placedOffset.x || minAx > peb.maxX + placedOffset.x ||
                    maxAy < peb.minY + placedOffset.y || minAy > peb.maxY + placedOffset.y) {
                    continue;
                }
                Vec2 b1 = pPoly[j] + placedOffset;
                Vec2 b2 = pPoly[(j + 1) % np] + placedOffset;
                auto inter = pds::geo::intersectSegments(a1, a2, b1, b2, 0.0);
                if (inter.hit) {
                    return true;
                }
            }
        }
        // Check vertex containment in both directions (handles complete containment & identical copies)
        if (!cPoly.empty()) {
            Vec2 cLocalInP = (cPoly[0] + cOff) - placedOffset;
            if (pds::geo::pointInPolygon(cLocalInP, pPoly)) return true;
            // Also check centroid inside placed
            Vec2 cc = pds::geo::polygonCentroid(cPoly) + cOff - placedOffset;
            if (pds::geo::pointInPolygon(cc, pPoly)) return true;
        }
        if (!pPoly.empty()) {
            Vec2 pLocalInC = (pPoly[0] + placedOffset) - cOff;
            if (pds::geo::pointInPolygon(pLocalInC, cPoly)) return true;
            Vec2 pc = pds::geo::polygonCentroid(pPoly) + placedOffset - cOff;
            if (pds::geo::pointInPolygon(pc, cPoly)) return true;
        }
    }

    // 2. Enforce exact minimum Euclidean gap between disjoint polygons
    if (effGap > 1e-4) {
        double safeGap = effGap - 1e-3;
        if (safeGap > 0.0) {
            double gapSq = safeGap * safeGap;
            if (anyVertexTooClose(cPoly, cOff, pPoly, placed.edgeBoxes, placedOffset, safeGap, gapSq)) {
                return true;
            }
            if (anyVertexTooClose(pPoly, placedOffset, cPoly, cand.edgeBoxes, cOff, safeGap, gapSq)) {
                return true;
            }
        }
    }
    return false;
}

// Piecewise-constant skyline profile along Y (fabric width [yMin, yMax]).
struct SkylineSeg {
    double y0 = 0.0;
    double y1 = 0.0;
    double x = 0.0; // rightmost occupied X (+gap) along [y0, y1]
};

class WidthSkyline {
public:
    WidthSkyline(double yMin, double yMax, double xStart)
        : yMin_(yMin), yMax_(yMax) {
        segs_.push_back({yMin, yMax, xStart});
    }

    double queryMaxX(double y0, double y1) const {
        double best = 0.0;
        for (const auto& s : segs_) {
            if (s.y1 <= y0 + kNumericEps) continue;
            if (s.y0 >= y1 - kNumericEps) break;
            if (s.x > best) best = s.x;
        }
        return best;
    }

    void raise(double y0, double y1, double newX) {
        if (y1 <= y0 + kNumericEps) return;
        std::vector<SkylineSeg> next;
        next.reserve(segs_.size() + 2);
        for (const auto& s : segs_) {
            if (s.y1 <= y0 + kNumericEps || s.y0 >= y1 - kNumericEps) {
                next.push_back(s);
                continue;
            }
            if (s.y0 < y0 - kNumericEps) {
                next.push_back({s.y0, y0, s.x});
            }
            double ov0 = std::max(s.y0, y0);
            double ov1 = std::min(s.y1, y1);
            next.push_back({ov0, ov1, std::max(s.x, newX)});
            if (s.y1 > y1 + kNumericEps) {
                next.push_back({y1, s.y1, s.x});
            }
        }
        // Merge adjacent segments with identical X
        segs_.clear();
        for (const auto& s : next) {
            if (s.y1 <= s.y0 + kNumericEps) continue;
            if (!segs_.empty() && std::fabs(segs_.back().x - s.x) < 1e-4 &&
                std::fabs(segs_.back().y1 - s.y0) < 1e-4) {
                segs_.back().y1 = s.y1;
            } else {
                segs_.push_back(s);
            }
        }
    }

    const std::vector<SkylineSeg>& segments() const { return segs_; }

private:
    double yMin_ = 0.0;
    double yMax_ = 0.0;
    std::vector<SkylineSeg> segs_;
};

struct CandidatePos {
    double x = 0.0;
    double y = 0.0;
    double score = 0.0;
};

struct PlacedItemState {
    PlacedRecord rec;
    Vec2 offset; // (posX, posY) in sheet coords
};

bool hasConflictAny(const OrientationVariant& cand,
                    double posX,
                    double posY,
                    const std::vector<PlacedItemState>& placed,
                    double gap) {
    double cMinX = posX;
    double cMaxX = posX + cand.width;
    double cMinY = posY;
    double cMaxY = posY + cand.height;
    for (const auto& pl : placed) {
        if (cMaxX + gap <= pl.rec.bbox.minX + kNumericEps ||
            pl.rec.bbox.maxX + gap <= cMinX + kNumericEps ||
            cMaxY + gap <= pl.rec.bbox.minY + kNumericEps ||
            pl.rec.bbox.maxY + gap <= cMinY + kNumericEps) {
            continue;
        }
        if (variantConflictsWithPlaced(cand, posX, posY, pl.rec, pl.offset, gap)) {
            return true;
        }
    }
    return false;
}

// Compute effective gap for placement (tiny positive epsilon when user sets 0 to avoid float-rounding overlaps).
inline double effectivePlacementGap(double userGapMm) {
    return (userGapMm > 0.0) ? userGapMm : 0.05;
}

FabricNestResult packSets(const std::vector<PieceLocalGeom>& geoms,
                          const FabricNestConfig& config,
                          int setsCount,
                          bool enforceMaxLength,
                          std::atomic<bool>* cancelFlag,
                          const ProgressCallback& progress,
                          int progBase = 0,
                          int progSpan = 100) {
    FabricNestResult res;
    res.fabricType = normalizedFabricName(config.fabricType);
    res.fabricWidthMm = config.fabricWidthMm;
    res.maxLengthMm = config.maxLengthMm;

    if (setsCount <= 0) {
        res.message = "套数必须大于 0";
        return res;
    }
    if (geoms.empty()) {
        res.message = "未找到该面料的裁片";
        return res;
    }
    const double margin = std::max(0.0, config.marginMm);
    const double gap = effectivePlacementGap(config.pieceGapMm);
    const double usableMinY = margin;
    const double usableMaxY = config.fabricWidthMm - margin;
    const double usableWidth = usableMaxY - usableMinY;
    const double usableMaxX = config.maxLengthMm - margin;

    if (usableWidth <= 1.0) {
        res.message = "面料幅宽扣除留白后不足以排料";
        return res;
    }
    if (enforceMaxLength && usableMaxX <= margin + 1.0) {
        res.message = "可用长度扣除留白后不足以排料";
        return res;
    }

    // Build orientation variant cache keyed by (geomIndex, mirrored)
    struct VariantPair {
        std::vector<OrientationVariant> normal;
        std::vector<OrientationVariant> mirrored;
    };
    std::vector<VariantPair> variantCache(geoms.size());
    for (size_t gi = 0; gi < geoms.size(); ++gi) {
        const auto angles = allowedAnglesForConstraint(geoms[gi].src->grainline.constraint);
        bool needMirror = geoms[gi].src->isPairMirrored;
        for (double ang : angles) {
            auto vn = buildVariant(geoms[gi], false, ang);
            if (!vn.relCutPoly.empty() && vn.height <= usableWidth + kNumericEps) {
                variantCache[gi].normal.push_back(std::move(vn));
            }
            if (needMirror) {
                auto vm = buildVariant(geoms[gi], true, ang);
                if (!vm.relCutPoly.empty() && vm.height <= usableWidth + kNumericEps) {
                    variantCache[gi].mirrored.push_back(std::move(vm));
                }
            }
        }
        if (variantCache[gi].normal.empty() || (needMirror && variantCache[gi].mirrored.empty())) {
            res.message = "裁片 [" + geoms[gi].src->name + "] 尺寸超出面料幅宽限制";
            return res;
        }
    }

    // Expand all copies for requested sets
    struct ExpandedItem {
        size_t geomIdx = 0;
        int setIndex = 1;
        int copyIndex = 1;
        bool mirrored = false;
        double area = 0.0;
        double maxSide = 0.0;
    };
    std::vector<ExpandedItem> items;
    for (int s = 1; s <= setsCount; ++s) {
        for (size_t gi = 0; gi < geoms.size(); ++gi) {
            const Piece& p = *geoms[gi].src;
            int qty = std::max(0, p.quantityPerSet);
            if (qty == 0) continue;
            int copyCounter = 1;
            const auto& v0 = variantCache[gi].normal[0];
            double maxSide = std::max(v0.width, v0.height);
            for (int q = 0; q < qty; ++q) {
                items.push_back({gi, s, copyCounter++, false, geoms[gi].cutArea, maxSide});
                if (p.isPairMirrored) {
                    items.push_back({gi, s, copyCounter++, true, geoms[gi].cutArea, maxSide});
                }
            }
        }
    }

    if (items.empty()) {
        res.message = "该面料组没有有效排料数量";
        return res;
    }

    // Sort by area descending (tie-break: maxSide desc, geomIdx, setIndex, copyIndex)
    std::stable_sort(items.begin(), items.end(), [](const ExpandedItem& a, const ExpandedItem& b) {
        if (std::fabs(a.area - b.area) > 1e-2) return a.area > b.area;
        if (std::fabs(a.maxSide - b.maxSide) > 1e-2) return a.maxSide > b.maxSide;
        if (a.geomIdx != b.geomIdx) return a.geomIdx < b.geomIdx;
        if (a.setIndex != b.setIndex) return a.setIndex < b.setIndex;
        return a.copyIndex < b.copyIndex;
    });

    WidthSkyline skyline(usableMinY, usableMaxY, margin);
    std::vector<PlacedItemState> placedStates;
    placedStates.reserve(items.size());
    res.placements.reserve(items.size());

    // Maintain deduplicated anchor Y coordinates (from placed pieces' edges)
    double currentMaxX = margin;
    double totalArea = 0.0;
    const size_t totalItems = items.size();

    std::vector<double> anchorYs;
    std::vector<CandidatePos> candidates;

    for (size_t idx = 0; idx < totalItems; ++idx) {
        if (isCancelled(cancelFlag)) {
            res.cancelled = true;
            res.success = false;
            res.message = "排料已取消";
            return res;
        }
        if (progress && (idx == 0 || idx % std::max<size_t>(1, totalItems / 20) == 0)) {
            int pct = progBase + static_cast<int>((static_cast<double>(idx) / totalItems) * progSpan);
            reportProgress(progress, pct, "正在排料 " + res.fabricType + " (" + std::to_string(idx + 1) + "/" + std::to_string(totalItems) + ")");
        }

        const auto& item = items[idx];
        const auto& geom = geoms[item.geomIdx];
        const auto& variants = item.mirrored ? variantCache[item.geomIdx].mirrored
                                             : variantCache[item.geomIdx].normal;

        bool found = false;
        size_t bestVarIdx = 0;
        double bestX = 0.0;
        double bestY = 0.0;
        double bestScore = std::numeric_limits<double>::infinity();

        for (size_t vi = 0; vi < variants.size(); ++vi) {
            const auto& var = variants[vi];
            const double w = var.width;
            const double h = var.height;
            const double maxAllowedY = usableMaxY - h;
            if (maxAllowedY < usableMinY - kNumericEps) continue;
            if (enforceMaxLength && margin + w > usableMaxX + kNumericEps) continue;

            // Gather candidate (x, y) positions:
            // 1) Skyline-based positions at skyline breakpoints & placed-piece edges
            // 2) Bottom-left anchor points directly touching already placed BBoxes (to fill interior holes!)
            candidates.clear();
            anchorYs.clear();
            anchorYs.push_back(usableMinY);
            anchorYs.push_back(std::max(usableMinY, maxAllowedY));

            for (const auto& s : skyline.segments()) {
                double yA = s.y0;
                double yB = s.y1 - h;
                if (yA >= usableMinY - kNumericEps && yA <= maxAllowedY + kNumericEps) {
                    anchorYs.push_back(std::clamp(yA, usableMinY, maxAllowedY));
                }
                if (yB >= usableMinY - kNumericEps && yB <= maxAllowedY + kNumericEps) {
                    anchorYs.push_back(std::clamp(yB, usableMinY, maxAllowedY));
                }
            }

            // Add a few uniform Y samples when placed set is small or piece is slim to help discover tight pockets
            const int ySamples = (placedStates.size() < 40) ? 12 : 6;
            if (maxAllowedY > usableMinY + 5.0) {
                for (int si = 1; si < ySamples; ++si) {
                    double yS = usableMinY + (maxAllowedY - usableMinY) * (static_cast<double>(si) / ySamples);
                    anchorYs.push_back(yS);
                }
            }

            std::sort(anchorYs.begin(), anchorYs.end());
            anchorYs.erase(std::unique(anchorYs.begin(), anchorYs.end(), [](double a, double b) {
                return std::fabs(a - b) < 1.0;
            }), anchorYs.end());

            auto pushCandidate = [&](double cx, double cy) {
                if (cx < margin - kNumericEps || cy < usableMinY - kNumericEps || cy > maxAllowedY + kNumericEps) return;
                if (cx < margin) cx = margin;
                if (cy < usableMinY) cy = usableMinY;
                if (cy > maxAllowedY) cy = maxAllowedY;
                if (enforceMaxLength && cx + w > usableMaxX + kNumericEps) return;
                double newMaxX = std::max(currentMaxX, cx + w);
                double score = newMaxX * 10000.0 + (cx + w) * 100.0 + cx * 10.0 + cy * 0.1;
                if (score >= bestScore) return;
                candidates.push_back({cx, cy, score});
            };

            // Skyline anchor points (fast, compact, almost always conflict-free)
            std::vector<CandidatePos> skylineCands;
            skylineCands.reserve(anchorYs.size());
            for (double y : anchorYs) {
                double sx = skyline.queryMaxX(y, y + h);
                if (sx < margin) sx = margin;
                if (sx < margin - kNumericEps || y < usableMinY - kNumericEps || y > maxAllowedY + kNumericEps) continue;
                double cx = std::max(margin, sx);
                double cy = std::clamp(y, usableMinY, maxAllowedY);
                if (enforceMaxLength && cx + w > usableMaxX + kNumericEps) continue;
                double newMaxX = std::max(currentMaxX, cx + w);
                double score = newMaxX * 10000.0 + (cx + w) * 100.0 + cx * 10.0 + cy * 0.1;
                skylineCands.push_back({cx, cy, score});
            }
            // Always include the guaranteed-free frontier candidate at currentMaxX + gap
            if (!placedStates.empty()) {
                double fx = currentMaxX + gap;
                if (!enforceMaxLength || fx + w <= usableMaxX + kNumericEps) {
                    double newMaxX = std::max(currentMaxX, fx + w);
                    double score = newMaxX * 10000.0 + (fx + w) * 100.0 + fx * 10.0 + usableMinY * 0.1;
                    skylineCands.push_back({fx, usableMinY, score});
                }
            }

            // Direct hole-filling anchor points around previously placed pieces
            if (!placedStates.empty()) {
                for (const auto& pl : placedStates) {
                    double rightX = pl.rec.bbox.maxX + gap;
                    double leftX = pl.rec.bbox.minX;
                    double topY = pl.rec.bbox.maxY + gap;
                    double botY = pl.rec.bbox.minY;

                    if (botY <= maxAllowedY + kNumericEps) {
                        pushCandidate(rightX, botY);
                    }
                    if (topY <= maxAllowedY + kNumericEps) {
                        pushCandidate(leftX, topY);
                        pushCandidate(margin, topY);
                    }
                    double alignTopY = pl.rec.bbox.maxY - h;
                    if (alignTopY >= usableMinY - kNumericEps && alignTopY <= maxAllowedY + kNumericEps) {
                        pushCandidate(rightX, alignTopY);
                    }
                }
            }

            auto tryCandidate = [&](double cx, double cy, bool allowCompaction) -> bool {
                if (hasConflictAny(var, cx, cy, placedStates, gap)) {
                    return false;
                }
                double fx = cx;
                double fy = cy;
                if (allowCompaction && !placedStates.empty()) {
                    // Light polygon-aware left-slide compaction: lets angled/curved pieces tuck into concave pockets!
                    if (fx > margin + 2.0) {
                        double step = std::min(fx - margin, std::max(10.0, w * 0.25));
                        while (step >= 2.0) {
                            double nx = fx - step;
                            if (nx < margin) nx = margin;
                            if (!hasConflictAny(var, nx, fy, placedStates, gap)) {
                                fx = nx;
                                if (fx <= margin + kNumericEps) break;
                            } else {
                                step *= 0.5;
                            }
                        }
                    }
                    // Light downward compaction
                    if (fy > usableMinY + 2.0) {
                        double step = std::min(fy - usableMinY, std::max(10.0, h * 0.25));
                        while (step >= 2.0) {
                            double ny = fy - step;
                            if (ny < usableMinY) ny = usableMinY;
                            if (!hasConflictAny(var, fx, ny, placedStates, gap)) {
                                fy = ny;
                                if (fy <= usableMinY + kNumericEps) break;
                            } else {
                                step *= 0.5;
                            }
                        }
                    }
                }
                double finalNewMaxX = std::max(currentMaxX, fx + w);
                double finalScore = finalNewMaxX * 10000.0 + (fx + w) * 100.0 + fx * 10.0 + fy * 0.1;
                if (finalScore < bestScore) {
                    bestScore = finalScore;
                    bestVarIdx = vi;
                    bestX = fx;
                    bestY = fy;
                    found = true;
                }
                return true;
            };

            // Pass 1: Skyline candidates (sorted by optimistic score) — establishes strong valid upper bound
            std::sort(skylineCands.begin(), skylineCands.end(), [](const CandidatePos& a, const CandidatePos& b) {
                return a.score < b.score;
            });
            for (const auto& c : skylineCands) {
                if (c.score >= bestScore) break;
                if (tryCandidate(c.x, c.y, true)) {
                    // Wait: keep checking skyline candidates only if another could beat bestScore (already checked above)
                }
            }

            // Pass 2: Hole-filling anchor candidates around placed pieces that could improve bestScore
            std::sort(candidates.begin(), candidates.end(), [](const CandidatePos& a, const CandidatePos& b) {
                return a.score < b.score;
            });
            size_t tested = 0;
            double lastX = -1e18, lastY = -1e18;
            for (const auto& c : candidates) {
                if (c.score >= bestScore) break;
                if (std::fabs(c.x - lastX) < 0.5 && std::fabs(c.y - lastY) < 0.5) continue;
                lastX = c.x;
                lastY = c.y;
                if (tryCandidate(c.x, c.y, true)) {
                    if (tested >= 4) break;
                }
                ++tested;
                if (tested > 80) break;
            }
        }

        if (!found) {
            if (enforceMaxLength) {
                res.message = "在指定长度 " + std::to_string(static_cast<int>(std::round(config.maxLengthMm))) + "mm 内无法完整排入 " + std::to_string(setsCount) + " 套";
            } else {
                res.message = "无法放置裁片 [" + geom.src->name + "]";
            }
            return res;
        }

        const auto& chosen = variants[bestVarIdx];
        PlacedItemState ps;
        ps.offset = {bestX, bestY};
        ps.rec.bbox = {bestX, bestY, bestX + chosen.width, bestY + chosen.height};
        ps.rec.poly = &chosen.relCutPoly;
        ps.rec.edgeBoxes = chosen.edgeBoxes;
        placedStates.push_back(std::move(ps));

        skyline.raise(bestY - gap * 0.5, bestY + chosen.height + gap * 0.5, bestX + chosen.width + gap);
        currentMaxX = std::max(currentMaxX, bestX + chosen.width);
        totalArea += geom.cutArea;

        PlacedPiece pp;
        pp.sourcePieceId = geom.src->id;
        pp.pieceName = geom.src->name;
        pp.fabricType = res.fabricType;
        pp.setIndex = item.setIndex;
        pp.copyIndex = item.copyIndex;
        pp.mirrored = item.mirrored;
        pp.angleDeg = chosen.angleDeg;
        pp.translation = Vec2{bestX, bestY} + chosen.shift;
        pp.transform.mirrorX = geom.src->transform.mirrorX ^ item.mirrored;
        pp.transform.setRotationDeg(chosen.angleDeg);
        pp.transform.translation = pp.translation;
        pp.worldCutPolygon.reserve(chosen.relCutPoly.size());
        for (const auto& p : chosen.relCutPoly) {
            pp.worldCutPolygon.push_back(p + Vec2{bestX, bestY});
        }
        pp.worldSewPolygon.reserve(chosen.relSewPoly.size());
        for (const auto& p : chosen.relSewPoly) {
            pp.worldSewPolygon.push_back(p + Vec2{bestX, bestY});
        }
        pp.bbox = {bestX, bestY, bestX + chosen.width, bestY + chosen.height};
        res.placements.push_back(std::move(pp));
    }

    res.placedSets = setsCount;
    res.usedLengthMm = res.placements.empty() ? 0.0 : (currentMaxX + margin);
    res.remainingLengthMm = config.maxLengthMm - res.usedLengthMm;
    res.totalPieceAreaMm2 = totalArea;
    double fabricArea = res.fabricWidthMm * res.usedLengthMm;
    if (fabricArea > 1e-6) {
        res.utilizationPercent = std::clamp((totalArea / fabricArea) * 100.0, 0.0, 100.0);
    }
    res.success = !enforceMaxLength || (res.usedLengthMm <= config.maxLengthMm + 1e-4);
    if (res.success) {
        res.message = "排料完成：" + std::to_string(res.placedSets) + " 套，共 " +
                      std::to_string(res.placements.size()) + " 片";
    } else {
        res.message = "超出最大长度限制";
    }
    return res;
}

} // namespace

std::vector<std::string> NestingEngine::listFabricTypes(const pds::geo::PatternDocument& doc) {
    std::vector<std::string> types;
    std::unordered_set<std::string> seen;
    for (const auto& p : doc.pieces) {
        if (!p.visible || p.boundary.size() < 3) continue;
        std::string fab = normalizedFabricName(p.fabricType);
        if (seen.insert(fab).second) {
            types.push_back(std::move(fab));
        }
    }
    return types;
}

FabricNestResult NestingEngine::nestFabric(const pds::geo::PatternDocument& doc,
                                           const FabricNestConfig& config,
                                           std::atomic<bool>* cancelFlag,
                                           const ProgressCallback& progress) {
    FabricNestResult out;
    out.fabricType = normalizedFabricName(config.fabricType);
    out.fabricWidthMm = config.fabricWidthMm;
    out.maxLengthMm = config.maxLengthMm;

    if (isCancelled(cancelFlag)) {
        out.cancelled = true;
        out.message = "排料已取消";
        return out;
    }

    // Gather pieces belonging to this fabric group
    std::vector<PieceLocalGeom> geoms;
    double singleSetArea = 0.0;
    for (const auto& piece : doc.pieces) {
        if (!piece.visible || piece.boundary.size() < 3) continue;
        if (normalizedFabricName(piece.fabricType) != out.fabricType) continue;
        if (piece.quantityPerSet <= 0) continue;
        PieceLocalGeom g = extractLocalGeom(piece);
        if (g.localCut.size() < 3 || g.cutArea <= 1e-4) continue;
        int mult = piece.quantityPerSet * (piece.isPairMirrored ? 2 : 1);
        singleSetArea += g.cutArea * mult;
        geoms.push_back(std::move(g));
    }

    if (geoms.empty()) {
        out.message = "面料 [" + out.fabricType + "] 下没有可排料裁片";
        return out;
    }

    if (config.mode == NestingMode::FixedSets) {
        int sets = std::max(1, config.requestedSets);
        reportProgress(progress, 0, "开始排料：" + out.fabricType + " (" + std::to_string(sets) + "套)");
        auto res = packSets(geoms, config, sets, false, cancelFlag, progress, 0, 100);
        if (!res.cancelled) {
            reportProgress(progress, 100, res.message);
        }
        return res;
    }

    // Mode: FitWithinLength — maximize integer COMPLETE sets K fitting strictly inside width x maxLengthMm
    double usableW = config.fabricWidthMm - 2.0 * std::max(0.0, config.marginMm);
    double usableL = config.maxLengthMm - 2.0 * std::max(0.0, config.marginMm);
    if (usableW <= 1.0 || usableL <= 1.0) {
        out.message = "可用面料幅宽或长度不足";
        return out;
    }

    int areaUpperBound = static_cast<int>(std::floor((usableW * usableL) / std::max(1.0, singleSetArea)));
    if (areaUpperBound < 1) {
        out.message = "可用长度不足以排入 1 整套";
        return out;
    }
    // Safety cap to avoid runaway memory if maxLengthMm is astronomically large
    areaUpperBound = std::min(areaUpperBound, 500);

    reportProgress(progress, 5, "计算最大完整套数 (理论上限 " + std::to_string(areaUpperBound) + " 套)...");

    auto best = packSets(geoms, config, 1, true, cancelFlag, nullptr);
    if (best.cancelled) return best;
    if (!best.success) {
        best.placedSets = 0;
        best.message = "在指定长度内无法排入 1 整套";
        return best;
    }

    int lo = 1;
    int hi = 2;
    while (hi <= areaUpperBound) {
        if (isCancelled(cancelFlag)) {
            best.cancelled = true;
            best.success = false;
            best.message = "排料已取消";
            return best;
        }
        reportProgress(progress, std::min(50, 10 + lo * 4),
                       "尝试完整套数：" + std::to_string(hi) + " 套...");
        auto probe = packSets(geoms, config, hi, true, cancelFlag, nullptr);
        if (probe.cancelled) return probe;
        if (probe.success) {
            lo = hi;
            best = std::move(probe);
            if (hi == areaUpperBound) break;
            hi = std::min(areaUpperBound, hi * 2);
        } else {
            break;
        }
    }

    if (hi > areaUpperBound) {
        hi = areaUpperBound + 1;
    }

    // Binary search in (lo, hi) so that lo fits and (lo + 1) does not
    int left = lo + 1;
    int right = hi - 1;
    while (left <= right) {
        if (isCancelled(cancelFlag)) {
            best.cancelled = true;
            best.success = false;
            best.message = "排料已取消";
            return best;
        }
        int mid = left + (right - left) / 2;
        reportProgress(progress, 55 + static_cast<int>(40.0 * (1.0 - double(right - left + 1) / std::max(1, hi - lo))),
                       "二分校验完整套数：" + std::to_string(mid) + " 套...");
        auto trial = packSets(geoms, config, mid, true, cancelFlag, nullptr);
        if (trial.cancelled) return trial;
        if (trial.success) {
            lo = mid;
            best = std::move(trial);
            left = mid + 1;
        } else {
            right = mid - 1;
        }
    }

    best.remainingLengthMm = std::max(0.0, config.maxLengthMm - best.usedLengthMm);
    best.message = "最大可完整排入 " + std::to_string(best.placedSets) + " 套（共 " +
                   std::to_string(best.placements.size()) + " 片，余料 " +
                   std::to_string(static_cast<int>(std::round(best.remainingLengthMm))) + "mm）";
    reportProgress(progress, 100, best.message);
    return best;
}

std::vector<FabricNestResult> NestingEngine::nestAllFabrics(const pds::geo::PatternDocument& doc,
                                                            const std::vector<FabricNestConfig>& configs,
                                                            std::atomic<bool>* cancelFlag,
                                                            const ProgressCallback& progress) {
    std::vector<FabricNestResult> results;
    results.reserve(configs.size());
    const size_t n = configs.size();
    for (size_t i = 0; i < n; ++i) {
        if (isCancelled(cancelFlag)) {
            FabricNestResult cr;
            cr.fabricType = normalizedFabricName(configs[i].fabricType);
            cr.cancelled = true;
            cr.message = "排料已取消";
            results.push_back(std::move(cr));
            break;
        }
        int base = static_cast<int>((100.0 * i) / std::max<size_t>(1, n));
        int span = static_cast<int>((100.0) / std::max<size_t>(1, n));
        ProgressCallback subCb;
        if (progress) {
            subCb = [progress, base, span](int p, const std::string& msg) {
                progress(base + (p * span) / 100, msg);
            };
        }
        results.push_back(nestFabric(doc, configs[i], cancelFlag, subCb));
    }
    return results;
}

int NestingEngine::countOverlaps(const FabricNestResult& result) {
    int overlaps = 0;
    const auto& pls = result.placements;
    const size_t n = pls.size();
    for (size_t i = 0; i < n; ++i) {
        const auto& a = pls[i].worldCutPolygon;
        if (a.size() < 3) continue;
        BBox ba = pls[i].bbox.valid() ? pls[i].bbox : pds::geo::computeBBox(a);
        for (size_t j = i + 1; j < n; ++j) {
            const auto& b = pls[j].worldCutPolygon;
            if (b.size() < 3) continue;
            BBox bb = pls[j].bbox.valid() ? pls[j].bbox : pds::geo::computeBBox(b);
            if (ba.maxX <= bb.minX + kOverlapEps || bb.maxX <= ba.minX + kOverlapEps ||
                ba.maxY <= bb.minY + kOverlapEps || bb.maxY <= ba.minY + kOverlapEps) {
                continue;
            }
            if (pds::geo::polygonsOverlap(a, b, kOverlapEps)) {
                ++overlaps;
                continue;
            }
            // Extra check for identical concave polygons where centroid may sit in a notch
            bool identical = (a.size() == b.size() &&
                              std::fabs(ba.minX - bb.minX) < kOverlapEps &&
                              std::fabs(ba.minY - bb.minY) < kOverlapEps &&
                              std::fabs(ba.maxX - bb.maxX) < kOverlapEps &&
                              std::fabs(ba.maxY - bb.maxY) < kOverlapEps);
            if (identical) {
                ++overlaps;
            }
        }
    }
    return overlaps;
}

bool NestingEngine::allWithinWidth(const FabricNestResult& result, double tolMm) {
    double tol = std::max(0.0, tolMm);
    for (const auto& p : result.placements) {
        BBox b = p.worldCutPolygon.size() >= 3 ? pds::geo::computeBBox(p.worldCutPolygon) : p.bbox;
        if (!b.valid()) return false;
        if (b.minY < -tol || b.maxY > result.fabricWidthMm + tol || b.minX < -tol) {
            return false;
        }
    }
    return true;
}

} // namespace pds::nesting
