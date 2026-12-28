#include "pds_history/history_manager.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace pds::history {

namespace {

using namespace pds::geo;

std::string nowIsoUtc() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toStdString();
}

double finiteOr(double v, double fallback = 0.0) {
    return std::isfinite(v) ? v : fallback;
}

QJsonObject vec2ToJson(const Vec2& v) {
    QJsonObject o;
    o.insert("x", finiteOr(v.x));
    o.insert("y", finiteOr(v.y));
    return o;
}

Vec2 jsonToVec2(const QJsonObject& o) {
    return Vec2{finiteOr(o.value("x").toDouble(0.0)), finiteOr(o.value("y").toDouble(0.0))};
}

QJsonObject contourPointToJson(const ContourPoint& pt) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(pt.id));
    o.insert("x", finiteOr(pt.pos.x));
    o.insert("y", finiteOr(pt.pos.y));
    if (pt.isCurve) o.insert("c", true);
    if (pt.isGradeMark) o.insert("g", true);
    o.insert("s", finiteOr(pt.seamAllowance, 10.0));
    if (pt.cornerType != CornerType::Miter) o.insert("k", static_cast<int>(pt.cornerType));
    return o;
}

ContourPoint jsonToContourPoint(const QJsonObject& o) {
    ContourPoint pt;
    pt.id = static_cast<EntityId>(o.value("id").toInteger(0));
    pt.pos.x = finiteOr(o.value("x").toDouble(0.0));
    pt.pos.y = finiteOr(o.value("y").toDouble(0.0));
    pt.isCurve = o.value("c").toBool(false);
    pt.isGradeMark = o.value("g").toBool(false);
    pt.seamAllowance = finiteOr(o.value("s").toDouble(10.0), 10.0);
    pt.cornerType = static_cast<CornerType>(o.value("k").toInt(0));
    return pt;
}

QJsonObject notchToJson(const Notch& n) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(n.id));
    o.insert("seg", n.segmentIndex);
    o.insert("t", finiteOr(n.t, 0.5));
    o.insert("type", static_cast<int>(n.type));
    o.insert("d", finiteOr(n.depthMm, 4.0));
    o.insert("w", finiteOr(n.widthMm, 3.0));
    o.insert("a", finiteOr(n.angleDeg, 0.0));
    return o;
}

Notch jsonToNotch(const QJsonObject& o) {
    Notch n;
    n.id = static_cast<EntityId>(o.value("id").toInteger(0));
    n.segmentIndex = o.value("seg").toInt(0);
    n.t = finiteOr(o.value("t").toDouble(0.5), 0.5);
    n.type = static_cast<NotchType>(o.value("type").toInt(0));
    n.depthMm = finiteOr(o.value("d").toDouble(4.0), 4.0);
    n.widthMm = finiteOr(o.value("w").toDouble(3.0), 3.0);
    n.angleDeg = finiteOr(o.value("a").toDouble(0.0), 0.0);
    return n;
}

QJsonObject drillToJson(const DrillHole& h) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(h.id));
    o.insert("x", finiteOr(h.pos.x));
    o.insert("y", finiteOr(h.pos.y));
    o.insert("r", finiteOr(h.radiusMm, 1.5));
    if (!h.label.empty()) o.insert("label", QString::fromStdString(h.label));
    return o;
}

DrillHole jsonToDrill(const QJsonObject& o) {
    DrillHole h;
    h.id = static_cast<EntityId>(o.value("id").toInteger(0));
    h.pos.x = finiteOr(o.value("x").toDouble(0.0));
    h.pos.y = finiteOr(o.value("y").toDouble(0.0));
    h.radiusMm = finiteOr(o.value("r").toDouble(1.5), 1.5);
    h.label = o.value("label").toString().toStdString();
    return h;
}

QJsonObject internalToJson(const InternalShape& s) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(s.id));
    o.insert("closed", s.closed);
    o.insert("kind", static_cast<int>(s.kind));
    if (!s.name.empty()) o.insert("name", QString::fromStdString(s.name));
    o.insert("seamAllowance", finiteOr(s.seamAllowance, 0.0));
    o.insert("seamVisible", s.seamVisible);
    o.insert("isCutLinePrimary", s.isCutLinePrimary);
    QJsonArray pts;
    for (const auto& p : s.points) pts.append(contourPointToJson(p));
    o.insert("pts", pts);
    return o;
}

InternalShape jsonToInternal(const QJsonObject& o) {
    InternalShape s;
    s.id = static_cast<EntityId>(o.value("id").toInteger(0));
    s.closed = o.value("closed").toBool(false);
    s.kind = static_cast<InternalKind>(o.value("kind").toInt(0));
    s.name = o.value("name").toString().toStdString();
    s.seamAllowance = finiteOr(o.value("seamAllowance").toDouble(0.0), 0.0);
    s.seamVisible = o.value("seamVisible").toBool(false);
    s.isCutLinePrimary = o.value("isCutLinePrimary").toBool(false);
    const QJsonArray pts = o.value("pts").toArray();
    s.points.reserve(pts.size());
    for (const auto& v : pts) {
        if (v.isObject()) s.points.push_back(jsonToContourPoint(v.toObject()));
    }
    if (s.seamVisible && s.seamAllowance > 1e-4) {
        pds::geo::rebuildInternalSeamOutline(s);
    }
    return s;
}

QJsonObject textToJson(const TextAnnotation& t) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(t.id));
    o.insert("x", finiteOr(t.pos.x));
    o.insert("y", finiteOr(t.pos.y));
    o.insert("text", QString::fromStdString(t.text));
    o.insert("sz", finiteOr(t.fontSizeMm, 12.0));
    o.insert("a", finiteOr(t.angleDeg, 0.0));
    return o;
}

TextAnnotation jsonToText(const QJsonObject& o) {
    TextAnnotation t;
    t.id = static_cast<EntityId>(o.value("id").toInteger(0));
    t.pos.x = finiteOr(o.value("x").toDouble(0.0));
    t.pos.y = finiteOr(o.value("y").toDouble(0.0));
    t.text = o.value("text").toString().toStdString();
    t.fontSizeMm = finiteOr(o.value("sz").toDouble(12.0), 12.0);
    t.angleDeg = finiteOr(o.value("a").toDouble(0.0), 0.0);
    return t;
}

QJsonObject pieceToJson(const Piece& p) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(p.id));
    o.insert("name", QString::fromStdString(p.name));
    if (!p.code.empty()) o.insert("code", QString::fromStdString(p.code));
    o.insert("fabric", QString::fromStdString(p.fabricType));
    o.insert("qty", p.quantityPerSet);
    if (p.isPairMirrored) o.insert("pair", true);
    if (p.isHalfFolded) o.insert("half", true);
    if (p.halfAxisSegIndex >= 0) o.insert("halfAxis", p.halfAxisSegIndex);
    o.insert("seamVis", p.seamVisible);
    if (p.isCutLinePrimary) o.insert("cutPrimary", true);
    if (p.locked) o.insert("locked", true);
    if (!p.visible) o.insert("vis", false);

    QJsonArray bnd;
    for (const auto& pt : p.boundary) bnd.append(contourPointToJson(pt));
    o.insert("bnd", bnd);

    if (!p.cachedSeamOutline.empty()) {
        QJsonArray seam;
        for (const auto& v : p.cachedSeamOutline) {
            QJsonArray xy;
            xy.append(finiteOr(v.x));
            xy.append(finiteOr(v.y));
            seam.append(xy);
        }
        o.insert("seam", seam);
    }

    if (!p.notches.empty()) {
        QJsonArray arr;
        for (const auto& n : p.notches) arr.append(notchToJson(n));
        o.insert("notches", arr);
    }
    if (!p.drillHoles.empty()) {
        QJsonArray arr;
        for (const auto& h : p.drillHoles) arr.append(drillToJson(h));
        o.insert("drills", arr);
    }
    if (!p.internals.empty()) {
        QJsonArray arr;
        for (const auto& s : p.internals) arr.append(internalToJson(s));
        o.insert("internals", arr);
    }

    QJsonObject gl;
    gl.insert("s", vec2ToJson(p.grainline.start));
    gl.insert("e", vec2ToJson(p.grainline.end));
    gl.insert("c", static_cast<int>(p.grainline.constraint));
    gl.insert("v", p.grainline.visible);
    o.insert("grain", gl);

    if (!p.texts.empty()) {
        QJsonArray arr;
        for (const auto& t : p.texts) arr.append(textToJson(t));
        o.insert("texts", arr);
    }

    QJsonObject tf;
    tf.insert("tx", finiteOr(p.transform.translation.x));
    tf.insert("ty", finiteOr(p.transform.translation.y));
    tf.insert("r", finiteOr(p.transform.rotationRad));
    if (p.transform.mirrorX) tf.insert("mx", true);
    o.insert("tf", tf);

    return o;
}

Piece jsonToPiece(const QJsonObject& o) {
    Piece p;
    p.id = static_cast<EntityId>(o.value("id").toInteger(0));
    p.name = o.value("name").toString("未命名裁片").toStdString();
    p.code = o.value("code").toString().toStdString();
    p.fabricType = o.value("fabric").toString("主布").toStdString();
    p.quantityPerSet = o.value("qty").toInt(1);
    p.isPairMirrored = o.value("pair").toBool(false);
    p.isHalfFolded = o.value("half").toBool(false);
    p.halfAxisSegIndex = o.value("halfAxis").toInt(-1);
    p.seamVisible = o.value("seamVis").toBool(true);
    p.isCutLinePrimary = o.value("cutPrimary").toBool(false);
    p.locked = o.value("locked").toBool(false);
    p.visible = o.value("vis").toBool(true);

    const QJsonArray bnd = o.value("bnd").toArray();
    p.boundary.reserve(bnd.size());
    for (const auto& v : bnd) {
        if (v.isObject()) p.boundary.push_back(jsonToContourPoint(v.toObject()));
    }

    if (o.contains("seam")) {
        const QJsonArray seam = o.value("seam").toArray();
        p.cachedSeamOutline.reserve(seam.size());
        for (const auto& v : seam) {
            if (v.isArray()) {
                const QJsonArray xy = v.toArray();
                if (xy.size() >= 2) {
                    p.cachedSeamOutline.emplace_back(finiteOr(xy[0].toDouble()), finiteOr(xy[1].toDouble()));
                }
            }
        }
    }

    for (const auto& v : o.value("notches").toArray()) {
        if (v.isObject()) p.notches.push_back(jsonToNotch(v.toObject()));
    }
    for (const auto& v : o.value("drills").toArray()) {
        if (v.isObject()) p.drillHoles.push_back(jsonToDrill(v.toObject()));
    }
    for (const auto& v : o.value("internals").toArray()) {
        if (v.isObject()) p.internals.push_back(jsonToInternal(v.toObject()));
    }

    if (o.contains("grain")) {
        const QJsonObject gl = o.value("grain").toObject();
        p.grainline.start = jsonToVec2(gl.value("s").toObject());
        p.grainline.end = jsonToVec2(gl.value("e").toObject());
        p.grainline.constraint = static_cast<GrainConstraint>(gl.value("c").toInt(1));
        p.grainline.visible = gl.value("v").toBool(true);
    }

    for (const auto& v : o.value("texts").toArray()) {
        if (v.isObject()) p.texts.push_back(jsonToText(v.toObject()));
    }

    if (o.contains("tf")) {
        const QJsonObject tf = o.value("tf").toObject();
        p.transform.translation.x = finiteOr(tf.value("tx").toDouble(0.0));
        p.transform.translation.y = finiteOr(tf.value("ty").toDouble(0.0));
        p.transform.rotationRad = finiteOr(tf.value("r").toDouble(0.0));
        p.transform.mirrorX = tf.value("mx").toBool(false);
    }

    return p;
}

QJsonObject docToJson(const PatternDocument& doc) {
    QJsonObject o;
    o.insert("styleName", QString::fromStdString(doc.styleName));
    if (!doc.designer.empty()) o.insert("designer", QString::fromStdString(doc.designer));
    o.insert("unit", static_cast<int>(doc.unit));
    o.insert("nextId", static_cast<qint64>(doc.nextId));

    QJsonArray pieces;
    for (const auto& p : doc.pieces) pieces.append(pieceToJson(p));
    o.insert("pieces", pieces);

    if (!doc.guidelines.empty()) {
        QJsonArray guides;
        for (const auto& g : doc.guidelines) {
            QJsonObject go;
            go.insert("id", static_cast<qint64>(g.id));
            go.insert("v", g.vertical);
            go.insert("c", finiteOr(g.coordMm));
            guides.append(go);
        }
        o.insert("guidelines", guides);
    }
    if (!doc.fabricColors.empty()) {
        QJsonObject fc;
        for (const auto& [fabric, hex] : doc.fabricColors) {
            fc.insert(QString::fromStdString(fabric), QString::fromStdString(hex));
        }
        o.insert("fabricColors", fc);
    }
    return o;
}

bool jsonToDoc(const QJsonObject& o, PatternDocument& outDoc) {
    if (!o.contains("pieces") || !o.value("pieces").isArray()) {
        return false;
    }
    PatternDocument doc;
    doc.styleName = o.value("styleName").toString("新款式").toStdString();
    doc.designer = o.value("designer").toString().toStdString();
    doc.unit = static_cast<UnitMode>(o.value("unit").toInt(0));
    doc.nextId = static_cast<uint64_t>(std::max<qint64>(1, o.value("nextId").toInteger(1)));

    const QJsonArray pieces = o.value("pieces").toArray();
    doc.pieces.reserve(pieces.size());
    for (const auto& v : pieces) {
        if (!v.isObject()) return false;
        doc.pieces.push_back(jsonToPiece(v.toObject()));
    }

    for (const auto& v : o.value("guidelines").toArray()) {
        if (!v.isObject()) continue;
        const QJsonObject go = v.toObject();
        Guideline g;
        g.id = static_cast<EntityId>(go.value("id").toInteger(0));
        g.vertical = go.value("v").toBool(true);
        g.coordMm = finiteOr(go.value("c").toDouble(0.0));
        doc.guidelines.push_back(g);
    }
    if (o.value("fabricColors").isObject()) {
        const QJsonObject fc = o.value("fabricColors").toObject();
        for (auto it = fc.begin(); it != fc.end(); ++it) {
            if (it.value().isString()) {
                doc.fabricColors[it.key().toStdString()] = it.value().toString().toStdString();
            }
        }
    }

    outDoc = std::move(doc);
    return true;
}

std::vector<EntityId> uniqueIds(const std::vector<EntityId>& ids) {
    std::vector<EntityId> out;
    out.reserve(ids.size());
    std::unordered_set<EntityId> seen;
    for (EntityId id : ids) {
        if (id == kInvalidId) continue;
        if (seen.insert(id).second) out.push_back(id);
    }
    return out;
}

const Piece* findPieceLocal(const PatternDocument& doc, EntityId id) {
    for (const auto& p : doc.pieces) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

int findPieceIndexLocal(const PatternDocument& doc, EntityId id) {
    for (size_t i = 0; i < doc.pieces.size(); ++i) {
        if (doc.pieces[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

std::string serializePiecesCompact(const PatternDocument& doc,
                                   const std::vector<EntityId>& ids,
                                   std::vector<EntityId>* outPresentIds = nullptr) {
    QJsonArray arr;
    if (outPresentIds) outPresentIds->clear();
    for (EntityId id : ids) {
        const Piece* p = findPieceLocal(doc, id);
        if (p) {
            arr.append(pieceToJson(*p));
            if (outPresentIds) outPresentIds->push_back(id);
        }
    }
    return QJsonDocument(arr).toJson(QJsonDocument::Compact).toStdString();
}

void bumpNextIdFromPiece(PatternDocument& doc, const Piece& p) {
    auto bump = [&](EntityId id) {
        if (id >= doc.nextId) doc.nextId = id + 1;
    };
    bump(p.id);
    for (const auto& pt : p.boundary) bump(pt.id);
    for (const auto& n : p.notches) bump(n.id);
    for (const auto& h : p.drillHoles) bump(h.id);
    for (const auto& s : p.internals) {
        bump(s.id);
        for (const auto& pt : s.points) bump(pt.id);
    }
    for (const auto& t : p.texts) bump(t.id);
}

void applyPiecesDelta(PatternDocument& doc,
                      const std::string& piecesJson,
                      const std::vector<EntityId>& idsToRemove) {
    if (!idsToRemove.empty()) {
        std::unordered_set<EntityId> rem(idsToRemove.begin(), idsToRemove.end());
        doc.pieces.erase(
            std::remove_if(doc.pieces.begin(), doc.pieces.end(),
                           [&](const Piece& p) { return rem.count(p.id) > 0; }),
            doc.pieces.end());
    }
    if (piecesJson.empty()) return;
    QJsonParseError err;
    const QJsonDocument jdoc = QJsonDocument::fromJson(QByteArray::fromStdString(piecesJson), &err);
    if (err.error != QJsonParseError::NoError || !jdoc.isArray()) return;
    const QJsonArray arr = jdoc.array();
    for (const auto& v : arr) {
        if (!v.isObject()) continue;
        Piece restored = jsonToPiece(v.toObject());
        bumpNextIdFromPiece(doc, restored);
        int idx = findPieceIndexLocal(doc, restored.id);
        if (idx >= 0) {
            doc.pieces[static_cast<size_t>(idx)] = std::move(restored);
        } else {
            doc.pieces.push_back(std::move(restored));
        }
    }
}

QJsonObject entryToJson(const HistoryEntry& e) {
    QJsonObject o;
    o.insert("seq", static_cast<qint64>(e.seqId));
    o.insert("ts", QString::fromStdString(e.timestampIso));
    o.insert("tool", QString::fromStdString(e.toolId));
    o.insert("sum", QString::fromStdString(e.summaryZh));
    o.insert("full", e.isFullSnapshot);
    o.insert("before", QString::fromStdString(e.beforeJson));
    o.insert("after", QString::fromStdString(e.afterJson));

    QJsonArray aff;
    for (EntityId id : e.affectedPieceIds) aff.append(static_cast<qint64>(id));
    o.insert("aff", aff);

    if (!e.removedBeforeIds.empty()) {
        QJsonArray arr;
        for (EntityId id : e.removedBeforeIds) arr.append(static_cast<qint64>(id));
        o.insert("remB", arr);
    }
    if (!e.addedAfterIds.empty()) {
        QJsonArray arr;
        for (EntityId id : e.addedAfterIds) arr.append(static_cast<qint64>(id));
        o.insert("addA", arr);
    }
    return o;
}

bool jsonToEntry(const QJsonObject& o, HistoryEntry& out) {
    if (!o.contains("before") || !o.contains("after")) return false;
    HistoryEntry e;
    e.seqId = static_cast<uint64_t>(o.value("seq").toInteger(0));
    e.timestampIso = o.value("ts").toString().toStdString();
    e.toolId = o.value("tool").toString().toStdString();
    e.summaryZh = o.value("sum").toString().toStdString();
    e.isFullSnapshot = o.value("full").toBool(false);
    e.beforeJson = o.value("before").toString().toStdString();
    e.afterJson = o.value("after").toString().toStdString();
    for (const auto& v : o.value("aff").toArray()) {
        e.affectedPieceIds.push_back(static_cast<EntityId>(v.toInteger(0)));
    }
    for (const auto& v : o.value("remB").toArray()) {
        e.removedBeforeIds.push_back(static_cast<EntityId>(v.toInteger(0)));
    }
    for (const auto& v : o.value("addA").toArray()) {
        e.addedAfterIds.push_back(static_cast<EntityId>(v.toInteger(0)));
    }
    out = std::move(e);
    return true;
}

QJsonObject branchToJson(const HistoryBranch& b) {
    QJsonObject o;
    o.insert("name", QString::fromStdString(b.branchName));
    o.insert("ts", QString::fromStdString(b.timestampIso));
    o.insert("from", static_cast<qint64>(b.forkedFromCursor));
    QJsonArray arr;
    for (const auto& e : b.entries) arr.append(entryToJson(e));
    o.insert("entries", arr);
    return o;
}

bool jsonToBranch(const QJsonObject& o, HistoryBranch& out) {
    HistoryBranch b;
    b.branchName = o.value("name").toString().toStdString();
    b.timestampIso = o.value("ts").toString().toStdString();
    b.forkedFromCursor = static_cast<size_t>(std::max<qint64>(0, o.value("from").toInteger(0)));
    for (const auto& v : o.value("entries").toArray()) {
        if (!v.isObject()) return false;
        HistoryEntry e;
        if (!jsonToEntry(v.toObject(), e)) return false;
        b.entries.push_back(std::move(e));
    }
    out = std::move(b);
    return true;
}

double directedHausdorff(const std::vector<Vec2>& src, const std::vector<Vec2>& dst) {
    if (src.empty() || dst.empty()) return 0.0;
    double maxDist = 0.0;
    const size_t n = dst.size();
    for (const Vec2& p : src) {
        double best = std::numeric_limits<double>::infinity();
        if (n == 1) {
            best = (p - dst[0]).length();
        } else {
            for (size_t i = 0; i < n; ++i) {
                const Vec2& a = dst[i];
                const Vec2& b = dst[(i + 1) % n];
                best = std::min(best, pointToSegment(p, a, b).dist);
            }
        }
        if (std::isfinite(best)) maxDist = std::max(maxDist, best);
    }
    return maxDist;
}

} // namespace

HistoryManager::HistoryManager() = default;

void HistoryManager::reset(const PatternDocument& initialDoc, const std::string& /*initialSummary*/) {
    baseSnapshot_ = initialDoc;
    currentDoc_ = initialDoc;
    entries_.clear();
    archivedBranches_.clear();
    cursor_ = 0;
    nextSeqId_ = 1;
    dirty_ = false;
    coalescing_ = false;
    coalesceKey_.clear();
    coalesceToolId_.clear();
    coalesceSummary_.clear();
    coalesceIds_.clear();
    coalesceBeforeJson_.clear();
}

void HistoryManager::archiveFutureIfBranched() {
    if (cursor_ >= entries_.size()) return;
    HistoryBranch branch;
    branch.branchName = "分支 " + std::to_string(archivedBranches_.size() + 1);
    branch.timestampIso = nowIsoUtc();
    branch.forkedFromCursor = cursor_;
    branch.entries.reserve(entries_.size() - cursor_);
    for (size_t i = cursor_; i < entries_.size(); ++i) {
        branch.entries.push_back(std::move(entries_[i]));
    }
    archivedBranches_.push_back(std::move(branch));
    entries_.resize(cursor_);
}

bool HistoryManager::executeMutation(const std::string& toolId,
                                     const std::string& summaryZh,
                                     const std::vector<EntityId>& affectedPieceIds,
                                     const std::function<bool(PatternDocument&)>& mutator) {
    if (coalescing_) {
        endCoalesce(true);
    }
    const std::vector<EntityId> ids = uniqueIds(affectedPieceIds);
    if (ids.empty()) {
        return executeFullMutation(toolId, summaryZh, mutator);
    }

    std::vector<EntityId> beforePresent;
    const std::string beforeJson = serializePiecesCompact(currentDoc_, ids, &beforePresent);

    if (!mutator(currentDoc_)) {
        return false;
    }

    std::vector<EntityId> afterPresent;
    const std::string afterJson = serializePiecesCompact(currentDoc_, ids, &afterPresent);

    std::unordered_set<EntityId> beforeSet(beforePresent.begin(), beforePresent.end());
    std::unordered_set<EntityId> afterSet(afterPresent.begin(), afterPresent.end());

    std::vector<EntityId> removedBeforeIds;
    std::vector<EntityId> addedAfterIds;
    for (EntityId id : beforePresent) {
        if (afterSet.count(id) == 0) removedBeforeIds.push_back(id);
    }
    for (EntityId id : afterPresent) {
        if (beforeSet.count(id) == 0) addedAfterIds.push_back(id);
    }

    if (beforeJson == afterJson && removedBeforeIds.empty() && addedAfterIds.empty()) {
        return false;
    }

    archiveFutureIfBranched();

    HistoryEntry e;
    e.seqId = nextSeqId_++;
    e.timestampIso = nowIsoUtc();
    e.toolId = toolId;
    e.summaryZh = summaryZh;
    e.affectedPieceIds = ids;
    e.isFullSnapshot = false;
    e.beforeJson = beforeJson;
    e.afterJson = afterJson;
    e.removedBeforeIds = std::move(removedBeforeIds);
    e.addedAfterIds = std::move(addedAfterIds);

    entries_.push_back(std::move(e));
    cursor_ = entries_.size();
    dirty_ = true;
    return true;
}

bool HistoryManager::executeFullMutation(const std::string& toolId,
                                         const std::string& summaryZh,
                                         const std::function<bool(PatternDocument&)>& mutator) {
    if (coalescing_) {
        endCoalesce(true);
    }
    const std::string beforeJson = serializeDocumentJson(currentDoc_);
    if (!mutator(currentDoc_)) {
        return false;
    }
    const std::string afterJson = serializeDocumentJson(currentDoc_);
    if (beforeJson == afterJson) {
        return false;
    }

    archiveFutureIfBranched();

    HistoryEntry e;
    e.seqId = nextSeqId_++;
    e.timestampIso = nowIsoUtc();
    e.toolId = toolId;
    e.summaryZh = summaryZh;
    e.isFullSnapshot = true;
    e.beforeJson = beforeJson;
    e.afterJson = afterJson;

    entries_.push_back(std::move(e));
    cursor_ = entries_.size();
    dirty_ = true;
    return true;
}

void HistoryManager::beginCoalesce(const std::string& mergeKey,
                                   const std::string& toolId,
                                   const std::string& summaryZh,
                                   const std::vector<EntityId>& affectedPieceIds) {
    if (coalescing_) {
        if (coalesceKey_ == mergeKey) {
            // Merge any newly affected piece IDs? Keep original snapshot intact.
            return;
        }
        endCoalesce(true);
    }
    coalescing_ = true;
    coalesceKey_ = mergeKey;
    coalesceToolId_ = toolId;
    coalesceSummary_ = summaryZh;
    coalesceIds_ = uniqueIds(affectedPieceIds);
    if (coalesceIds_.empty()) {
        coalesceBeforeJson_ = serializeDocumentJson(currentDoc_);
    } else {
        coalesceBeforeJson_ = serializePiecesCompact(currentDoc_, coalesceIds_);
    }
}

void HistoryManager::updateCoalesced(const std::function<void(PatternDocument&)>& mutator) {
    if (!coalescing_ || !mutator) return;
    mutator(currentDoc_);
}

void HistoryManager::endCoalesce(bool commit) {
    if (!coalescing_) return;

    const std::string toolId = std::move(coalesceToolId_);
    const std::string summary = std::move(coalesceSummary_);
    const std::vector<EntityId> ids = std::move(coalesceIds_);
    const std::string beforeJson = std::move(coalesceBeforeJson_);
    coalescing_ = false;
    coalesceKey_.clear();

    if (ids.empty()) {
        if (!commit) {
            PatternDocument restored;
            if (deserializeDocumentJson(beforeJson, restored)) {
                currentDoc_ = std::move(restored);
            }
            return;
        }
        const std::string afterJson = serializeDocumentJson(currentDoc_);
        if (afterJson == beforeJson) return;
        archiveFutureIfBranched();
        HistoryEntry e;
        e.seqId = nextSeqId_++;
        e.timestampIso = nowIsoUtc();
        e.toolId = toolId;
        e.summaryZh = summary;
        e.isFullSnapshot = true;
        e.beforeJson = beforeJson;
        e.afterJson = afterJson;
        entries_.push_back(std::move(e));
        cursor_ = entries_.size();
        dirty_ = true;
        return;
    }

    if (!commit) {
        applyPiecesDelta(currentDoc_, beforeJson, {});
        return;
    }

    std::vector<EntityId> afterPresent;
    const std::string afterJson = serializePiecesCompact(currentDoc_, ids, &afterPresent);

    std::unordered_set<EntityId> beforeSet;
    {
        QJsonParseError err;
        QJsonDocument jdoc = QJsonDocument::fromJson(QByteArray::fromStdString(beforeJson), &err);
        if (err.error == QJsonParseError::NoError && jdoc.isArray()) {
            for (const auto& v : jdoc.array()) {
                if (v.isObject()) {
                    beforeSet.insert(static_cast<EntityId>(v.toObject().value("id").toInteger(0)));
                }
            }
        }
    }
    std::unordered_set<EntityId> afterSet(afterPresent.begin(), afterPresent.end());

    std::vector<EntityId> removedBeforeIds;
    std::vector<EntityId> addedAfterIds;
    for (EntityId id : beforeSet) {
        if (afterSet.count(id) == 0) removedBeforeIds.push_back(id);
    }
    for (EntityId id : afterPresent) {
        if (beforeSet.count(id) == 0) addedAfterIds.push_back(id);
    }

    if (afterJson == beforeJson && removedBeforeIds.empty() && addedAfterIds.empty()) {
        return;
    }

    archiveFutureIfBranched();

    HistoryEntry e;
    e.seqId = nextSeqId_++;
    e.timestampIso = nowIsoUtc();
    e.toolId = toolId;
    e.summaryZh = summary;
    e.affectedPieceIds = ids;
    e.isFullSnapshot = false;
    e.beforeJson = beforeJson;
    e.afterJson = afterJson;
    e.removedBeforeIds = std::move(removedBeforeIds);
    e.addedAfterIds = std::move(addedAfterIds);

    entries_.push_back(std::move(e));
    cursor_ = entries_.size();
    dirty_ = true;
}

void HistoryManager::applyEntryForward(const HistoryEntry& e) {
    if (e.isFullSnapshot) {
        PatternDocument restored;
        if (deserializeDocumentJson(e.afterJson, restored)) {
            currentDoc_ = std::move(restored);
        }
    } else {
        applyPiecesDelta(currentDoc_, e.afterJson, e.removedBeforeIds);
    }
}

void HistoryManager::applyEntryBackward(const HistoryEntry& e) {
    if (e.isFullSnapshot) {
        PatternDocument restored;
        if (deserializeDocumentJson(e.beforeJson, restored)) {
            currentDoc_ = std::move(restored);
        }
    } else {
        applyPiecesDelta(currentDoc_, e.beforeJson, e.addedAfterIds);
    }
}

bool HistoryManager::undo() {
    if (coalescing_) endCoalesce(true);
    if (!canUndo()) return false;
    --cursor_;
    applyEntryBackward(entries_[cursor_]);
    dirty_ = true;
    return true;
}

bool HistoryManager::redo() {
    if (coalescing_) endCoalesce(true);
    if (!canRedo()) return false;
    applyEntryForward(entries_[cursor_]);
    ++cursor_;
    dirty_ = true;
    return true;
}

bool HistoryManager::jumpTo(size_t targetCursor) {
    if (coalescing_) endCoalesce(true);
    if (targetCursor > entries_.size()) return false;
    if (targetCursor == cursor_) return true;
    while (cursor_ > targetCursor) {
        --cursor_;
        applyEntryBackward(entries_[cursor_]);
    }
    while (cursor_ < targetCursor) {
        applyEntryForward(entries_[cursor_]);
        ++cursor_;
    }
    dirty_ = true;
    return true;
}

std::vector<PieceDiff> HistoryManager::computeOriginalDiff() const {
    std::vector<PieceDiff> diffs;
    std::unordered_map<EntityId, const Piece*> baseMap;
    std::unordered_map<EntityId, const Piece*> currMap;
    baseMap.reserve(baseSnapshot_.pieces.size());
    currMap.reserve(currentDoc_.pieces.size());

    for (const auto& p : baseSnapshot_.pieces) baseMap[p.id] = &p;
    for (const auto& p : currentDoc_.pieces) currMap[p.id] = &p;

    for (const auto& base : baseSnapshot_.pieces) {
        PieceDiff d;
        d.pieceId = base.id;
        d.pieceName = base.name;
        d.originalWorldPoly = pieceWorldCutPolygon(base);
        auto it = currMap.find(base.id);
        if (it == currMap.end()) {
            d.isDeleted = true;
            d.maxDisplacementMm = 0.0;
        } else {
            const Piece& curr = *it->second;
            d.pieceName = curr.name;
            d.currentWorldPoly = pieceWorldCutPolygon(curr);
            const double d1 = directedHausdorff(d.originalWorldPoly, d.currentWorldPoly);
            const double d2 = directedHausdorff(d.currentWorldPoly, d.originalWorldPoly);
            d.maxDisplacementMm = std::max(d1, d2);
        }
        diffs.push_back(std::move(d));
    }

    for (const auto& curr : currentDoc_.pieces) {
        if (baseMap.count(curr.id) == 0) {
            PieceDiff d;
            d.pieceId = curr.id;
            d.pieceName = curr.name;
            d.currentWorldPoly = pieceWorldCutPolygon(curr);
            d.isNew = true;
            d.maxDisplacementMm = 0.0;
            diffs.push_back(std::move(d));
        }
    }

    return diffs;
}

double HistoryManager::maxOriginalDeviationMm() const {
    double maxDev = 0.0;
    for (const auto& d : computeOriginalDiff()) {
        if (!d.isNew && !d.isDeleted) {
            maxDev = std::max(maxDev, d.maxDisplacementMm);
        }
    }
    return maxDev;
}

std::string HistoryManager::serializeDocumentJson(const PatternDocument& doc) {
    return QJsonDocument(docToJson(doc)).toJson(QJsonDocument::Compact).toStdString();
}

bool HistoryManager::deserializeDocumentJson(const std::string& json,
                                             PatternDocument& outDoc,
                                             std::string* outError) {
    QJsonParseError err;
    const QJsonDocument jdoc = QJsonDocument::fromJson(QByteArray::fromStdString(json), &err);
    if (err.error != QJsonParseError::NoError) {
        if (outError) *outError = std::string("JSON parse error: ") + err.errorString().toStdString();
        return false;
    }
    if (!jdoc.isObject()) {
        if (outError) *outError = "Document JSON root must be an object";
        return false;
    }
    if (!jsonToDoc(jdoc.object(), outDoc)) {
        if (outError) *outError = "Invalid PatternDocument JSON structure";
        return false;
    }
    return true;
}

std::string HistoryManager::exportStateJson(const std::string& nestingConfigJson) const {
    QJsonObject root;
    root.insert("version", 1);
    root.insert("baseSnapshot", docToJson(baseSnapshot_));
    root.insert("currentDoc", docToJson(currentDoc_));
    root.insert("cursor", static_cast<qint64>(cursor_));
    root.insert("nextSeqId", static_cast<qint64>(nextSeqId_));

    QJsonArray entriesArr;
    for (const auto& e : entries_) entriesArr.append(entryToJson(e));
    root.insert("entries", entriesArr);

    QJsonArray branchArr;
    for (const auto& b : archivedBranches_) branchArr.append(branchToJson(b));
    root.insert("archivedBranches", branchArr);

    if (!nestingConfigJson.empty()) {
        root.insert("nestingConfig", QString::fromStdString(nestingConfigJson));
    }

    return QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString();
}

bool HistoryManager::importStateJson(const std::string& json,
                                     std::string* outNestingConfigJson,
                                     std::string* outError) {
    QJsonParseError err;
    const QJsonDocument jdoc = QJsonDocument::fromJson(QByteArray::fromStdString(json), &err);
    if (err.error != QJsonParseError::NoError || !jdoc.isObject()) {
        if (outError) *outError = "Invalid project state JSON";
        return false;
    }
    const QJsonObject root = jdoc.object();
    if (!root.contains("version") || root.value("version").toInt(0) != 1) {
        if (outError) *outError = "Unsupported project state version";
        return false;
    }

    PatternDocument baseDoc;
    PatternDocument currDoc;
    if (!root.value("baseSnapshot").isObject() || !jsonToDoc(root.value("baseSnapshot").toObject(), baseDoc)) {
        if (outError) *outError = "Corrupt baseSnapshot in project state";
        return false;
    }
    if (!root.value("currentDoc").isObject() || !jsonToDoc(root.value("currentDoc").toObject(), currDoc)) {
        if (outError) *outError = "Corrupt currentDoc in project state";
        return false;
    }

    std::vector<HistoryEntry> entries;
    if (!root.value("entries").isArray()) {
        if (outError) *outError = "Missing entries array in project state";
        return false;
    }
    for (const auto& v : root.value("entries").toArray()) {
        if (!v.isObject()) {
            if (outError) *outError = "Invalid history entry object";
            return false;
        }
        HistoryEntry e;
        if (!jsonToEntry(v.toObject(), e)) {
            if (outError) *outError = "Corrupt history entry fields";
            return false;
        }
        entries.push_back(std::move(e));
    }

    std::vector<HistoryBranch> branches;
    for (const auto& v : root.value("archivedBranches").toArray()) {
        if (!v.isObject()) {
            if (outError) *outError = "Invalid archived branch object";
            return false;
        }
        HistoryBranch b;
        if (!jsonToBranch(v.toObject(), b)) {
            if (outError) *outError = "Corrupt archived branch fields";
            return false;
        }
        branches.push_back(std::move(b));
    }

    const qint64 rawCursor = root.value("cursor").toInteger(static_cast<qint64>(entries.size()));
    if (rawCursor < 0 || static_cast<size_t>(rawCursor) > entries.size()) {
        if (outError) *outError = "History cursor out of range";
        return false;
    }

    baseSnapshot_ = std::move(baseDoc);
    currentDoc_ = std::move(currDoc);
    entries_ = std::move(entries);
    archivedBranches_ = std::move(branches);
    cursor_ = static_cast<size_t>(rawCursor);
    nextSeqId_ = static_cast<uint64_t>(std::max<qint64>(1, root.value("nextSeqId").toInteger(1)));
    for (const auto& e : entries_) {
        if (e.seqId >= nextSeqId_) nextSeqId_ = e.seqId + 1;
    }
    dirty_ = false;
    coalescing_ = false;

    if (outNestingConfigJson) {
        *outNestingConfigJson = root.value("nestingConfig").toString().toStdString();
    }
    return true;
}

} // namespace pds::history
