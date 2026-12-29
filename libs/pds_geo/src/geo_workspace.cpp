#include "pds_geo/geo_workspace.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <unordered_set>

namespace pds::geo {

namespace {

Piece* findLibraryPiece(PatternDocument& doc, EntityId libId) {
    if (libId == kInvalidId) return nullptr;
    for (auto& lp : doc.libraryPieces) {
        if (lp.id == libId) return &lp;
    }
    return nullptr;
}

void copyPieceContentPreservingLink(const Piece& src, Piece& dst) {
    const EntityId keepId = dst.id;
    const Transform2D keepTf = dst.transform;
    const bool keepInWs = dst.inWorkspace;
    const EntityId keepLibSrc = dst.librarySourceId;

    dst = src;
    dst.id = keepId;
    dst.transform = keepTf;
    dst.inWorkspace = keepInWs;
    dst.librarySourceId = keepLibSrc;
    if (dst.seamVisible) {
        rebuildSeamOutline(dst);
    }
}

std::string trimWhitespace(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string stripNumericPrefixOne(const std::string& name) {
    size_t i = 0;
    while (i < name.size() && std::isspace(static_cast<unsigned char>(name[i]))) ++i;
    size_t numStart = i;
    while (i < name.size() && std::isdigit(static_cast<unsigned char>(name[i]))) ++i;
    if (i == numStart) return name; // No leading digits

    // Require either a separator (_, -, ., space) or digits followed by non-digit name
    size_t afterDigits = i;
    while (i < name.size() && (name[i] == '_' || name[i] == '-' || name[i] == '.' ||
                               name[i] == ')' || std::isspace(static_cast<unsigned char>(name[i])))) {
        ++i;
    }
    if (i == afterDigits && i >= name.size()) return name;
    std::string rest = trimWhitespace(name.substr(i));
    if (rest.empty()) return name; // Never erase the entire piece name
    return rest;
}

Vec2 internalEntryPoint(const InternalShape& s) {
    return s.points.empty() ? Vec2{} : s.points.front().pos;
}

Vec2 internalExitPoint(const InternalShape& s) {
    if (s.points.empty()) return {};
    return s.closed ? s.points.front().pos : s.points.back().pos;
}

} // namespace

void syncInitialLibrary(PatternDocument& doc) {
    for (auto& ws : doc.pieces) {
        if (ws.librarySourceId != kInvalidId && findLibraryPiece(doc, ws.librarySourceId) != nullptr) {
            continue;
        }
        Piece lib = ws;
        lib.id = doc.allocId();
        lib.librarySourceId = kInvalidId;
        lib.inWorkspace = false;
        ws.librarySourceId = lib.id;
        doc.libraryPieces.push_back(std::move(lib));
    }
}

bool replaceLibraryFromWorkspace(PatternDocument& doc, EntityId pieceId, bool removeFromWorkspace) {
    Piece* ws = doc.findPiece(pieceId);
    if (!ws) return false;

    Piece* lib = findLibraryPiece(doc, ws->librarySourceId);
    if (!lib) {
        Piece created = *ws;
        created.id = doc.allocId();
        created.librarySourceId = kInvalidId;
        created.inWorkspace = false;
        ws->librarySourceId = created.id;
        doc.libraryPieces.push_back(std::move(created));
    } else {
        const EntityId libId = lib->id;
        *lib = *ws;
        lib->id = libId;
        lib->librarySourceId = kInvalidId;
        lib->inWorkspace = false;
    }

    if (removeFromWorkspace) {
        ws->inWorkspace = false;
    }
    return true;
}

bool refreshLibraryFromWorkspace(PatternDocument& doc, EntityId pieceId) {
    return replaceLibraryFromWorkspace(doc, pieceId, false);
}

bool revertWorkspaceFromLibrary(PatternDocument& doc, EntityId pieceId) {
    Piece* ws = doc.findPiece(pieceId);
    if (!ws || ws->librarySourceId == kInvalidId) return false;
    const Piece* lib = findLibraryPiece(doc, ws->librarySourceId);
    if (!lib) return false;
    copyPieceContentPreservingLink(*lib, *ws);
    return true;
}

EntityId saveWorkspaceAsNewLibraryPiece(PatternDocument& doc, EntityId pieceId, const std::string& newName) {
    Piece* ws = doc.findPiece(pieceId);
    if (!ws) return kInvalidId;

    Piece lib = *ws;
    lib.id = doc.allocId();
    lib.name = newName.empty() ? (ws->name + "_副本") : newName;
    lib.librarySourceId = kInvalidId;
    lib.inWorkspace = false;
    ws->librarySourceId = lib.id;
    doc.libraryPieces.push_back(std::move(lib));
    return doc.libraryPieces.back().id;
}

bool separatePieceFromLibrary(PatternDocument& doc, EntityId pieceId) {
    Piece* ws = doc.findPiece(pieceId);
    if (!ws) return false;
    ws->librarySourceId = kInvalidId;
    return true;
}

bool swapWorkspaceWithLibraryPiece(PatternDocument& doc, EntityId workspacePieceId, EntityId libraryPieceId) {
    Piece* ws = doc.findPiece(workspacePieceId);
    Piece* lib = findLibraryPiece(doc, libraryPieceId);
    if (!ws || !lib) return false;

    const EntityId wsId = ws->id;
    const Transform2D wsTf = ws->transform;
    const EntityId libId = lib->id;

    Piece oldWs = *ws;
    Piece oldLib = *lib;

    *ws = std::move(oldLib);
    ws->id = wsId;
    ws->transform = wsTf;
    ws->inWorkspace = true;
    ws->visible = true;
    ws->librarySourceId = libId;
    if (ws->seamVisible) rebuildSeamOutline(*ws);

    *lib = std::move(oldWs);
    lib->id = libId;
    lib->inWorkspace = false;
    lib->librarySourceId = kInvalidId;
    if (lib->seamVisible) rebuildSeamOutline(*lib);

    return true;
}

int moveAllLibraryToWorkspace(PatternDocument& doc) {
    int count = 0;
    std::unordered_set<EntityId> activeLibIds;

    for (auto& ws : doc.pieces) {
        if (!ws.inWorkspace) {
            ws.inWorkspace = true;
            ws.visible = true;
            ++count;
        }
        if (ws.librarySourceId != kInvalidId) {
            activeLibIds.insert(ws.librarySourceId);
        }
    }

    // Place any library pieces not currently represented in workspace
    BBox wsBox = documentWorldBBox(doc);
    double nextX = wsBox.valid() ? (wsBox.maxX + 40.0) : 0.0;
    double baseY = wsBox.valid() ? wsBox.minY : 0.0;

    for (const auto& lib : doc.libraryPieces) {
        if (activeLibIds.count(lib.id) > 0) continue;
        Piece clone = lib;
        clone.id = doc.allocId();
        clone.librarySourceId = lib.id;
        clone.inWorkspace = true;
        clone.visible = true;
        BBox lb = pieceWorldBBox(clone);
        if (lb.valid()) {
            clone.transform.translation.x += (nextX - lb.minX);
            clone.transform.translation.y += (baseY - lb.minY);
            nextX += lb.width() + 40.0;
        }
        if (clone.seamVisible) rebuildSeamOutline(clone);
        doc.pieces.push_back(std::move(clone));
        ++count;
    }
    return count;
}

bool togglePieceInWorkspace(PatternDocument& doc, EntityId pieceId, bool inWorkspace) {
    if (Piece* ws = doc.findPiece(pieceId)) {
        ws->inWorkspace = inWorkspace;
        if (inWorkspace) ws->visible = true;
        return true;
    }
    if (inWorkspace) {
        if (Piece* lib = findLibraryPiece(doc, pieceId)) {
            // Check if a piece linked to this library piece already exists
            for (auto& ws : doc.pieces) {
                if (ws.librarySourceId == lib->id) {
                    ws.inWorkspace = true;
                    ws.visible = true;
                    return true;
                }
            }
            Piece clone = *lib;
            clone.id = doc.allocId();
            clone.librarySourceId = lib->id;
            clone.inWorkspace = true;
            clone.visible = true;
            if (clone.seamVisible) rebuildSeamOutline(clone);
            doc.pieces.push_back(std::move(clone));
            return true;
        }
    }
    return false;
}

EntityId savePlacementBookmark(PatternDocument& doc, const std::string& name) {
    WorkspacePlacementBookmark bm;
    bm.id = doc.allocId();
    bm.name = name.empty() ? ("位置书签 " + std::to_string(doc.savedPlacements.size() + 1)) : name;
    bm.poses.reserve(doc.pieces.size());
    for (const auto& p : doc.pieces) {
        bm.poses.push_back({p.id, p.transform});
    }
    doc.savedPlacements.push_back(std::move(bm));
    return doc.savedPlacements.back().id;
}

bool restorePlacementBookmark(PatternDocument& doc, EntityId bookmarkId) {
    if (doc.savedPlacements.empty()) return false;
    const WorkspacePlacementBookmark* bm = nullptr;
    if (bookmarkId == kInvalidId) {
        bm = &doc.savedPlacements.back();
    } else {
        for (const auto& item : doc.savedPlacements) {
            if (item.id == bookmarkId) { bm = &item; break; }
        }
    }
    if (!bm) return false;
    bool any = false;
    for (const auto& rec : bm->poses) {
        if (Piece* p = doc.findPiece(rec.pieceId)) {
            p->transform = rec.transform;
            any = true;
        }
    }
    return any;
}

int spreadWorkspacePieces(PatternDocument& doc, double extraGapMm) {
    const double gap = std::max(10.0, extraGapMm);
    std::vector<size_t> active;
    Vec2 groupCenter{0.0, 0.0};
    for (size_t i = 0; i < doc.pieces.size(); ++i) {
        const auto& p = doc.pieces[i];
        if (!p.visible || !p.inWorkspace) continue;
        BBox bb = pieceWorldBBox(p);
        if (!bb.valid()) continue;
        active.push_back(i);
        groupCenter += bb.center();
    }
    if (active.size() < 2) return 0;
    groupCenter = groupCenter / static_cast<double>(active.size());

    // Step 1: gentle radial expansion away from group centroid
    for (size_t idx : active) {
        BBox bb = pieceWorldBBox(doc.pieces[idx]);
        Vec2 offset = bb.center() - groupCenter;
        if (offset.lengthSq() > 1e-4) {
            doc.pieces[idx].transform.translation += offset.normalized() * (gap * 0.5);
        }
    }

    // Step 2: iterative pairwise AABB overlap resolution guaranteeing >= gap clearance
    for (int iter = 0; iter < 24; ++iter) {
        bool anyOverlap = false;
        for (size_t a = 0; a < active.size(); ++a) {
            for (size_t b = a + 1; b < active.size(); ++b) {
                Piece& pA = doc.pieces[active[a]];
                Piece& pB = doc.pieces[active[b]];
                BBox bA = pieceWorldBBox(pA);
                BBox bB = pieceWorldBBox(pB);
                double ox = std::min(bA.maxX, bB.maxX) - std::max(bA.minX, bB.minX) + gap;
                double oy = std::min(bA.maxY, bB.maxY) - std::max(bA.minY, bB.minY) + gap;
                if (ox > 0.0 && oy > 0.0) {
                    anyOverlap = true;
                    Vec2 cA = bA.center();
                    Vec2 cB = bB.center();
                    if (ox <= oy) {
                        double dir = (cB.x >= cA.x) ? 1.0 : -1.0;
                        pA.transform.translation.x -= dir * (ox * 0.5 + 0.5);
                        pB.transform.translation.x += dir * (ox * 0.5 + 0.5);
                    } else {
                        double dir = (cB.y >= cA.y) ? 1.0 : -1.0;
                        pA.transform.translation.y -= dir * (oy * 0.5 + 0.5);
                        pB.transform.translation.y += dir * (oy * 0.5 + 0.5);
                    }
                }
            }
        }
        if (!anyOverlap) break;
    }

    return static_cast<int>(active.size());
}

int gatherWorkspacePieces(PatternDocument& doc, double gapMm) {
    const double gap = std::max(2.0, gapMm);
    std::vector<size_t> active;
    double totalArea = 0.0;
    for (size_t i = 0; i < doc.pieces.size(); ++i) {
        const auto& p = doc.pieces[i];
        if (!p.visible || !p.inWorkspace) continue;
        BBox bb = pieceWorldBBox(p);
        if (!bb.valid()) continue;
        active.push_back(i);
        totalArea += (bb.width() + gap) * (bb.height() + gap);
    }
    if (active.empty()) return 0;

    // Sort tallest first for compact shelf packing
    std::sort(active.begin(), active.end(), [&](size_t a, size_t b) {
        return pieceWorldBBox(doc.pieces[a]).height() > pieceWorldBBox(doc.pieces[b]).height();
    });

    const double targetRowW = std::max(600.0, std::sqrt(totalArea) * 1.45);
    double curX = 0.0;
    double curY = 0.0;
    double rowH = 0.0;

    for (size_t idx : active) {
        Piece& pc = doc.pieces[idx];
        BBox bb = pieceWorldBBox(pc);
        double pw = bb.width();
        double ph = bb.height();
        if (curX > 0.0 && curX + pw > targetRowW) {
            curX = 0.0;
            curY += rowH + gap;
            rowH = 0.0;
        }
        pc.transform.translation += Vec2{curX - bb.minX, curY - bb.minY};
        curX += pw + gap;
        rowH = std::max(rowH, ph);
    }
    return static_cast<int>(active.size());
}

PieceNameAudit verifyPieceNames(const PatternDocument& doc) {
    PieceNameAudit audit;
    std::map<std::string, std::vector<EntityId>> buckets;
    for (const auto& p : doc.pieces) {
        std::string trimmed = trimWhitespace(p.name);
        if (trimmed.empty()) {
            audit.emptyNameIds.push_back(p.id);
        } else {
            buckets[trimmed].push_back(p.id);
        }
    }
    for (auto& [name, ids] : buckets) {
        if (ids.size() >= 2) {
            audit.duplicateNames.emplace_back(name, std::move(ids));
        }
    }
    return audit;
}

int removeNumericPrefixes(PatternDocument& doc) {
    int renamed = 0;
    auto stripList = [&](std::vector<Piece>& list) {
        for (auto& p : list) {
            std::string cleaned = stripNumericPrefixOne(p.name);
            if (cleaned != p.name) {
                p.name = std::move(cleaned);
                ++renamed;
            }
        }
    };
    stripList(doc.pieces);
    stripList(doc.libraryPieces);
    return renamed;
}

bool optimizeInternalCuttingOrder(Piece& piece) {
    if (piece.internals.size() < 2 && piece.drillHoles.size() < 2) return false;
    BBox bb = pieceLocalBBox(piece);
    Vec2 origin = bb.valid() ? Vec2{bb.minX, bb.minY} : Vec2{0.0, 0.0};

    // 1. Optimize internal shapes cutting order via Nearest-Neighbor + orientation reversal for open lines
    if (piece.internals.size() >= 2) {
        const size_t n = piece.internals.size();
        std::vector<bool> used(n, false);
        std::vector<InternalShape> ordered;
        ordered.reserve(n);

        Vec2 pen = origin;
        for (size_t step = 0; step < n; ++step) {
            size_t bestIdx = n;
            bool bestRev = false;
            double bestDist = std::numeric_limits<double>::infinity();

            for (size_t i = 0; i < n; ++i) {
                if (used[i]) continue;
                const auto& sh = piece.internals[i];
                double dStart = (internalEntryPoint(sh) - pen).length();
                if (dStart < bestDist) {
                    bestDist = dStart;
                    bestIdx = i;
                    bestRev = false;
                }
                if (!sh.closed && sh.points.size() >= 2) {
                    double dEnd = (sh.points.back().pos - pen).length();
                    if (dEnd < bestDist) {
                        bestDist = dEnd;
                        bestIdx = i;
                        bestRev = true;
                    }
                }
            }
            if (bestIdx >= n) break;
            used[bestIdx] = true;
            InternalShape chosen = std::move(piece.internals[bestIdx]);
            if (bestRev && !chosen.closed) {
                std::reverse(chosen.points.begin(), chosen.points.end());
            }
            pen = internalExitPoint(chosen);
            ordered.push_back(std::move(chosen));
        }
        piece.internals = std::move(ordered);
    }

    // 2. Optimize drill holes cutting order via Nearest-Neighbor + 2-opt TSP refinement
    if (piece.drillHoles.size() >= 2) {
        const size_t m = piece.drillHoles.size();
        std::vector<bool> used(m, false);
        std::vector<DrillHole> ordered;
        ordered.reserve(m);
        Vec2 pen = origin;
        for (size_t step = 0; step < m; ++step) {
            size_t bestIdx = m;
            double bestDist = std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < m; ++i) {
                if (used[i]) continue;
                double d = (piece.drillHoles[i].pos - pen).length();
                if (d < bestDist) {
                    bestDist = d;
                    bestIdx = i;
                }
            }
            if (bestIdx >= m) break;
            used[bestIdx] = true;
            pen = piece.drillHoles[bestIdx].pos;
            ordered.push_back(piece.drillHoles[bestIdx]);
        }

        // 2-opt local improvement on open drill path
        if (ordered.size() >= 4) {
            bool improved = true;
            int guard = 0;
            while (improved && guard < 32) {
                improved = false;
                ++guard;
                for (size_t i = 0; i + 2 < ordered.size(); ++i) {
                    for (size_t k = i + 2; k < ordered.size(); ++k) {
                        double cur = (ordered[i].pos - ordered[i + 1].pos).length();
                        double alt = (ordered[i].pos - ordered[k].pos).length();
                        if (k + 1 < ordered.size()) {
                            cur += (ordered[k].pos - ordered[k + 1].pos).length();
                            alt += (ordered[i + 1].pos - ordered[k + 1].pos).length();
                        }
                        if (alt + 1e-4 < cur) {
                            std::reverse(ordered.begin() + static_cast<ptrdiff_t>(i + 1),
                                         ordered.begin() + static_cast<ptrdiff_t>(k + 1));
                            improved = true;
                        }
                    }
                }
            }
        }
        piece.drillHoles = std::move(ordered);
    }

    return true;
}

} // namespace pds::geo
