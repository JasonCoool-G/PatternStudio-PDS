#include "pds_geo/geo_spatial.hpp"
#include "pds_geo/geo_math.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace pds::geo {

SpatialIndex::SpatialIndex(double cellSizeMm)
    : cellSize_(std::max(10.0, cellSizeMm)) {}

void SpatialIndex::clear() {
    pieceBoxes_.clear();
    grid_.clear();
    totalPoints_ = 0;
}

void SpatialIndex::insertBBox(size_t pieceVecIdx, const BBox& box) {
    if (!box.valid()) return;
    int64_t x0 = static_cast<int64_t>(std::floor(box.minX / cellSize_));
    int64_t x1 = static_cast<int64_t>(std::floor(box.maxX / cellSize_));
    int64_t y0 = static_cast<int64_t>(std::floor(box.minY / cellSize_));
    int64_t y1 = static_cast<int64_t>(std::floor(box.maxY / cellSize_));
    // Guard against absurdly huge boxes flooding the hash table
    if ((x1 - x0) > 64 || (y1 - y0) > 64) {
        x0 = std::max<int64_t>(x0, x0);
        x1 = std::min<int64_t>(x1, x0 + 64);
        y1 = std::min<int64_t>(y1, y0 + 64);
    }
    for (int64_t cx = x0; cx <= x1; ++cx) {
        for (int64_t cy = y0; cy <= y1; ++cy) {
            grid_[{cx, cy}].push_back(pieceVecIdx);
        }
    }
}

void SpatialIndex::rebuild(const PatternDocument& doc, bool hiddenSpace) {
    clear();
    hiddenSpace_ = hiddenSpace;
    pieceBoxes_.reserve(doc.pieces.size());
    for (size_t i = 0; i < doc.pieces.size(); ++i) {
        const auto& pc = doc.pieces[i];
        totalPoints_ += pc.boundary.size();
        for (const auto& in : pc.internals) totalPoints_ += in.points.size();
        BBox box = pieceWorldBBox(pc);
        pieceBoxes_.emplace_back(pc.id, box);
        if (pc.visible != hiddenSpace_) insertBBox(i, box);
    }
}

std::vector<size_t> SpatialIndex::queryCandidates(const BBox& rect) const {
    std::vector<size_t> result;
    if (!rect.valid()) return result;
    int64_t x0 = static_cast<int64_t>(std::floor(rect.minX / cellSize_));
    int64_t x1 = static_cast<int64_t>(std::floor(rect.maxX / cellSize_));
    int64_t y0 = static_cast<int64_t>(std::floor(rect.minY / cellSize_));
    int64_t y1 = static_cast<int64_t>(std::floor(rect.maxY / cellSize_));
    if ((x1 - x0) * (y1 - y0) > 4096) {
        result.reserve(pieceBoxes_.size());
        for (size_t i = 0; i < pieceBoxes_.size(); ++i) {
            if (pieceBoxes_[i].second.intersects(rect)) result.push_back(i);
        }
        return result;
    }
    std::unordered_set<size_t> seen;
    for (int64_t cx = x0; cx <= x1; ++cx) {
        for (int64_t cy = y0; cy <= y1; ++cy) {
            auto it = grid_.find({cx, cy});
            if (it == grid_.end()) continue;
            for (size_t idx : it->second) {
                if (seen.insert(idx).second && pieceBoxes_[idx].second.intersects(rect)) {
                    result.push_back(idx);
                }
            }
        }
    }
    return result;
}

bool SpatialIndex::pointPassesFilter(const ContourPoint& pt, uint32_t filterMask) {
    if (filterMask & FilterPoint) return true;
    if ((filterMask & FilterCurvePoint) && pt.isCurve) return true;
    if ((filterMask & FilterCornerPoint) && !pt.isCurve) return true;
    return false;
}

HitRef SpatialIndex::hitTest(const PatternDocument& doc, Vec2 worldPos, double radiusMm, uint32_t filterMask) const {
    HitRef best;
    if (filterMask == FilterNone) return best;

    BBox qBox{worldPos.x - radiusMm, worldPos.y - radiusMm, worldPos.x + radiusMm, worldPos.y + radiusMm};
    auto candidates = pieceBoxes_.empty() ? std::vector<size_t>{} : queryCandidates(qBox);
    if (pieceBoxes_.empty()) {
        for (size_t i = 0; i < doc.pieces.size(); ++i) candidates.push_back(i);
    }

    auto consider = [&](HitRef h) {
        // Priority: point/notch/drill/text slightly prioritized over segment and piece
        auto rank = [](HitKind k) {
            switch (k) {
                case HitKind::Point:
                case HitKind::Notch:
                case HitKind::DrillHole: return 0;
                case HitKind::Text:
                case HitKind::Grainline: return 1;
                case HitKind::Internal:
                case HitKind::Dart:
                case HitKind::Segment: return 2;
                case HitKind::Piece: return 3;
                default: return 4;
            }
        };
        if (best.kind == HitKind::None ||
            rank(h.kind) < rank(best.kind) ||
            (rank(h.kind) == rank(best.kind) && h.dist < best.dist)) {
            best = h;
        }
    };

    for (size_t idx : candidates) {
        if (idx >= doc.pieces.size()) continue;
        const auto& pc = doc.pieces[idx];
        if (pc.visible == hiddenSpace_) continue;

        // 1. Outer boundary points
        if (filterMask & (FilterPoint | FilterCurvePoint | FilterCornerPoint)) {
            for (size_t i = 0; i < pc.boundary.size(); ++i) {
                if (!pointPassesFilter(pc.boundary[i], filterMask)) continue;
                Vec2 wp = pc.transform.apply(pc.boundary[i].pos);
                double d = (worldPos - wp).length();
                if (d <= radiusMm) consider({HitKind::Point, pc.id, pc.boundary[i].id, static_cast<int>(i), d, wp});
            }
        }

        // 1b. Internal points (match when FilterInternalPoint OR FilterPoint is enabled)
        if (filterMask & (FilterInternalPoint | FilterPoint)) {
            for (const auto& in : pc.internals) {
                for (size_t i = 0; i < in.points.size(); ++i) {
                    const auto& cp = in.points[i];
                    // If FilterInternalPoint is paired with only curve/corner, honor it; plain FilterInternalPoint matches all internal pts
                    Vec2 wp = pc.transform.apply(cp.pos);
                    double d = (worldPos - wp).length();
                    if (d <= radiusMm) consider({HitKind::Point, pc.id, cp.id, static_cast<int>(i), d, wp});
                }
            }
        }

        // 2. Notches
        if (filterMask & FilterNotch) {
            for (const auto& nt : pc.notches) {
                Vec2 wp = pc.transform.apply(notchAnchorLocal(pc, nt));
                double d = (worldPos - wp).length();
                if (d <= radiusMm * 1.2) consider({HitKind::Notch, pc.id, nt.id, nt.segmentIndex, d, wp});
            }
        }

        // 3. Drill holes
        if (filterMask & FilterDrillHole) {
            for (const auto& h : pc.drillHoles) {
                Vec2 wp = pc.transform.apply(h.pos);
                double d = (worldPos - wp).length();
                if (d <= std::max(radiusMm, h.radiusMm)) consider({HitKind::DrillHole, pc.id, h.id, -1, d, wp});
            }
        }

        // 4. Open internal lines, Closed internal shapes, and Darts (strictly separated!)
        if (filterMask & (FilterInternal | FilterInternalClosed | FilterDart)) {
            for (const auto& in : pc.internals) {
                bool isDart = (in.kind == InternalKind::Dart);
                if (isDart) {
                    if (!(filterMask & FilterDart)) continue;
                } else if (in.closed) {
                    if (!(filterMask & FilterInternalClosed)) continue;
                } else {
                    if (!(filterMask & FilterInternal)) continue;
                }
                size_t m = in.points.size();
                size_t segs = in.closed ? m : (m > 0 ? m - 1 : 0);
                for (size_t i = 0; i < segs; ++i) {
                    Vec2 a = pc.transform.apply(in.points[i].pos);
                    Vec2 b = pc.transform.apply(in.points[(i + 1) % m].pos);
                    auto sh = pointToSegment(worldPos, a, b);
                    if (sh.dist <= radiusMm) {
                        consider({isDart ? HitKind::Dart : HitKind::Internal, pc.id, in.id, static_cast<int>(i), sh.dist, sh.closest});
                    }
                }
            }
        }

        // 5. Grainline
        if ((filterMask & FilterGrainline) && pc.grainline.visible) {
            Vec2 a = pc.transform.apply(pc.grainline.start);
            Vec2 b = pc.transform.apply(pc.grainline.end);
            auto sh = pointToSegment(worldPos, a, b);
            if (sh.dist <= radiusMm) consider({HitKind::Grainline, pc.id, pc.id, -1, sh.dist, sh.closest});
        }

        // 6. Texts
        if (filterMask & FilterText) {
            for (const auto& tx : pc.texts) {
                Vec2 wp = pc.transform.apply(tx.pos);
                double d = (worldPos - wp).length();
                if (d <= std::max(radiusMm * 1.5, tx.fontSizeMm)) consider({HitKind::Text, pc.id, tx.id, -1, d, wp});
            }
        }

        // 7. Boundary segments
        if ((filterMask & FilterSegment) && pc.boundary.size() >= 2) {
            size_t n = pc.boundary.size();
            for (size_t i = 0; i < n; ++i) {
                Vec2 a = pc.transform.apply(pc.boundary[i].pos);
                Vec2 b = pc.transform.apply(pc.boundary[(i + 1) % n].pos);
                auto sh = pointToSegment(worldPos, a, b);
                if (sh.dist <= radiusMm) consider({HitKind::Segment, pc.id, pc.id, static_cast<int>(i), sh.dist, sh.closest});
            }
        }

        // 8. Whole piece containment
        if (filterMask & FilterPiece) {
            auto worldPoly = pieceWorldSewPolygon(pc, 1.5);
            if (pointInPolygon(worldPos, worldPoly)) {
                consider({HitKind::Piece, pc.id, pc.id, -1, 0.0, worldPos});
            }
        }
    }
    return best;
}

MarqueeResult SpatialIndex::marqueeSelect(const PatternDocument& doc, const BBox& rect, bool crossingMode, uint32_t filterMask) const {
    MarqueeResult out;
    if (!rect.valid() || filterMask == FilterNone) return out;

    auto candidates = pieceBoxes_.empty() ? std::vector<size_t>{} : queryCandidates(rect);
    if (pieceBoxes_.empty()) {
        for (size_t i = 0; i < doc.pieces.size(); ++i) candidates.push_back(i);
    }

    for (size_t idx : candidates) {
        if (idx >= doc.pieces.size()) continue;
        const auto& pc = doc.pieces[idx];
        if (pc.visible == hiddenSpace_) continue;

        BBox pBox = pieceBoxes_.empty() ? pieceWorldBBox(pc) : pieceBoxes_[idx].second;
        if (filterMask & FilterPiece) {
            if (crossingMode ? pBox.intersects(rect) : rect.contains(pBox)) {
                out.pieceIds.push_back(pc.id);
            }
        }

        if (filterMask & (FilterPoint | FilterCurvePoint | FilterCornerPoint)) {
            for (const auto& cp : pc.boundary) {
                if (!pointPassesFilter(cp, filterMask)) continue;
                Vec2 wp = pc.transform.apply(cp.pos);
                if (rect.contains(wp)) out.points.emplace_back(pc.id, cp.id);
            }
        }

        // Internal points: strictly match FilterInternalPoint OR FilterPoint (all points)
        if (filterMask & (FilterInternalPoint | FilterPoint)) {
            for (const auto& in : pc.internals) {
                for (const auto& cp : in.points) {
                    Vec2 wp = pc.transform.apply(cp.pos);
                    if (rect.contains(wp)) out.points.emplace_back(pc.id, cp.id);
                }
            }
        }

        if ((filterMask & FilterSegment) && pc.boundary.size() >= 2) {
            size_t n = pc.boundary.size();
            for (size_t i = 0; i < n; ++i) {
                Vec2 a = pc.transform.apply(pc.boundary[i].pos);
                Vec2 b = pc.transform.apply(pc.boundary[(i + 1) % n].pos);
                bool hit = crossingMode ? segmentIntersectsRect(a, b, rect) : (rect.contains(a) && rect.contains(b));
                if (hit) out.segments.emplace_back(pc.id, static_cast<int>(i));
            }
        }

        if (filterMask & FilterNotch) {
            for (const auto& nt : pc.notches) {
                Vec2 wp = pc.transform.apply(notchAnchorLocal(pc, nt));
                if (rect.contains(wp)) out.notches.emplace_back(pc.id, nt.id);
            }
        }

        if (filterMask & FilterDrillHole) {
            for (const auto& h : pc.drillHoles) {
                Vec2 wp = pc.transform.apply(h.pos);
                if (rect.contains(wp)) out.drills.emplace_back(pc.id, h.id);
            }
        }

        if (filterMask & (FilterInternal | FilterInternalClosed | FilterDart)) {
            for (const auto& in : pc.internals) {
                bool isDart = (in.kind == InternalKind::Dart);
                if (isDart) {
                    if (!(filterMask & FilterDart)) continue;
                } else if (in.closed) {
                    if (!(filterMask & FilterInternalClosed)) continue;
                } else {
                    if (!(filterMask & FilterInternal)) continue;
                }
                BBox ib;
                for (const auto& cp : in.points) ib.expand(pc.transform.apply(cp.pos));
                bool hit = crossingMode ? ib.intersects(rect) : rect.contains(ib);
                if (hit) out.internals.emplace_back(pc.id, in.id);
            }
        }

        if (filterMask & FilterText) {
            for (const auto& tx : pc.texts) {
                Vec2 wp = pc.transform.apply(tx.pos);
                if (rect.contains(wp)) out.texts.emplace_back(pc.id, tx.id);
            }
        }
    }
    return out;
}

} // namespace pds::geo
