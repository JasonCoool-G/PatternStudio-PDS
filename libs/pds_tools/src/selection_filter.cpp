#include "pds_tools/selection_filter.hpp"

namespace pds::tools {

SelectionFilter::SelectionFilter()
    : mask_(pds::geo::FilterAll) {}

void SelectionFilter::setEnabled(pds::geo::FilterFlag flag, bool on) {
    if (on) {
        mask_ |= static_cast<uint32_t>(flag);
    } else {
        mask_ &= ~static_cast<uint32_t>(flag);
    }
}

void SelectionFilter::toggle(pds::geo::FilterFlag flag) {
    mask_ ^= static_cast<uint32_t>(flag);
}

void SelectionFilter::applyPreset(FilterPreset preset) {
    using namespace pds::geo;
    switch (preset) {
        case FilterPreset::All:
            mask_ = FilterAll;
            break;
        case FilterPreset::PointsOnly:
            mask_ = FilterPoint | FilterCurvePoint | FilterCornerPoint | FilterInternalPoint;
            break;
        case FilterPreset::InternalsOnly:
            mask_ = FilterInternal | FilterInternalClosed | FilterInternalPoint |
                    FilterNotch | FilterDrillHole | FilterDart | FilterGrainline | FilterText;
            break;
        case FilterPreset::PiecesOnly:
            mask_ = FilterPiece;
            break;
        case FilterPreset::CurvePointsOnly:
            mask_ = FilterCurvePoint;
            break;
        case FilterPreset::CornerPointsOnly:
            mask_ = FilterCornerPoint;
            break;
        case FilterPreset::InternalPointsOnly:
            mask_ = FilterInternalPoint;
            break;
        case FilterPreset::InternalLinesOnly:
            mask_ = FilterInternal;
            break;
        case FilterPreset::InternalClosedOnly:
            mask_ = FilterInternalClosed;
            break;
    }
}

void SelectionState::clear() {
    pieceIds.clear();
    points.clear();
    segments.clear();
    notches.clear();
    drills.clear();
    internals.clear();
    texts.clear();
}

bool SelectionState::empty() const {
    return pieceIds.empty() && points.empty() && segments.empty() &&
           notches.empty() && drills.empty() && internals.empty() && texts.empty();
}

size_t SelectionState::totalCount() const {
    return pieceIds.size() + points.size() + segments.size() +
           notches.size() + drills.size() + internals.size() + texts.size();
}

std::vector<pds::geo::EntityId> SelectionState::pointIdsForPiece(pds::geo::EntityId pieceId) const {
    std::vector<pds::geo::EntityId> out;
    for (const auto& pr : points) {
        if (pr.pieceId == pieceId) {
            out.push_back(pr.pointId);
        }
    }
    return out;
}

void SelectionState::applyHit(const pds::geo::HitRef& hit, bool shiftAdd, bool ctrlSub) {
    using pds::geo::HitKind;
    if (!shiftAdd && !ctrlSub) {
        clear();
    }
    if (hit.kind == HitKind::None) {
        return;
    }

    auto toggleSet = [&](auto& container, const auto& val) {
        if (ctrlSub) {
            container.erase(val);
        } else {
            container.insert(val);
        }
    };

    switch (hit.kind) {
        case HitKind::Point:
            toggleSet(points, PointRef{hit.pieceId, hit.entityId});
            break;
        case HitKind::Segment:
            toggleSet(segments, SegmentRef{hit.pieceId, hit.index});
            break;
        case HitKind::Notch:
            toggleSet(notches, std::make_pair(hit.pieceId, hit.entityId));
            break;
        case HitKind::DrillHole:
            toggleSet(drills, std::make_pair(hit.pieceId, hit.entityId));
            break;
        case HitKind::Internal:
        case HitKind::Dart:
            toggleSet(internals, std::make_pair(hit.pieceId, hit.entityId));
            break;
        case HitKind::Text:
            toggleSet(texts, std::make_pair(hit.pieceId, hit.entityId));
            break;
        case HitKind::Piece:
        case HitKind::Grainline:
            toggleSet(pieceIds, hit.pieceId);
            break;
        case HitKind::None:
            break;
    }
}

void SelectionState::applyMarquee(const pds::geo::MarqueeResult& mq, bool shiftAdd, bool ctrlSub) {
    if (!shiftAdd && !ctrlSub) {
        clear();
    }

    auto applyVec = [&](auto& container, const auto& vec, auto conv) {
        for (const auto& item : vec) {
            auto val = conv(item);
            if (ctrlSub) {
                container.erase(val);
            } else {
                container.insert(val);
            }
        }
    };

    applyVec(pieceIds, mq.pieceIds, [](pds::geo::EntityId id) { return id; });
    applyVec(points, mq.points, [](const auto& p) { return PointRef{p.first, p.second}; });
    applyVec(segments, mq.segments, [](const auto& s) { return SegmentRef{s.first, s.second}; });
    applyVec(notches, mq.notches, [](const auto& p) { return p; });
    applyVec(drills, mq.drills, [](const auto& p) { return p; });
    applyVec(internals, mq.internals, [](const auto& p) { return p; });
    applyVec(texts, mq.texts, [](const auto& p) { return p; });
}

} // namespace pds::tools
