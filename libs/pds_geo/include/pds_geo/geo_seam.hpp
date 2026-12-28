#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/pattern_model.hpp"

namespace pds::geo {

// Compute secondary seam/sew outline (in piece local coordinates):
// - isCutLinePrimary == false (净样主线/外缝份): offset outward from sew line -> outer cut line
// - isCutLinePrimary == true  (毛样主线/内缝份): offset inward from cut line -> inner sew line
PDS_GEO_API std::vector<Vec2> computeSeamOutline(const Piece& piece);
PDS_GEO_API void rebuildSeamOutline(Piece& piece);
PDS_GEO_API void setPieceSeam(Piece& piece, double widthMm, CornerType corner = CornerType::Miter);
PDS_GEO_API void setSegmentSeam(Piece& piece, int segIdx, double widthMm, CornerType corner = CornerType::Miter);
PDS_GEO_API void removeSeam(Piece& piece);
// F5: Toggle inner/outer seam mode (净样外缝份 <-> 毛样内缝份) keeping current boundary vertices
PDS_GEO_API bool toggleSewCutMode(Piece& piece);
// Shift+F5: Swap actual primary boundary geometry with secondary seam outline so sew/cut stay physically put
PDS_GEO_API bool swapSewAndCutLines(Piece& piece);
PDS_GEO_API bool swapSewAndCutGeometry(Piece& piece, uint64_t& nextId);
PDS_GEO_API Vec2 projectNotchToSeam(const Piece& piece, const Notch& notch);

// Round 6: closed internal shape seam allowance & F5 inner/outer swap
PDS_GEO_API std::vector<Vec2> computeInternalSeamOutline(const InternalShape& shape);
PDS_GEO_API void rebuildInternalSeamOutline(InternalShape& shape);
PDS_GEO_API bool setInternalSeam(Piece& piece, EntityId internalId, double widthMm);
PDS_GEO_API bool removeInternalSeam(Piece& piece, EntityId internalId);
PDS_GEO_API bool toggleInternalSewCutMode(Piece& piece, EntityId internalId);

} // namespace pds::geo
