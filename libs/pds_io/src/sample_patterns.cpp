#include "pds_io/sample_patterns.hpp"
#include "pds_geo/geo_seam.hpp"

#include <cmath>
#include <vector>

namespace pds::io {

namespace {

using namespace pds::geo;

struct PtDef {
    double x;
    double y;
    bool curve = false;
    double seam = 10.0;
};

Piece buildPiece(uint64_t& nextId,
                 const std::string& name,
                 const std::string& code,
                 const std::string& fabric,
                 int qty,
                 bool pairMirrored,
                 const std::vector<PtDef>& pts,
                 Vec2 grainStart,
                 Vec2 grainEnd,
                 GrainConstraint grainConstraint,
                 Vec2 worldPos) {
    Piece p;
    p.id = nextId++;
    p.name = name;
    p.code = code;
    p.fabricType = fabric;
    p.quantityPerSet = qty;
    p.isPairMirrored = pairMirrored;
    p.seamVisible = false;
    p.boundary.reserve(pts.size());
    for (const auto& d : pts) {
        ContourPoint cp;
        cp.id = nextId++;
        cp.pos = {d.x, d.y};
        cp.isCurve = d.curve;
        cp.seamAllowance = d.seam;
        if (d.seam > 1e-4) p.seamVisible = true;
        cp.cornerType = CornerType::Miter;
        p.boundary.push_back(cp);
    }
    p.grainline.start = grainStart;
    p.grainline.end = grainEnd;
    p.grainline.constraint = grainConstraint;
    p.grainline.visible = true;
    p.transform.translation = worldPos;
    ensureCCWWinding(p);
    rebuildSeamOutline(p);
    return p;
}

void addInternalPolyline(Piece& p, uint64_t& nextId, const std::string& name,
                         InternalKind kind, bool closed, const std::vector<Vec2>& pts) {
    InternalShape s;
    s.id = nextId++;
    s.name = name;
    s.kind = kind;
    s.closed = closed;
    for (const auto& pt : pts) {
        ContourPoint cp;
        cp.id = nextId++;
        cp.pos = pt;
        cp.seamAllowance = 0.0;
        s.points.push_back(cp);
    }
    p.internals.push_back(std::move(s));
}

void addNotchQuick(Piece& p, uint64_t& nextId, int segIdx, double t, NotchType type = NotchType::Slit) {
    Notch n;
    n.id = nextId++;
    n.segmentIndex = segIdx;
    n.t = t;
    n.type = type;
    n.depthMm = 4.0;
    n.widthMm = 3.0;
    p.notches.push_back(n);
}

void addDrillQuick(Piece& p, uint64_t& nextId, Vec2 pos, double r, const std::string& label) {
    DrillHole h;
    h.id = nextId++;
    h.pos = pos;
    h.radiusMm = r;
    h.label = label;
    p.drillHoles.push_back(std::move(h));
}

PatternDocument makeBodiceBlock() {
    PatternDocument doc;
    doc.styleName = "女装原型上衣 (Bodice Block)";
    doc.designer = "PatternStudio";
    doc.unit = UnitMode::Mm;

    // 1. Front Bodice (主布, qty 1)
    Piece front = buildPiece(
        doc.nextId, "前片", "BD-F", "主布", 1, false,
        {
            {0, 0, false, 15},        // hem CF
            {230, 0, false, 15},      // hem side
            {238, 195, true, 12},     // underarm side seam
            {215, 250, true, 10},     // armhole mid
            {188, 325, true, 10},     // armhole upper
            {182, 378, false, 10},    // shoulder tip
            {75, 408, false, 10},     // neck shoulder
            {42, 355, true, 10},      // neckline curve
            {0, 328, true, 10}        // CF neck
        },
        {95, 70}, {95, 290}, GrainConstraint::Allow0And180, {60, 60});
    addInternalPolyline(front, doc.nextId, "腰省", InternalKind::Dart, true,
                        {{95, 0}, {82, 130}, {95, 200}, {108, 130}});
    addInternalPolyline(front, doc.nextId, "胸省", InternalKind::Dart, true,
                        {{235, 165}, {122, 205}, {233, 192}});
    addInternalPolyline(front, doc.nextId, "胸围线", InternalKind::Reference, false,
                        {{0, 195}, {238, 195}});
    addDrillQuick(front, doc.nextId, {122, 205}, 1.8, "BP");
    addNotchQuick(front, doc.nextId, 1, 0.5, NotchType::Slit);
    addNotchQuick(front, doc.nextId, 3, 0.45, NotchType::VNotch);
    doc.pieces.push_back(std::move(front));

    // 2. Back Bodice (主布, qty 1)
    Piece back = buildPiece(
        doc.nextId, "后片", "BD-B", "主布", 1, false,
        {
            {0, 0, false, 15},        // hem CB
            {215, 0, false, 15},      // hem side
            {220, 195, true, 12},     // underarm
            {195, 265, true, 10},     // back armhole curve
            {180, 385, false, 10},    // shoulder tip
            {78, 412, false, 10},     // neck shoulder
            {38, 396, true, 10},      // back neckline curve
            {0, 390, false, 15}       // CB neck
        },
        {100, 70}, {100, 310}, GrainConstraint::Allow0And180, {360, 60});
    addInternalPolyline(back, doc.nextId, "后腰省", InternalKind::Dart, true,
                        {{100, 0}, {88, 140}, {100, 215}, {112, 140}});
    addInternalPolyline(back, doc.nextId, "背宽线", InternalKind::Reference, false,
                        {{0, 290}, {190, 290}});
    addNotchQuick(back, doc.nextId, 2, 0.45, NotchType::VNotch);
    addNotchQuick(back, doc.nextId, 2, 0.55, NotchType::VNotch);
    doc.pieces.push_back(std::move(back));

    // 3. Sleeve (主布, qty 1, pair mirrored)
    Piece sleeve = buildPiece(
        doc.nextId, "袖片", "BD-S", "主布", 1, true,
        {
            {45, 0, false, 20},
            {255, 0, false, 20},
            {295, 280, false, 10},
            {250, 340, true, 10},
            {195, 415, true, 10},
            {150, 442, true, 10},
            {105, 412, true, 10},
            {52, 338, true, 10},
            {5, 280, false, 10}
        },
        {150, 50}, {150, 380}, GrainConstraint::Lock0, {650, 60});
    addInternalPolyline(sleeve, doc.nextId, "袖中线", InternalKind::Reference, false,
                        {{150, 0}, {150, 442}});
    addNotchQuick(sleeve, doc.nextId, 3, 0.5, NotchType::VNotch);
    addNotchQuick(sleeve, doc.nextId, 5, 0.0, NotchType::TNotch);
    addNotchQuick(sleeve, doc.nextId, 6, 0.5, NotchType::Slit);
    doc.pieces.push_back(std::move(sleeve));

    // 4. Front Facing (粘合衬, qty 1)
    Piece fFacing = buildPiece(
        doc.nextId, "前领贴边", "BD-FF", "粘合衬", 1, false,
        {
            {0, 0, false, 10},
            {42, 10, true, 10},
            {105, 78, false, 10},
            {75, 108, false, 10},
            {35, 60, true, 10},
            {0, 40, false, 10}
        },
        {45, 25}, {45, 75}, GrainConstraint::Allow0And180, {60, 540});
    doc.pieces.push_back(std::move(fFacing));

    // 5. Back Facing (粘合衬, qty 1)
    Piece bFacing = buildPiece(
        doc.nextId, "后领贴边", "BD-BF", "粘合衬", 1, false,
        {
            {0, 0, false, 10},
            {45, 4, true, 10},
            {108, 28, false, 10},
            {82, 56, false, 10},
            {38, 40, true, 10},
            {0, 34, false, 10}
        },
        {48, 12}, {48, 36}, GrainConstraint::Allow0And180, {250, 540});
    doc.pieces.push_back(std::move(bFacing));

    ensureValidIds(doc);
    return doc;
}

PatternDocument makeClassicShirt() {
    PatternDocument doc;
    doc.styleName = "男装经典衬衫 (Classic Shirt)";
    doc.designer = "PatternStudio";
    doc.unit = UnitMode::Mm;

    // Row 1: Main body pieces
    // 1. Front Panel (主布, pair L/R)
    Piece front = buildPiece(
        doc.nextId, "前片", "SH-FR", "主布", 1, true,
        {
            {0, 0, false, 15},
            {195, 20, true, 15},
            {265, 38, true, 12},
            {268, 445, false, 12},
            {238, 515, true, 10},
            {210, 622, false, 10},
            {85, 675, false, 10},
            {45, 625, true, 10},
            {0, 598, false, 10}
        },
        {130, 120}, {130, 520}, GrainConstraint::Allow0And180, {40, 40});
    addInternalPolyline(front, doc.nextId, "门襟折线", InternalKind::PleatLine, false,
                        {{22, 0}, {22, 598}});
    addInternalPolyline(front, doc.nextId, "胸袋贴位", InternalKind::Cutout, true,
                        {{125, 315}, {215, 315}, {215, 425}, {125, 425}});
    {
        auto& pocketCutout = front.internals.back();
        pocketCutout.seamAllowance = 8.0;
        pocketCutout.seamVisible = true;
        pocketCutout.isCutLinePrimary = false;
        rebuildInternalSeamOutline(pocketCutout);
    }
    addDrillQuick(front, doc.nextId, {125, 425}, 1.5, "PKT-L");
    addDrillQuick(front, doc.nextId, {215, 425}, 1.5, "PKT-R");
    addNotchQuick(front, doc.nextId, 4, 0.5, NotchType::Slit);
    addNotchQuick(front, doc.nextId, 6, 0.5, NotchType::VNotch);
    doc.pieces.push_back(std::move(front));

    // 2. Back Panel (主布, qty 1)
    Piece back = buildPiece(
        doc.nextId, "后片", "SH-BK", "主布", 1, false,
        {
            {0, 0, false, 15},
            {210, 22, true, 15},
            {280, 42, true, 12},
            {280, 445, false, 12},
            {252, 535, true, 10},
            {220, 575, false, 10},
            {0, 575, false, 10}
        },
        {135, 110}, {135, 490}, GrainConstraint::Allow0And180, {380, 40});
    addInternalPolyline(back, doc.nextId, "后背褶", InternalKind::PleatLine, false,
                        {{28, 490}, {28, 575}});
    addNotchQuick(back, doc.nextId, 6, 0.25, NotchType::VNotch);
    doc.pieces.push_back(std::move(back));

    // 3. Long Sleeve (主布, pair L/R)
    Piece sleeve = buildPiece(
        doc.nextId, "长袖", "SH-SL", "主布", 1, true,
        {
            {55, 0, false, 12},
            {275, 0, false, 12},
            {345, 455, false, 12},
            {290, 505, true, 10},
            {220, 558, true, 10},
            {168, 572, true, 10},
            {115, 555, true, 10},
            {48, 502, true, 10},
            {0, 455, false, 12}
        },
        {168, 80}, {168, 490}, GrainConstraint::Lock0, {730, 40});
    addInternalPolyline(sleeve, doc.nextId, "袖衩线", InternalKind::InternalLine, false,
                        {{90, 0}, {90, 120}});
    addNotchQuick(sleeve, doc.nextId, 3, 0.5, NotchType::Slit);
    addNotchQuick(sleeve, doc.nextId, 5, 0.5, NotchType::VNotch);
    doc.pieces.push_back(std::move(sleeve));

    // Row 2: Yoke, Collar, Stand, Cuff, Pocket across 主布 / 里布 / 粘合衬
    Piece yoke = buildPiece(
        doc.nextId, "后育克", "SH-YK", "主布", 1, false,
        {
            {0, 0, false, 10}, {230, 0, false, 10}, {240, 95, true, 10},
            {210, 130, false, 10}, {88, 165, false, 10}, {36, 135, true, 10}, {0, 125, false, 10}
        },
        {115, 25}, {115, 110}, GrainConstraint::Allow90, {40, 780});
    doc.pieces.push_back(std::move(yoke));

    Piece yokeLin = buildPiece(
        doc.nextId, "后育克里", "SH-YKL", "里布", 1, false,
        {
            {0, 0, false, 10}, {230, 0, false, 10}, {240, 95, true, 10},
            {210, 130, false, 10}, {88, 165, false, 10}, {36, 135, true, 10}, {0, 125, false, 10}
        },
        {115, 25}, {115, 110}, GrainConstraint::Allow90, {330, 780});
    doc.pieces.push_back(std::move(yokeLin));

    Piece collar = buildPiece(
        doc.nextId, "领片", "SH-CL", "主布", 2, false,
        {
            {0, 0, false, 8}, {210, 10, true, 8}, {255, 18, false, 8},
            {230, 82, false, 8}, {0, 72, false, 8}
        },
        {60, 40}, {180, 40}, GrainConstraint::Allow0And180, {620, 780});
    doc.pieces.push_back(std::move(collar));

    Piece collarInt = buildPiece(
        doc.nextId, "领衬", "SH-CLI", "粘合衬", 1, false,
        {
            {0, 0, false, 0}, {208, 10, true, 0}, {252, 18, false, 0},
            {228, 80, false, 0}, {0, 70, false, 0}
        },
        {60, 40}, {180, 40}, GrainConstraint::Allow0And180, {920, 780});
    doc.pieces.push_back(std::move(collarInt));

    Piece stand = buildPiece(
        doc.nextId, "领座", "SH-ST", "主布", 2, false,
        {
            {0, 0, false, 8}, {215, 6, true, 8}, {245, 20, true, 8},
            {222, 46, false, 8}, {0, 38, false, 8}
        },
        {50, 20}, {180, 20}, GrainConstraint::Allow0And180, {40, 1000});
    doc.pieces.push_back(std::move(stand));

    Piece standInt = buildPiece(
        doc.nextId, "领座衬", "SH-STI", "粘合衬", 1, false,
        {
            {0, 0, false, 0}, {213, 6, true, 0}, {242, 20, true, 0},
            {220, 44, false, 0}, {0, 36, false, 0}
        },
        {50, 20}, {180, 20}, GrainConstraint::Allow0And180, {330, 1000});
    doc.pieces.push_back(std::move(standInt));

    Piece cuff = buildPiece(
        doc.nextId, "袖克夫", "SH-CF", "主布", 1, true,
        {
            {0, 0, false, 8}, {240, 0, false, 8}, {240, 72, false, 8}, {0, 72, false, 8}
        },
        {40, 36}, {200, 36}, GrainConstraint::Allow90, {620, 960});
    addDrillQuick(cuff, doc.nextId, {24, 36}, 1.5, "BTN");
    doc.pieces.push_back(std::move(cuff));

    Piece cuffInt = buildPiece(
        doc.nextId, "袖克夫衬", "SH-CFI", "粘合衬", 1, true,
        {
            {0, 0, false, 0}, {236, 0, false, 0}, {236, 68, false, 0}, {0, 68, false, 0}
        },
        {40, 34}, {196, 34}, GrainConstraint::Allow90, {920, 960});
    doc.pieces.push_back(std::move(cuffInt));

    Piece pocket = buildPiece(
        doc.nextId, "胸袋", "SH-PK", "主布", 1, false,
        {
            {0, 25, false, 10}, {62, 0, false, 10}, {124, 25, false, 10},
            {124, 145, false, 20}, {0, 145, false, 20}
        },
        {62, 30}, {62, 120}, GrainConstraint::Allow0And180, {40, 1120});
    addNotchQuick(pocket, doc.nextId, 2, 0.85, NotchType::Slit);
    addNotchQuick(pocket, doc.nextId, 4, 0.15, NotchType::Slit);
    doc.pieces.push_back(std::move(pocket));

    ensureValidIds(doc);
    return doc;
}

PatternDocument makeALineSkirt() {
    PatternDocument doc;
    doc.styleName = "A字半身裙 (A-Line Skirt)";
    doc.designer = "PatternStudio";
    doc.unit = UnitMode::Mm;

    // 1. Front Skirt (主布)
    Piece fSkirt = buildPiece(
        doc.nextId, "前裙片", "SK-FR", "主布", 1, false,
        {
            {0, 0, false, 30},        // hem CF
            {210, 10, true, 30},      // flared hem curve
            {340, 48, true, 30},      // hem side
            {265, 360, true, 12},     // hip side
            {225, 560, true, 10},     // waist side
            {120, 545, true, 10},     // waist curve
            {0, 540, false, 10}       // waist CF
        },
        {110, 100}, {110, 460}, GrainConstraint::Allow0And180, {50, 50});
    addInternalPolyline(fSkirt, doc.nextId, "前腰省", InternalKind::Dart, true,
                        {{110, 544}, {98, 455}, {122, 455}});
    addNotchQuick(fSkirt, doc.nextId, 3, 0.5, NotchType::VNotch);
    doc.pieces.push_back(std::move(fSkirt));

    // 2. Back Skirt (主布, pair L/R)
    Piece bSkirt = buildPiece(
        doc.nextId, "后裙片", "SK-BK", "主布", 1, true,
        {
            {0, 0, false, 30},
            {185, 8, true, 30},
            {310, 46, true, 30},
            {245, 360, true, 12},
            {215, 565, true, 10},
            {112, 546, true, 10},
            {0, 540, false, 15}
        },
        {95, 100}, {95, 460}, GrainConstraint::Allow0And180, {460, 50});
    addInternalPolyline(bSkirt, doc.nextId, "后腰省", InternalKind::Dart, true,
                        {{102, 545}, {90, 425}, {114, 425}});
    addNotchQuick(bSkirt, doc.nextId, 6, 0.35, NotchType::Slit); // zipper notch
    doc.pieces.push_back(std::move(bSkirt));

    // 3. Front Skirt Lining (里布)
    Piece fLin = buildPiece(
        doc.nextId, "前裙里", "SK-FRL", "里布", 1, false,
        {
            {0, 50, false, 20},
            {195, 58, true, 20},
            {310, 88, true, 20},
            {262, 360, true, 12},
            {225, 560, true, 10},
            {120, 545, true, 10},
            {0, 540, false, 10}
        },
        {110, 140}, {110, 460}, GrainConstraint::Allow0And180, {50, 680});
    doc.pieces.push_back(std::move(fLin));

    // 4. Back Skirt Lining (里布, pair L/R)
    Piece bLin = buildPiece(
        doc.nextId, "后裙里", "SK-BKL", "里布", 1, true,
        {
            {0, 50, false, 20},
            {175, 58, true, 20},
            {285, 86, true, 20},
            {242, 360, true, 12},
            {215, 565, true, 10},
            {112, 546, true, 10},
            {0, 540, false, 15}
        },
        {95, 140}, {95, 460}, GrainConstraint::Allow0And180, {460, 680});
    doc.pieces.push_back(std::move(bLin));

    // 5. Waistband (主布)
    Piece wb = buildPiece(
        doc.nextId, "腰头", "SK-WB", "主布", 1, false,
        {
            {0, 0, false, 10}, {720, 0, false, 10}, {720, 80, false, 10}, {0, 80, false, 10}
        },
        {180, 40}, {540, 40}, GrainConstraint::Allow90, {50, 1300});
    addNotchQuick(wb, doc.nextId, 0, 0.25, NotchType::Slit);
    addNotchQuick(wb, doc.nextId, 0, 0.50, NotchType::VNotch);
    addNotchQuick(wb, doc.nextId, 0, 0.75, NotchType::Slit);
    doc.pieces.push_back(std::move(wb));

    // 6. Waistband Interlining (粘合衬)
    Piece wbInt = buildPiece(
        doc.nextId, "腰头衬", "SK-WBI", "粘合衬", 1, false,
        {
            {0, 0, false, 0}, {716, 0, false, 0}, {716, 40, false, 0}, {0, 40, false, 0}
        },
        {180, 20}, {540, 20}, GrainConstraint::Allow90, {50, 1440});
    doc.pieces.push_back(std::move(wbInt));

    ensureValidIds(doc);
    return doc;
}

} // namespace

std::vector<SampleInfo> SamplePatterns::listSamples() {
    return {
        {0, "女装原型上衣 (Bodice Block)", "含前片、后片、袖片及前后领贴边（主布/粘合衬），带胸省腰省与刀口"},
        {1, "男装经典衬衫 (Classic Shirt)", "多面料（主布/里布/粘合衬）12片完整结构，含左右对称片与钻孔定位"},
        {2, "A字半身裙 (A-Line Skirt)", "多面料（主布/里布/粘合衬）6片，含裙身/裙里/腰头/粘合衬及腰省"}
    };
}

PatternDocument SamplePatterns::loadSample(int index) {
    switch (index) {
        case 1: return makeClassicShirt();
        case 2: return makeALineSkirt();
        case 0:
        default: return makeBodiceBlock();
    }
}

} // namespace pds::io
