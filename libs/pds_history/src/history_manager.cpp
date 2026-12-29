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

QJsonObject dartSpecToJson(const DartSpec& d) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(d.id));
    if (!d.name.empty()) o.insert("name", QString::fromStdString(d.name));
    o.insert("apex", vec2ToJson(d.apexLocal));
    o.insert("l1", static_cast<qint64>(d.leg1PointId));
    o.insert("l2", static_cast<qint64>(d.leg2PointId));
    o.insert("cap", static_cast<qint64>(d.capPointId));
    o.insert("inId", static_cast<qint64>(d.internalId));
    o.insert("drId", static_cast<qint64>(d.drillId));
    o.insert("dir", static_cast<int>(d.foldDir));
    o.insert("w", finiteOr(d.widthMm, 24.0));
    o.insert("d", finiteOr(d.depthMm, 90.0));
    if (d.isClosed) o.insert("closed", true);
    if (!d.hasCap) o.insert("hasCap", false);
    return o;
}

DartSpec jsonToDartSpec(const QJsonObject& o) {
    DartSpec d;
    d.id = static_cast<EntityId>(o.value("id").toInteger(0));
    d.name = o.value("name").toString().toStdString();
    d.apexLocal = jsonToVec2(o.value("apex").toObject());
    d.leg1PointId = static_cast<EntityId>(o.value("l1").toInteger(0));
    d.leg2PointId = static_cast<EntityId>(o.value("l2").toInteger(0));
    d.capPointId = static_cast<EntityId>(o.value("cap").toInteger(0));
    d.internalId = static_cast<EntityId>(o.value("inId").toInteger(0));
    d.drillId = static_cast<EntityId>(o.value("drId").toInteger(0));
    d.foldDir = static_cast<DartFoldDir>(o.value("dir").toInt(0));
    d.widthMm = finiteOr(o.value("w").toDouble(24.0), 24.0);
    d.depthMm = finiteOr(o.value("d").toDouble(90.0), 90.0);
    d.isClosed = o.value("closed").toBool(false);
    d.hasCap = o.value("hasCap").toBool(true);
    return d;
}

QJsonObject pleatSpecToJson(const PleatSpec& pl) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(pl.id));
    if (!pl.name.empty()) o.insert("name", QString::fromStdString(pl.name));
    o.insert("kind", static_cast<int>(pl.kind));
    o.insert("seg", pl.anchorSegIdx);
    o.insert("t", finiteOr(pl.anchorT, 0.5));
    o.insert("top", vec2ToJson(pl.topAnchorLocal));
    o.insert("bot", vec2ToJson(pl.bottomAnchorLocal));
    o.insert("td", finiteOr(pl.topDepthMm, 20.0));
    o.insert("bd", finiteOr(pl.bottomDepthMm, 20.0));
    o.insert("fr", pl.foldRight);
    o.insert("open", pl.isOpen);
    QJsonArray caps, ins, nts;
    for (EntityId id : pl.capPointIds) caps.append(static_cast<qint64>(id));
    for (EntityId id : pl.internalIds) ins.append(static_cast<qint64>(id));
    for (EntityId id : pl.notchIds) nts.append(static_cast<qint64>(id));
    if (!caps.isEmpty()) o.insert("caps", caps);
    if (!ins.isEmpty()) o.insert("ins", ins);
    if (!nts.isEmpty()) o.insert("nts", nts);
    return o;
}

PleatSpec jsonToPleatSpec(const QJsonObject& o) {
    PleatSpec pl;
    pl.id = static_cast<EntityId>(o.value("id").toInteger(0));
    pl.name = o.value("name").toString().toStdString();
    pl.kind = static_cast<PleatKind>(o.value("kind").toInt(0));
    pl.anchorSegIdx = o.value("seg").toInt(0);
    pl.anchorT = finiteOr(o.value("t").toDouble(0.5), 0.5);
    pl.topAnchorLocal = jsonToVec2(o.value("top").toObject());
    pl.bottomAnchorLocal = jsonToVec2(o.value("bot").toObject());
    pl.topDepthMm = finiteOr(o.value("td").toDouble(20.0), 20.0);
    pl.bottomDepthMm = finiteOr(o.value("bd").toDouble(20.0), 20.0);
    pl.foldRight = o.value("fr").toBool(true);
    pl.isOpen = o.value("open").toBool(true);
    for (const auto& v : o.value("caps").toArray()) pl.capPointIds.push_back(static_cast<EntityId>(v.toInteger(0)));
    for (const auto& v : o.value("ins").toArray()) pl.internalIds.push_back(static_cast<EntityId>(v.toInteger(0)));
    for (const auto& v : o.value("nts").toArray()) pl.notchIds.push_back(static_cast<EntityId>(v.toInteger(0)));
    return pl;
}

QJsonObject trackLineToJson(const TrackLineSnapshot& tr) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(tr.id));
    if (!tr.label.empty()) o.insert("label", QString::fromStdString(tr.label));
    o.insert("closed", tr.closed);
    QJsonArray pts;
    for (const auto& v : tr.localPolyline) {
        QJsonArray xy;
        xy.append(finiteOr(v.x));
        xy.append(finiteOr(v.y));
        pts.append(xy);
    }
    o.insert("pts", pts);
    return o;
}

TrackLineSnapshot jsonToTrackLine(const QJsonObject& o) {
    TrackLineSnapshot tr;
    tr.id = static_cast<EntityId>(o.value("id").toInteger(0));
    tr.label = o.value("label").toString().toStdString();
    tr.closed = o.value("closed").toBool(true);
    for (const auto& v : o.value("pts").toArray()) {
        if (v.isArray()) {
            const QJsonArray xy = v.toArray();
            if (xy.size() >= 2) {
                tr.localPolyline.emplace_back(finiteOr(xy[0].toDouble()), finiteOr(xy[1].toDouble()));
            }
        }
    }
    return tr;
}

QJsonObject segTargetToJson(const SegmentTarget& st) {
    QJsonObject o;
    o.insert("p", static_cast<qint64>(st.pieceId));
    o.insert("s", st.segIdx);
    if (st.reverse) o.insert("r", true);
    return o;
}

SegmentTarget jsonToSegTarget(const QJsonObject& o) {
    SegmentTarget st;
    st.pieceId = static_cast<EntityId>(o.value("p").toInteger(0));
    st.segIdx = o.value("s").toInt(-1);
    st.reverse = o.value("r").toBool(false);
    return st;
}

QJsonObject equalConstraintToJson(const EqualSegmentConstraint& c) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(c.id));
    if (!c.name.empty()) o.insert("name", QString::fromStdString(c.name));
    o.insert("tol", finiteOr(c.toleranceMm, 0.25));
    if (!c.enabled) o.insert("en", false);
    QJsonArray arr;
    for (const auto& t : c.targets) arr.append(segTargetToJson(t));
    o.insert("targets", arr);
    return o;
}

EqualSegmentConstraint jsonToEqualConstraint(const QJsonObject& o) {
    EqualSegmentConstraint c;
    c.id = static_cast<EntityId>(o.value("id").toInteger(0));
    c.name = o.value("name").toString().toStdString();
    c.toleranceMm = finiteOr(o.value("tol").toDouble(0.25), 0.25);
    c.enabled = o.value("en").toBool(true);
    for (const auto& v : o.value("targets").toArray()) {
        if (v.isObject()) c.targets.push_back(jsonToSegTarget(v.toObject()));
    }
    return c;
}

QJsonObject pointConnToJson(const PointConnectionConstraint& c) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(c.id));
    if (!c.name.empty()) o.insert("name", QString::fromStdString(c.name));
    o.insert("pA", static_cast<qint64>(c.pieceA));
    o.insert("ptA", static_cast<qint64>(c.pointA));
    o.insert("pB", static_cast<qint64>(c.pieceB));
    o.insert("ptB", static_cast<qint64>(c.pointB));
    if (c.maintainTangent) o.insert("tan", true);
    if (!c.enabled) o.insert("en", false);
    return o;
}

PointConnectionConstraint jsonToPointConn(const QJsonObject& o) {
    PointConnectionConstraint c;
    c.id = static_cast<EntityId>(o.value("id").toInteger(0));
    c.name = o.value("name").toString().toStdString();
    c.pieceA = static_cast<EntityId>(o.value("pA").toInteger(0));
    c.pointA = static_cast<EntityId>(o.value("ptA").toInteger(0));
    c.pieceB = static_cast<EntityId>(o.value("pB").toInteger(0));
    c.pointB = static_cast<EntityId>(o.value("ptB").toInteger(0));
    c.maintainTangent = o.value("tan").toBool(false);
    c.enabled = o.value("en").toBool(true);
    return c;
}

QJsonObject bookmarkToJson(const WorkspacePlacementBookmark& bm) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(bm.id));
    o.insert("name", QString::fromStdString(bm.name));
    QJsonArray arr;
    for (const auto& rec : bm.poses) {
        QJsonObject po;
        po.insert("p", static_cast<qint64>(rec.pieceId));
        po.insert("tx", finiteOr(rec.transform.translation.x));
        po.insert("ty", finiteOr(rec.transform.translation.y));
        po.insert("r", finiteOr(rec.transform.rotationRad));
        if (rec.transform.mirrorX) po.insert("mx", true);
        arr.append(po);
    }
    o.insert("poses", arr);
    return o;
}

WorkspacePlacementBookmark jsonToBookmark(const QJsonObject& o) {
    WorkspacePlacementBookmark bm;
    bm.id = static_cast<EntityId>(o.value("id").toInteger(0));
    bm.name = o.value("name").toString("默认位置").toStdString();
    for (const auto& v : o.value("poses").toArray()) {
        if (!v.isObject()) continue;
        const QJsonObject po = v.toObject();
        PiecePoseRecord rec;
        rec.pieceId = static_cast<EntityId>(po.value("p").toInteger(0));
        rec.transform.translation.x = finiteOr(po.value("tx").toDouble(0.0));
        rec.transform.translation.y = finiteOr(po.value("ty").toDouble(0.0));
        rec.transform.rotationRad = finiteOr(po.value("r").toDouble(0.0));
        rec.transform.mirrorX = po.value("mx").toBool(false);
        bm.poses.push_back(rec);
    }
    return bm;
}

QJsonObject compareGroupToJson(const CompareLengthGroup& cg) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(cg.id));
    o.insert("name", QString::fromStdString(cg.name));
    if (!cg.useSewLine) o.insert("sew", false);
    QJsonArray plusArr, minusArr;
    for (const auto& s : cg.plusSegments) plusArr.append(segTargetToJson(s));
    for (const auto& s : cg.minusSegments) minusArr.append(segTargetToJson(s));
    if (!plusArr.isEmpty()) o.insert("plus", plusArr);
    if (!minusArr.isEmpty()) o.insert("minus", minusArr);
    return o;
}

CompareLengthGroup jsonToCompareGroup(const QJsonObject& o) {
    CompareLengthGroup cg;
    cg.id = static_cast<EntityId>(o.value("id").toInteger(0));
    cg.name = o.value("name").toString("比对组 1").toStdString();
    cg.useSewLine = o.value("sew").toBool(true);
    for (const auto& v : o.value("plus").toArray()) {
        if (v.isObject()) cg.plusSegments.push_back(jsonToSegTarget(v.toObject()));
    }
    for (const auto& v : o.value("minus").toArray()) {
        if (v.isObject()) cg.minusSegments.push_back(jsonToSegTarget(v.toObject()));
    }
    return cg;
}

QJsonObject pomItemToJson(const PomMeasurementItem& pm) {
    QJsonObject o;
    o.insert("id", static_cast<qint64>(pm.id));
    if (!pm.code.empty()) o.insert("code", QString::fromStdString(pm.code));
    if (!pm.nameZh.empty()) o.insert("zh", QString::fromStdString(pm.nameZh));
    if (!pm.nameEn.empty()) o.insert("en", QString::fromStdString(pm.nameEn));
    o.insert("kind", static_cast<int>(pm.kind));
    if (!pm.segments.empty()) {
        QJsonArray arr;
        for (const auto& s : pm.segments) arr.append(segTargetToJson(s));
        o.insert("segs", arr);
    }
    if (pm.pieceA != kInvalidId) o.insert("pA", static_cast<qint64>(pm.pieceA));
    if (pm.pointA != kInvalidId) o.insert("ptA", static_cast<qint64>(pm.pointA));
    if (pm.pieceB != kInvalidId) o.insert("pB", static_cast<qint64>(pm.pieceB));
    if (pm.pointB != kInvalidId) o.insert("ptB", static_cast<qint64>(pm.pointB));
    o.insert("tgt", finiteOr(pm.targetMm, 0.0));
    o.insert("tol", finiteOr(pm.toleranceMm, 3.0));
    o.insert("meas", finiteOr(pm.measuredMm, 0.0));
    if (!pm.notes.empty()) o.insert("notes", QString::fromStdString(pm.notes));
    return o;
}

PomMeasurementItem jsonToPomItem(const QJsonObject& o) {
    PomMeasurementItem pm;
    pm.id = static_cast<EntityId>(o.value("id").toInteger(0));
    pm.code = o.value("code").toString().toStdString();
    pm.nameZh = o.value("zh").toString().toStdString();
    pm.nameEn = o.value("en").toString().toStdString();
    pm.kind = static_cast<PomKind>(o.value("kind").toInt(1));
    for (const auto& v : o.value("segs").toArray()) {
        if (v.isObject()) pm.segments.push_back(jsonToSegTarget(v.toObject()));
    }
    pm.pieceA = static_cast<EntityId>(o.value("pA").toInteger(0));
    pm.pointA = static_cast<EntityId>(o.value("ptA").toInteger(0));
    pm.pieceB = static_cast<EntityId>(o.value("pB").toInteger(0));
    pm.pointB = static_cast<EntityId>(o.value("ptB").toInteger(0));
    pm.targetMm = finiteOr(o.value("tgt").toDouble(0.0), 0.0);
    pm.toleranceMm = finiteOr(o.value("tol").toDouble(3.0), 3.0);
    pm.measuredMm = finiteOr(o.value("meas").toDouble(0.0), 0.0);
    pm.notes = o.value("notes").toString().toStdString();
    return pm;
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

    // Tier 2 fields (backward compatible)
    if (!p.darts.empty()) {
        QJsonArray arr;
        for (const auto& d : p.darts) arr.append(dartSpecToJson(d));
        o.insert("darts", arr);
    }
    if (!p.pleats.empty()) {
        QJsonArray arr;
        for (const auto& pl : p.pleats) arr.append(pleatSpecToJson(pl));
        o.insert("pleats", arr);
    }
    if (!p.trackLines.empty()) {
        QJsonArray arr;
        for (const auto& tr : p.trackLines) arr.append(trackLineToJson(tr));
        o.insert("trackLines", arr);
    }
    if (!p.inWorkspace) o.insert("inWorkspace", false);
    if (p.librarySourceId != kInvalidId) o.insert("librarySourceId", static_cast<qint64>(p.librarySourceId));
    if (std::fabs(p.seamCornerParamMm) > 1e-6) o.insert("seamCornerParamMm", finiteOr(p.seamCornerParamMm));
    if (!p.notes.empty()) o.insert("notes", QString::fromStdString(p.notes));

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

    // Tier 2 fields (safe defaults for pre-Tier2 files)
    for (const auto& v : o.value("darts").toArray()) {
        if (v.isObject()) p.darts.push_back(jsonToDartSpec(v.toObject()));
    }
    for (const auto& v : o.value("pleats").toArray()) {
        if (v.isObject()) p.pleats.push_back(jsonToPleatSpec(v.toObject()));
    }
    for (const auto& v : o.value("trackLines").toArray()) {
        if (v.isObject()) p.trackLines.push_back(jsonToTrackLine(v.toObject()));
    }
    p.inWorkspace = o.value("inWorkspace").toBool(true);
    p.librarySourceId = static_cast<EntityId>(o.value("librarySourceId").toInteger(0));
    p.seamCornerParamMm = finiteOr(o.value("seamCornerParamMm").toDouble(0.0), 0.0);
    p.notes = o.value("notes").toString().toStdString();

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
    if (!doc.equalConstraints.empty()) {
        QJsonArray arr;
        for (const auto& c : doc.equalConstraints) arr.append(equalConstraintToJson(c));
        o.insert("equalConstraints", arr);
    }
    if (!doc.pointConnections.empty()) {
        QJsonArray arr;
        for (const auto& c : doc.pointConnections) arr.append(pointConnToJson(c));
        o.insert("pointConnections", arr);
    }
    if (!doc.libraryPieces.empty()) {
        QJsonArray arr;
        for (const auto& lp : doc.libraryPieces) arr.append(pieceToJson(lp));
        o.insert("libraryPieces", arr);
    }
    if (!doc.savedPlacements.empty()) {
        QJsonArray arr;
        for (const auto& bm : doc.savedPlacements) arr.append(bookmarkToJson(bm));
        o.insert("savedPlacements", arr);
    }
    if (!doc.compareGroups.empty()) {
        QJsonArray arr;
        for (const auto& cg : doc.compareGroups) arr.append(compareGroupToJson(cg));
        o.insert("compareGroups", arr);
    }
    if (!doc.pomItems.empty()) {
        QJsonArray arr;
        for (const auto& pm : doc.pomItems) arr.append(pomItemToJson(pm));
        o.insert("pomItems", arr);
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
    for (const auto& v : o.value("equalConstraints").toArray()) {
        if (v.isObject()) doc.equalConstraints.push_back(jsonToEqualConstraint(v.toObject()));
    }
    for (const auto& v : o.value("pointConnections").toArray()) {
        if (v.isObject()) doc.pointConnections.push_back(jsonToPointConn(v.toObject()));
    }
    for (const auto& v : o.value("libraryPieces").toArray()) {
        if (v.isObject()) doc.libraryPieces.push_back(jsonToPiece(v.toObject()));
    }
    for (const auto& v : o.value("savedPlacements").toArray()) {
        if (v.isObject()) doc.savedPlacements.push_back(jsonToBookmark(v.toObject()));
    }
    for (const auto& v : o.value("compareGroups").toArray()) {
        if (v.isObject()) doc.compareGroups.push_back(jsonToCompareGroup(v.toObject()));
    }
    for (const auto& v : o.value("pomItems").toArray()) {
        if (v.isObject()) doc.pomItems.push_back(jsonToPomItem(v.toObject()));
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
    for (const auto& d : p.darts) bump(d.id);
    for (const auto& pl : p.pleats) bump(pl.id);
    for (const auto& tr : p.trackLines) bump(tr.id);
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
