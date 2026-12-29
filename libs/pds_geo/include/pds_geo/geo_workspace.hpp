#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>
#include <utility>
#include <vector>

namespace pds::geo {

struct PieceNameAudit {
    std::vector<EntityId> emptyNameIds;
    std::vector<std::pair<std::string, std::vector<EntityId>>> duplicateNames;
    bool ok() const { return emptyNameIds.empty() && duplicateNames.empty(); }
};

PDS_GEO_API void syncInitialLibrary(PatternDocument& doc);
PDS_GEO_API bool replaceLibraryFromWorkspace(PatternDocument& doc, EntityId pieceId, bool removeFromWorkspace = false);
PDS_GEO_API bool refreshLibraryFromWorkspace(PatternDocument& doc, EntityId pieceId);
PDS_GEO_API bool revertWorkspaceFromLibrary(PatternDocument& doc, EntityId pieceId);
PDS_GEO_API EntityId saveWorkspaceAsNewLibraryPiece(PatternDocument& doc, EntityId pieceId, const std::string& newName = "");
PDS_GEO_API bool separatePieceFromLibrary(PatternDocument& doc, EntityId pieceId); // F9
PDS_GEO_API bool swapWorkspaceWithLibraryPiece(PatternDocument& doc, EntityId workspacePieceId, EntityId libraryPieceId);
PDS_GEO_API int moveAllLibraryToWorkspace(PatternDocument& doc);
PDS_GEO_API bool togglePieceInWorkspace(PatternDocument& doc, EntityId pieceId, bool inWorkspace);
PDS_GEO_API EntityId savePlacementBookmark(PatternDocument& doc, const std::string& name = "默认位置");
PDS_GEO_API bool restorePlacementBookmark(PatternDocument& doc, EntityId bookmarkId = kInvalidId);
PDS_GEO_API int spreadWorkspacePieces(PatternDocument& doc, double extraGapMm = 60.0);
PDS_GEO_API int gatherWorkspacePieces(PatternDocument& doc, double gapMm = 15.0);
PDS_GEO_API PieceNameAudit verifyPieceNames(const PatternDocument& doc);
PDS_GEO_API int removeNumericPrefixes(PatternDocument& doc);
PDS_GEO_API bool optimizeInternalCuttingOrder(Piece& piece);

} // namespace pds::geo
