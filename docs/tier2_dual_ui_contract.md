# Tier 2 全 2D 核心制版 + 双 UI 跨库接口契约与工程基线规范

> **制定者**：`git-architect`（Stage 0 架构与构建基线负责人）
> **生效分支**：`feat/tier2-dual-ui-pds`（基于 `origin/main` 最新提交 `c38b969`）
> **适用对象**：本轮全部并行开发工程师与 `qa-verifier`（所有跨库数据结构、枚举、文件所有权与构建命令以本文档为唯一真相源）

---

## 1. Git 基线状态、上游变动与构建/测试命令

### 1.1 Git 同步结论（严禁 push 到远端）
- **本机 Git 工具**：`C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\TeamFoundation\Team Explorer\Git\cmd\git.exe`
- **最新上游提交**：`c38b969` (`origin/main`, 2026-12-29) — `feat(ui,geo,io): macOS fixes, .pds compat, notch/space dialogs, corner Bezier fix & AutoCAD line style settings`
  - **上游较旧本地基线新增的关键能力（必须 100% 继承，不得回退）**：
    1. `pds_geo`: `SpatialIndex::rebuild(doc, bool hiddenSpace = false)` 隐藏空间索引隔离、`NotchType` 扩展至 6 种（`Slit/VNotch/TNotch/Castle/UNotch/LNotch`）、转角 Bézier 曲线修正。
    2. `pds_history`: `ProjectSerializer::saveProject` / `loadProjectAuto` 兼容 `.pds`/`.pdsx` 自动探测与私有二进制保护。
    3. `pds_tools`: `PendingNotchConfirm` / `adjustLastNotchPlacement` / `cancelLastNotchPlacement` 刀口落位确认流、`viewingHiddenSpace_` 状态。
    4. `pds_ui`: `notch_dialog.hpp/.cpp`（`AddNotchDialog` / `NotchSettingsDialog` / `NotchPreviewWidget`）、`line_style_dialog.hpp/.cpp`（`CadLineStyleConfig` / `LineStyleSettingsDialog`）、`SpaceManagerDialog`（可见/隐藏空间双栏管理）、macOS 统一标题栏适配。
- **开发分支**：本地已同步 `main` -> `c38b969` 并检出特性分支 **`feat/tier2-dual-ui-pds`**。
- **报告目录保护**：`docs/optitex_pds19_benchmark/`（共 58 个只读基准取证文件）完整保留未受影响，**严禁修改或删除**。
- **Git 纪律**：所有开发与提交仅在本地 `feat/tier2-dual-ui-pds` 分支进行，**严禁执行 `git push`**。

### 1.2 已验证的本机工具链与一键构建/CTest 命令
- **编译器**：MSVC `19.52.37029.0`（`C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat`）
- **Qt 6**：`C:/Qt/6.8.3/msvc2022_64`（含 `Core/Gui/Widgets/Svg/Concurrent/Test`）
- **CMake / Ninja**：`C:\Program Files\CMake\bin\cmake.exe`、`C:\dev\tools\ninja.exe`、`C:\Program Files\CMake\bin\ctest.exe`
- **基线验证结果**：干净 Release 构建 72/72 目标零错误，CTest **7/7 全部通过（3.97s）**。

```powershell
# 1. 标准一键增量编译 + 运行全部 CTest（约 5~15s）
powershell -ExecutionPolicy Bypass -File ".\scripts\build_and_test.ps1" -Config Release

# 2. 仅编译指定目标跳过测试（开发阶段快速迭代）
powershell -ExecutionPolicy Bypass -File ".\scripts\build_and_test.ps1" -Config Release -SkipTests -Target pds_geo
powershell -ExecutionPolicy Bypass -File ".\scripts\build_and_test.ps1" -Config Release -SkipTests -Target PatternStudio
powershell -ExecutionPolicy Bypass -File ".\scripts\build_and_test.ps1" -Config Release -SkipTests -Target PatternStudioBatch

# 3. 单独运行某个 CTest 套件
$env:PATH = "C:\Qt\6.8.3\msvc2022_64\bin;$PWD\build\Release\bin;$env:PATH"
& "C:\Program Files\CMake\bin\ctest.exe" --test-dir "build\Release" -R test_geo --output-on-failure
```

> **重要编译提醒（中文版 MSVC `/showIncludes` + Ninja 缓存问题）**：
> 当修改了跨 DLL 公开头文件（`.hpp`）中的导出函数签名、结构体布局或枚举时，中文版 MSVC 输出 `注意: 包含文件:` 可能导致 Ninja 漏重编下游 `.obj` 而报 `LNK2019`。**修改任意公开 `.hpp` 后，若遇到莫名 `LNK2019`，请先清空受影响的 `.obj` 或执行 `Remove-Item -Recurse -Force build\Release` 后重跑 `build_and_test.ps1`**（全量干净编译仅需 ~35 秒）。

---

## 2. 不可违背的架构红线与用户已锁定 5 项设计决策

### 2.1 库依赖 DAG（严禁循环依赖、严守零 Qt 边界）

```text
pds_geo     (纯 C++20，零 Qt 依赖)
  ├── pds_io       (纯 C++20，零 Qt 依赖；仅链接 pds_geo)
  │     └── pds_nesting (纯 C++20，零 Qt 依赖；链接 pds_geo, pds_io；保留 Skyline 与 .plt 不破坏)
  ├── pds_history  (仅链接 pds_geo, Qt6::Core)
  │     └── pds_tools (仅链接 pds_geo, pds_history, Qt6::Core)
  │           └── pds_batch [新增轻量共享库] (链接 pds_geo, pds_history, pds_io, pds_nesting, pds_tools, Qt6::Core — 零 Gui/Widgets！)
  │                 └── PatternStudioBatch.exe [新增独立 CLI] (链接 pds_batch, Qt6::Core)
  └── pds_guide    (链接 Qt6::Core/Gui/Widgets)
        └── pds_ui (链接全部 8 库 + Qt6::Core/Gui/Widgets/Svg/Concurrent；Win: dwmapi/user32；macOS: AppKit/QuartzCore)
              └── PatternStudio.exe (链接 pds_ui + Qt6)
```

1. **零 Qt 铁律**：`libs/pds_geo/`、`libs/pds_io/`、`libs/pds_nesting/` 中严禁出现任何 `#include <Q*>` 或 Qt 符号（矢量 PDF、SVG、CSV 报告均用纯 C++20 在 `pds_io` 内实现）。
2. **Headless CLI 铁律**：`libs/pds_batch` 与 `app/batch`（`PatternStudioBatch.exe`）严禁链接 `Qt6::Gui` / `Qt6::Widgets`，保证可在无显示器服务器/CI 中执行 `.btf` 脚本。
3. **macOS 跨平台铁律**：所有 Win32 API（`windows.h` / `dwmapi.h` / `MoveFileExW` 等）必须用 `#ifdef Q_OS_WIN` 或 `#ifdef _WIN32` 隔离；不破坏 `libs/pds_ui/src/macos_liquid_glass.mm` 与 `CMakeLists.txt` 的 `APPLE` 分支。
4. **向后兼容铁律**：
   - 保留现有 `pds_nesting` Skyline 排料与 `pds_io::PltExporter` 接口/行为不破坏。
   - 保留现有 48 个 `ToolId` 枚举值（`0..47`）顺序与含义不变，新工具从 `48` 起追加。
   - 保留现有 `.pdsx` / `.pds` JSON 序列化向后兼容（旧文件缺省字段自动填充安全默认值）。
   - 保持 `RichTooltipManager::auditWidgetTree` **100% 富提示覆盖率**——所有新建可点击按钮/工具按钮必须调用 `RichTooltipManager::instance().attach(btn, helpId)` 并在 `ToolHelpRegistry` 中注册。
5. **范围红线**：严格聚焦全部 2D 核心制版/工艺/约束/双缓冲/POM/报表/批处理 + 双 UI；**严禁出现**放码（Grading）、新排料算法、裁床/读图板硬件驱动、3D 虚拟试衣、O-Cloud/PLM、M09 竞品私有格式等**任何菜单项、空壳按钮或死控件**。

---

## 3. 跨库核心接口契约（精确数据结构与 API 签名）

### 3.1 `pds_geo` 数据模型扩展（`libs/pds_geo/include/pds_geo/pattern_model.hpp`）

#### 3.1.1 12+ 工业缝角枚举（保留 0..3 向后兼容，共 13 种）
```cpp
enum class CornerType : int {
    Miter = 0,         // 尖角延长相交（默认）
    Step = 1,          // 阶梯角（不等缝份直角过渡）
    Square = 2,        // 平切方角（Bevel/Square）
    NotchExtend = 3,   // 延长带刀口
    DoubleMiter = 4,   // 双斜切角（钝化长尖角）
    FoldedHem = 5,     // 折边反射角（下摆/袖口折边反折贴合侧缝）
    MirrorCorner = 6,  // 镜像角（对称沿邻边镜像）
    CutSeamAngle = 7,  // 裁剪缝角（按设定角剪齐）
    Slanted = 8,       // 斜切过渡角（不等宽斜坡连接）
    TurnedBack = 9,    // 回折止口角（门襟/开衩回折）
    Envelope = 10,     // 信封包角（45° 折叠包边角）
    MitredNotch = 11,  // 尖角+角尖V剪口标记
    ChamferBevel = 12  // 定长倒角平切
};
```

#### 3.1.2 省道（Dart）与褶皱（Pleat）参数化拓扑结构 + 痕迹线
```cpp
enum class DartFoldDir : int {
    TowardsLeg1 = 0,   // 向第一腿折倒（顺时针侧）
    TowardsLeg2 = 1,   // 向第二腿折倒（逆时针侧）
    CenterBalanced = 2 // 中分居中省帽
};

struct DartSpec {
    EntityId id = kInvalidId;
    std::string name;
    Vec2 apexLocal;               // 省尖坐标
    EntityId leg1PointId = kInvalidId; // 外轮廓第一省口点
    EntityId leg2PointId = kInvalidId; // 外轮廓第二省口点
    EntityId capPointId = kInvalidId;  // 省帽折角顶点（若轮廓已生成省帽）
    EntityId internalId = kInvalidId;  // 关联内部折线/省线 ID
    EntityId drillId = kInvalidId;     // 省尖止口钻孔 ID
    DartFoldDir foldDir = DartFoldDir::TowardsLeg1;
    double widthMm = 24.0;
    double depthMm = 90.0;
    bool isClosed = false;        // 是否处于临时收省闭合态
    bool hasCap = true;           // 是否已生成真实省帽轮廓
};

enum class PleatKind : int {
    Knife = 0,        // 刀褶（单向褶）
    Box = 1,          // 工字褶（对外双折）
    InvertedBox = 2,  // 反工字褶/暗褶（对内双折）
    Variable = 3      // 变量褶（上下开口褶深不同）
};

struct PleatSpec {
    EntityId id = kInvalidId;
    std::string name;
    PleatKind kind = PleatKind::Knife;
    int anchorSegIdx = 0;         // 主开口边索引
    double anchorT = 0.5;         // 沿边参数
    Vec2 topAnchorLocal;          // 上口中心
    Vec2 bottomAnchorLocal;       // 下口中心
    double topDepthMm = 20.0;     // 上口单折深（变量褶上口）
    double bottomDepthMm = 20.0;  // 下口单折深（变量褶下口，普通褶等于 topDepthMm）
    bool foldRight = true;        // 刀褶倒向
    bool isOpen = true;           // true=展开态(含褶量与褶帽), false=闭合预览态
    std::vector<EntityId> capPointIds;    // 轮廓上的褶帽顶点 ID
    std::vector<EntityId> internalIds;    // 关联折痕线/关闭标记内部线 ID
    std::vector<EntityId> notchIds;       // 关联褶位刀口 ID
};

struct TrackLineSnapshot {
    EntityId id = kInvalidId;
    std::string label;
    std::vector<Vec2> localPolyline;
    bool closed = true;
};
```

#### 3.1.3 `Piece` 与 `PatternDocument` 新增字段（100% 向后兼容）
在 `Piece` 末尾追加：
```cpp
    // Tier 2 工艺拓扑与双缓冲字段（均有安全默认值）
    std::vector<DartSpec> darts;
    std::vector<PleatSpec> pleats;
    std::vector<TrackLineSnapshot> trackLines;
    bool inWorkspace = true;                 // M24: 是否当前显示在 2D 工作区
    EntityId librarySourceId = kInvalidId;   // M24: 关联纸样库母片 ID（0=已分离/独立）
    double seamCornerParamMm = 0.0;          // 折边/倒角辅助参数
    std::string notes;                       // 裁片工艺备注
```

在 `PatternDocument` 末尾追加（引用下面新头文件中的 POD 类型或前向定义于 `pattern_model.hpp`）：
```cpp
    // M05 跨片约束（定义于 geo_constraints.hpp，或基础 POD 定义于 pattern_model.hpp 避免循环包含）
    std::vector<EqualSegmentConstraint> equalConstraints;
    std::vector<PointConnectionConstraint> pointConnections;
    // M24 纸样库与固定位置书签
    std::vector<Piece> libraryPieces;
    std::vector<WorkspacePlacementBookmark> savedPlacements;
    // M27 长度比对分组与单码 POM 测量表
    std::vector<CompareLengthGroup> compareGroups;
    std::vector<PomMeasurementItem> pomItems;
```
> **头文件无环规定**：`SegmentTarget`、`EqualSegmentConstraint`、`PointConnectionConstraint`、`WorkspacePlacementBookmark`、`CompareLengthGroup`、`PomMeasurementItem` 的纯 POD 数据结构体定义放在 `libs/pds_geo/include/pds_geo/pattern_model.hpp`（或被 `pattern_model.hpp` 直接包含的 `pds_geo/geo_tier2_types.hpp`），而算法函数分别声明在 `geo_constraints.hpp`、`geo_measure.hpp`、`geo_workspace.hpp` 中，彻底杜绝循环 `#include`！

---

### 3.2 `pds_geo` 新增头文件与算法契约（全部纯 C++20，零 Qt）

#### A. `libs/pds_geo/include/pds_geo/geo_tier2_types.hpp`（公共 POD 类型）
```cpp
namespace pds::geo {

struct SegmentTarget {
    EntityId pieceId = kInvalidId;
    int segIdx = -1;
    bool reverse = false;
};

struct EqualSegmentConstraint {
    EntityId id = kInvalidId;
    std::string name;
    std::vector<SegmentTarget> targets; // >= 2 条跨片或同片线段
    double toleranceMm = 0.25;
    bool enabled = true;
};

struct PointConnectionConstraint {
    EntityId id = kInvalidId;
    std::string name;
    EntityId pieceA = kInvalidId;
    EntityId pointA = kInvalidId;
    EntityId pieceB = kInvalidId;
    EntityId pointB = kInvalidId;
    bool maintainTangent = false;
    bool enabled = true;
};

struct PiecePoseRecord {
    EntityId pieceId = kInvalidId;
    Transform2D transform;
};

struct WorkspacePlacementBookmark {
    EntityId id = kInvalidId;
    std::string name = "默认位置";
    std::vector<PiecePoseRecord> poses;
};

struct CompareLengthGroup {
    EntityId id = kInvalidId;
    std::string name = "比对组 1";
    std::vector<SegmentTarget> plusSegments;
    std::vector<SegmentTarget> minusSegments;
    bool useSewLine = true;
};

enum class PomKind : int {
    PointToPoint = 0, // 两点直线距
    SegmentChain = 1, // 一组或多组线段弧长和
    PiecePerimeter = 2,
    PieceArea = 3
};

struct PomMeasurementItem {
    EntityId id = kInvalidId;
    std::string code;          // 如 "POM-01"
    std::string nameZh;        // 如 "胸围 1/2"
    std::string nameEn;        // 如 "Half Chest"
    PomKind kind = PomKind::SegmentChain;
    std::vector<SegmentTarget> segments;
    EntityId pieceA = kInvalidId;
    EntityId pointA = kInvalidId;
    EntityId pieceB = kInvalidId;
    EntityId pointB = kInvalidId;
    double targetMm = 0.0;     // 工艺标准目标值（面积时为 cm²）
    double toleranceMm = 3.0;  // 允许公差（±mm）
    double measuredMm = 0.0;   // 最近计算实测值
    std::string notes;
};

} // namespace pds::geo
```

#### B. `libs/pds_geo/include/pds_geo/geo_seam.hpp`（12+ 工业缝角 + 自交裁剪内核）
在现有函数基础上新增：
```cpp
// 自交清理与布尔裁剪（纯 C++20 扫描线/Winding 环修复，消除极窄/深凹内缝自交蝴蝶结）
PDS_GEO_API std::vector<Vec2> cleanSelfIntersectingPolygon(const std::vector<Vec2>& poly, bool keepOuterWinding = true);
PDS_GEO_API bool polygonHasSelfIntersection(const std::vector<Vec2>& poly, double eps = 1e-5);
PDS_GEO_API std::vector<Vec2> computeSeamCornerGeometry(
    const Vec2& baseCorner, const Vec2& prevDir, const Vec2& nextDir,
    const Vec2& prevOffsetEnd, const Vec2& nextOffsetStart,
    double prevW, double nextW, CornerType type, double paramMm = 0.0);

PDS_GEO_API bool setCornerType(Piece& piece, int pointIdx, CornerType type, double paramMm = 0.0);
PDS_GEO_API bool copySeamAllowance(const Piece& src, int srcSegIdx, Piece& dst, int dstSegIdx);
PDS_GEO_API bool matchSeamAllowance(const Piece& src, Piece& dst); // 整片按默认缝宽匹配
PDS_GEO_API bool convertSeamToInternal(Piece& piece, uint64_t& nextId);
PDS_GEO_API bool adjustSeamForLining(Piece& piece, double hemReduceMm, double sideAdjustMm);
PDS_GEO_API int recalculateAllSeams(PatternDocument& doc);
PDS_GEO_API const char* cornerTypeNameZh(CornerType type);
```

#### C. `libs/pds_geo/include/pds_geo/geo_ops.hpp`（真实刚体转省/省帽、褶帽/变量褶、双端加容位、M15~M19/M23/M26 补齐）
在现有函数基础上新增（现有函数签名保持 100% 不变）：
```cpp
// --- M21 省道刚体变换与省帽 ---
PDS_GEO_API EntityId createDartWithCap(Piece& piece, int segIdx, double t,
                                       double widthMm, double depthMm,
                                       DartFoldDir foldDir, uint64_t& nextId);
PDS_GEO_API bool rotateDartRigid(Piece& piece, EntityId dartId,
                                 int targetSegIdx, double targetT,
                                 DartFoldDir foldDir, uint64_t& nextId);
PDS_GEO_API bool closeDartRigid(Piece& piece, EntityId dartId);
PDS_GEO_API bool reopenDartRigid(Piece& piece, EntityId dartId, uint64_t& nextId);
PDS_GEO_API std::vector<EntityId> createMultipleDarts(Piece& piece, int segIdx, int count,
                                                      double widthMm, double depthMm,
                                                      DartFoldDir foldDir, uint64_t& nextId);
PDS_GEO_API bool createDartByPivot(Piece& piece, Vec2 pivotLocal, int targetSegIdx,
                                   double targetT, double openAngleDeg, uint64_t& nextId);
PDS_GEO_API bool archAndCutDart(Piece& piece, EntityId dartId, double archBulgeMm, uint64_t& nextId);
PDS_GEO_API bool fanSpreadDarts(Piece& piece, Vec2 hingeLocal, const std::vector<Vec2>& slashTargets,
                                double totalSpreadMm, uint64_t& nextId);
PDS_GEO_API bool removeDartExcess(Piece& piece, EntityId dartId);

// --- M22 刀褶/工字褶/反褶/变量褶与褶帽 + 双端加容位 ---
PDS_GEO_API EntityId createPleatWithCap(Piece& piece, int segIdx, double t,
                                        PleatKind kind, double topDepthMm, double bottomDepthMm,
                                        bool foldRight, uint64_t& nextId);
PDS_GEO_API std::vector<EntityId> createMultiplePleats(Piece& piece, int segIdx, int count,
                                                       PleatKind kind, double depthMm,
                                                       double spacingMm, bool foldRight, uint64_t& nextId);
PDS_GEO_API bool togglePleatOpenClosed(Piece& piece, EntityId pleatId, uint64_t& nextId);
PDS_GEO_API bool addFullnessTwoEnd(Piece& piece, Vec2 slashStartLocal, Vec2 slashEndLocal,
                                   double spreadStartMm, double spreadEndMm, uint64_t& nextId);

// --- M15 参数化原型建片补齐 ---
PDS_GEO_API Piece makePolygonPiece(uint64_t& nextId, const std::string& name, int sides,
                                   double radiusMm, const std::string& fabric = "主布", double seamMm = 10.0);
PDS_GEO_API Piece makeSectorPiece(uint64_t& nextId, const std::string& name, double innerRadiusMm,
                                  double outerRadiusMm, double sweepDeg, int arcSegs = 24,
                                  const std::string& fabric = "主布", double seamMm = 10.0);
PDS_GEO_API Piece makeArcPiece(uint64_t& nextId, const std::string& name, double bandWidthMm,
                               double topLengthMm, double bottomLengthMm, int arcSegs = 20,
                               const std::string& fabric = "主布", double seamMm = 10.0);
PDS_GEO_API Piece makeSpiralPiece(uint64_t& nextId, const std::string& name, double turns,
                                  double innerRadiusMm, double bandWidthMm, int ptsPerTurn = 24,
                                  const std::string& fabric = "主布", double seamMm = 10.0);

// --- M16/M17/M18/M19 绘图/修剪/描绘建片/对折/缩水率 ---
PDS_GEO_API bool trimInternalAtBoundary(Piece& piece, EntityId internalId);
PDS_GEO_API bool joinOpenInternals(Piece& piece, EntityId idA, EntityId idB, double tolMm = 2.0);
PDS_GEO_API bool chamferCorner(Piece& piece, int ptIdx, double cutDistMm, uint64_t& nextId);
PDS_GEO_API bool setSegmentLengthExact(Piece& piece, int segIdx, double newLengthMm, bool moveEndPoint = true);
PDS_GEO_API int addSplineSupportPoints(Piece& piece, double maxBulgeMm, uint64_t& nextId);
PDS_GEO_API int alignPointsByLine(Piece& piece, const std::vector<EntityId>& ptIds, Vec2 lineA, Vec2 lineB);
PDS_GEO_API bool moveSubsegment(Piece& piece, int startIdx, int endIdx, Vec2 localDelta);
PDS_GEO_API bool rotateSubsegment(Piece& piece, int startIdx, int endIdx, Vec2 pivotLocal, double deltaDeg);
PDS_GEO_API bool scalePieceWithShrinkage(Piece& piece, double scaleXPercent, double scaleYPercent,
                                         bool preserveNotches = true, bool preserveDrills = true);
PDS_GEO_API std::optional<Piece> tracePieceFromSegments(const PatternDocument& doc,
                                                        const std::vector<SegmentTarget>& chain,
                                                        uint64_t& nextId);
PDS_GEO_API std::optional<Piece> foldPieceAlongLine(const Piece& piece, Vec2 lineA, Vec2 lineB,
                                                    bool foldLeftSide, uint64_t& nextId);
PDS_GEO_API std::optional<Piece> createGussetPiece(double widthMm, double lengthMm, double topCurveMm,
                                                   uint64_t& nextId, const std::string& fabric = "主布");
PDS_GEO_API bool liveMirrorHalfSync(Piece& piece, EntityId editedPointId);

// --- M23 刀口/钮位沿线均布、孔洞过切、沿边文字、痕迹线 ---
PDS_GEO_API std::vector<EntityId> addNotchesAlongSegment(Piece& piece, int segIdx, int count,
                                                         NotchType type, double depthMm, double widthMm,
                                                         double startMarginMm, double endMarginMm, uint64_t& nextId);
PDS_GEO_API std::vector<EntityId> addButtonsAlongSegment(Piece& piece, int segIdx, int count,
                                                         double radiusMm, double insetMm,
                                                         double startMarginMm, double endMarginMm, uint64_t& nextId);
PDS_GEO_API EntityId addTextAlongSegment(Piece& piece, int segIdx, double t, const std::string& text,
                                         double fontSizeMm, double offsetMm, uint64_t& nextId);
PDS_GEO_API EntityId savePieceTrackLine(Piece& piece, const std::string& label, uint64_t& nextId);
PDS_GEO_API void clearPieceTrackLines(Piece& piece);

// --- M26 多段连续步行拼合（Walk Segments）---
struct MultiWalkResult {
    bool valid = false;
    double stationaryTotalMm = 0.0;
    double walkingTotalMm = 0.0;
    double walkedArcMm = 0.0;
    double diffMm = 0.0;
    double easePercent = 0.0;
    EntityId activeWalkingPieceId = kInvalidId;
    Transform2D activeWalkingTransform;
    Vec2 contactPointWorld;
    std::vector<Vec2> stationaryChainWorld;
    std::vector<Vec2> walkingChainWorld;
};

PDS_GEO_API MultiWalkResult computeMultiSegmentWalkPose(
    const PatternDocument& doc,
    const std::vector<SegmentTarget>& stationaryChain,
    const std::vector<SegmentTarget>& walkingChain,
    double walkedArcMm, bool clockwise = true,
    double ratioMoving = 1.0, double ratioStationary = 1.0,
    bool useSewLine = true);
```

#### D. `libs/pds_geo/include/pds_geo/geo_constraints.hpp`（M05 参数化跨片约束引擎）
```cpp
namespace pds::geo {

struct ConstraintViolation {
    EntityId constraintId = kInvalidId;
    std::string kind;        // "equal_segment" | "point_connection"
    double residualMm = 0.0;
    std::string message;
};

struct ConstraintSolveResult {
    bool converged = true;
    int iterations = 0;
    double maxResidualMm = 0.0;
    std::vector<EntityId> modifiedPieceIds;
    std::vector<ConstraintViolation> violations;
};

PDS_GEO_API EntityId addEqualSegmentConstraint(PatternDocument& doc, const std::string& name,
                                               const std::vector<SegmentTarget>& targets, double tolMm = 0.25);
PDS_GEO_API EntityId addPointConnectionConstraint(PatternDocument& doc, const std::string& name,
                                                  EntityId pieceA, EntityId ptA,
                                                  EntityId pieceB, EntityId ptB);
PDS_GEO_API bool removeConstraint(PatternDocument& doc, EntityId constraintId);
PDS_GEO_API std::vector<ConstraintViolation> evaluateConstraints(const PatternDocument& doc);
PDS_GEO_API ConstraintSolveResult solveConstraints(PatternDocument& doc,
                                                   EntityId driverPieceId = kInvalidId,
                                                   int maxIterations = 12);
} // namespace pds::geo
```

#### E. `libs/pds_geo/include/pds_geo/geo_workspace.hpp`（M24 工作区与纸样库双缓冲管理）
```cpp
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
```

#### F. `libs/pds_geo/include/pds_geo/geo_measure.hpp`（M27 长度比对深化 & 单码 POM 测量尺寸表）
```cpp
namespace pds::geo {

struct CompareGroupEvaluation {
    EntityId groupId = kInvalidId;
    std::string name;
    double totalPlusMm = 0.0;
    double totalMinusMm = 0.0;
    double diffMm = 0.0;          // totalPlus - totalMinus
    double easeRatio = 1.0;       // totalPlus / totalMinus
    double easePercent = 0.0;     // (diff / totalMinus) * 100
};

struct FabricAreaSummary {
    std::string fabricType;
    int pieceCount = 0;
    int totalPiecesPerSet = 0;
    double netAreaM2 = 0.0;
    double cutAreaM2 = 0.0;
    double totalPerimeterM = 0.0;
};

PDS_GEO_API double measureSegmentChainLength(const PatternDocument& doc,
                                             const std::vector<SegmentTarget>& segs,
                                             bool useSewLine = true);
PDS_GEO_API CompareGroupEvaluation evaluateCompareGroup(const PatternDocument& doc,
                                                        const CompareLengthGroup& group);
PDS_GEO_API double evaluatePomItem(const PatternDocument& doc, const PomMeasurementItem& item);
PDS_GEO_API void recomputeAllPomItems(PatternDocument& doc);
PDS_GEO_API std::vector<FabricAreaSummary> computeFabricAreaSummaries(const PatternDocument& doc);

} // namespace pds::geo
```

---

### 3.3 `pds_io` 工业矢量导出与工艺单扩展（全部纯 C++20，零 Qt）

| 新增头文件 | 核心类与方法签名 | 职责 |
| --- | --- | --- |
| `libs/pds_io/include/pds_io/svg_exporter.hpp` | `SvgExporter::exportDocument(path, doc, opts, err)`<br>`SvgExporter::exportTechPackSvg(path, doc, opts, err)`<br>`SvgExporter::exportDocumentToString(doc, opts)` | 导出纯矢量 SVG 纸样图（分面料配色/净毛线/刀口/钻孔/省褶/布纹）与工艺单排版 SVG |
| `libs/pds_io/include/pds_io/pdf_exporter.hpp` | `PdfExporter::exportPatternPdf(path, doc, opts, err)`<br>`PdfExporter::exportTechPackPdf(path, doc, opts, err)` | 纯 C++20 生成标准矢量 PDF 1.4（含 1:1 实寸多页拼接模式与 A4 工艺单缩略图+POM 表格+面料统计），零 Qt 依赖 |
| `libs/pds_io/include/pds_io/csv_report_exporter.hpp` | `CsvReportExporter::exportBomCsv(path, doc, err)`<br>`CsvReportExporter::exportPomCsv(path, doc, err)`<br>`CsvReportExporter::exportFullTechPackCsv(path, doc, err)` | 导出 UTF-8 BOM CSV 工艺单（裁片 BOM、分面料面积周长、单码 POM 尺寸表与公差判定、长度比对组） |
| `libs/pds_io/include/pds_io/dxf_layer_table.hpp` | `DxfLayerTable::defaultAama()` / `defaultAutoCad()` / `saveJson` / `loadJson` | 24 层工业 CAD 图层代码映射表 |

---

### 3.4 `pds_batch` 与 `PatternStudioBatch.exe`（M10 `.btf` 批处理脚本引擎）

- **库路径**：`libs/pds_batch/CMakeLists.txt`、`libs/pds_batch/include/pds_batch/batch_export.hpp`、`libs/pds_batch/include/pds_batch/batch_engine.hpp`、`libs/pds_batch/src/batch_engine.cpp`。
- **独立 CLI**：`app/batch/CMakeLists.txt`、`app/batch/main.cpp` → 编译输出 `build/Release/bin/PatternStudioBatch.exe`。
- **支持指令集（兼容 Optitex `.btf` 语义风格，大小写不敏感，`;`/`#` 注释，每行一条指令）**：
  - `OPEN <file>`（支持 `.pdsx`/`.pds`/`.dxf`） / `LOAD_SAMPLE <0|1|2>` / `SAVE <file>`
  - `IMPORT_DXF <file>` / `EXPORT_DXF <file> [AAMA|AUTOCAD]` / `EXPORT_PLT <file>` / `EXPORT_SVG <file>` / `EXPORT_PDF <file> [TECHPACK|1TO1]` / `EXPORT_CSV <file>`
  - `SET_SEAM <widthMm> [pieceName|*]` / `SET_CORNER <typeName> [pieceName|*]` / `REMOVE_SEAM [pieceName|*]` / `SWAP_SEW_CUT [pieceName|*]`
  - `SCALE <scaleX%> <scaleY%> [pieceName|*]` / `CLEANUP_POINTS <tolMm>` / `ARRANGE_WORKSPACE [gapMm]` / `SOLVE_CONSTRAINTS` / `RECOMPUTE_POM`
  - `NEST <fabricWidthMm> <sets> <outputDir>`（调用现有 `pds_nesting::NestingEngine` + `NestingExporter`）
  - `VERIFY_NAMES` / `ECHO <msg>`
- **核心接口**：
  ```cpp
  namespace pds::batch {
  struct BatchLineLog { int lineNo = 0; std::string command; bool ok = true; std::string message; };
  struct BatchRunResult {
      bool ok = false; bool stopped = false; int currentLine = 0; int totalLines = 0;
      std::vector<BatchLineLog> logs;
  };
  class PDS_BATCH_API BatchEngine {
  public:
      bool loadScriptFile(const std::string& path, std::string* err = nullptr);
      void loadScriptText(const std::string& text, const std::string& baseDir = "");
      BatchRunResult runAll(pds::history::HistoryManager& history, std::atomic<bool>* stopFlag = nullptr);
      BatchRunResult continueRun(pds::history::HistoryManager& history, bool skipFailedLine = false, std::atomic<bool>* stopFlag = nullptr);
      void reset();
      const BatchRunResult& lastResult() const;
      std::string formatLogReport() const;
  };
  }
  ```

---

### 3.5 `pds_tools` 扩展契约（`ToolId`、`ShortcutProfile`、`ToolManager`）

#### 3.5.1 `ToolId` 增量枚举表（严格接在 `MirrorInternals = 47` 之后）
| 枚举值 | `ToolId` | `key` | 中文名 | Optitex 原版键 | PatternStudio 习惯键 | 类别 |
| ---: | --- | --- | --- | :---: | :---: | --- |
| 48 | `SeamCornerTool` | `seam_corner` | 工业缝角处理 | `Alt+S` | `Alt+S` | 缝份 |
| 49 | `MatchSeam` | `match_seam` | 匹配/复制缝份 | — | — | 缝份 |
| 50 | `DartPivot` | `dart_pivot` | 枢轴建省/转省 | `Shift+D` | `Shift+D` | 省道 |
| 51 | `DartMulti` | `dart_multi` | 批量多省道 | — | — | 省道 |
| 52 | `DartFan` | `dart_fan` | 扇形展省(FAN) | — | — | 省道 |
| 53 | `PleatMulti` | `pleat_multi` | 批量多褶皱 | — | — | 褶皱 |
| 54 | `PleatToggle` | `pleat_toggle` | 开/闭褶切换 | `Alt+L` | `Alt+L` | 褶皱 |
| 55 | `NotchAlongSeg` | `notch_along_seg` | 沿线均布刀口 | `Ctrl+Shift+N` | `Ctrl+Shift+N` | 刀口 |
| 56 | `ButtonAlongSeg` | `button_along_seg` | 沿线均布钮位 | — | — | 钻孔 |
| 57 | `TracePiece` | `trace_piece` | 描绘边界建片 | `Ctrl+B` | `Ctrl+B` | 建片 |
| 58 | `FoldPiece` | `fold_piece` | 纸样对折 | `Alt+F` | `Alt+F` | 建片 |
| 59 | `TrimInternal` | `trim_internal` | 修剪内部线 | `Shift+E` | `Shift+E` | 图形 |
| 60 | `ScalePiece` | `scale_piece` | 缩水率/比例缩放 | — | — | 修改 |
| 61 | `WalkSegments` | `walk_segments` | 多段连续步行 | `Alt+Shift+W` | `Alt+Shift+W` | 步行 |
| 62 | `EqualSegments` | `equal_segments` | 相等线段约束 | `Alt+E` | `Alt+E` | 约束 |
| 63 | `PointConnection` | `point_connection` | 跨片点连接约束 | `Alt+C` | `Alt+C` | 约束 |
| 64 | `SegmentLength` | `segment_length` | 精确修改段长 | — | — | 测量 |
| 65 | `TrackLineTool` | `track_line` | 痕迹线对比 | `Alt+T` | `Alt+T` | 测量 |
| 66 | `ChamferCorner` | `chamfer_corner` | 切角倒角 | — | — | 点线 |
| 67 | `SubsegmentMove` | `subsegment_move` | 子段平移/旋转 | — | — | 移动 |
| 68 | `NewPolygonPiece` | `new_polygon_piece` | 新建多边形裁片 | — | — | 建片 |
| 69 | `NewSectorPiece` | `new_sector_piece` | 新建扇形裁片 | — | — | 建片 |
| 70 | `NewArcPiece` | `new_arc_piece` | 新建弧形裁片 | — | — | 建片 |
| 71 | `NewSpiralPiece` | `new_spiral_piece` | 新建螺旋形裁片 | — | — | 建片 |
| 72 | `GussetTool` | `gusset_tool` | 插角片生成 | — | — | 建片 |
| 73 | `AlignByLine` | `align_by_line` | 沿参考线对齐 | `Shift+G` | `Shift+G` | 点线 |
| 74 | `SelectSegment` | `select_segment` | 选择线段工具 | — | — | 选择 |
| 75 | `SelectInternal` | `select_internal` | 选择内部工具 | `Shift+I` | `Shift+I` | 选择 |

#### 3.5.2 快捷键双预设管理器（`libs/pds_tools/include/pds_tools/shortcut_profile.hpp`）
```cpp
namespace pds::tools {
enum class ShortcutProfile : int {
    OptitexNative = 0,       // 经典 PDS 默认（F3=锁片, =/Shift+==翻转, -/Shift+-=选线水平垂直, \=设置, 1/3/5/6/F10=面板）
    PatternStudioHabit = 1   // 现代 Ribbon 默认（F3=折叠悬浮树, -/==微旋, Ctrl+Shift+Z=重做, \=设置）
};

struct ShortcutBinding {
    std::string actionId;    // 如 "tool:select", "cmd:lock_piece", "panel:piece_bar"
    std::string labelZh;
    std::string categoryZh;
    std::string optitexKey;
    std::string modernKey;
    std::string customKey;   // 空则使用当前预设默认
};

class PDS_TOOLS_API ShortcutProfileManager {
public:
    ShortcutProfile profile() const;
    void setProfile(ShortcutProfile p);
    bool isIndependentOverride() const;
    void setIndependentOverride(bool on);
    std::string effectiveKey(const std::string& actionId) const;
    std::string resolveActionForKey(const std::string& keySequence) const;
    void setCustomKey(const std::string& actionId, const std::string& keySeq);
    void resetCustomKeys();
    const std::vector<ShortcutBinding>& allBindings() const;
};
}
```

---

### 3.6 `pds_ui` 原创矢量图标库与双 UI 架构契约

#### 3.6.1 全套原创双色线性矢量 SVG 图标系统（`libs/pds_ui/include/pds_ui/pds_icons.hpp`）
- **风格锁定**：`Duotone Line SVG`（24×24 viewBox，统一 `stroke-width="1.65"`、`stroke-linecap="round"`、`stroke-linejoin="round"`）。
- **自适应主色**：深色主题 `#E6EAF0` / 浅色主题 `#242931`。
- **5 种语义强调色**：
  - 冰蓝 `#3AA0FF`（绘图/编辑/常规主操作）
  - 琥珀 `#F2B84B`（缝份/刀口/提醒/缝角）
  - 翠绿 `#4EC994`（测量/比对/约束/POM/导出）
  - 珊瑚红 `#FF6B6B`（剪开/删除/移除/危险）
  - 紫罗兰 `#C084FC`（省道/褶皱/对称/双 UI 切换/批处理）
- **公开 API**：
  ```cpp
  namespace pds::ui {
  class PDS_UI_API PdsIconRegistry {
  public:
      static QIcon icon(const QString& iconId, bool darkTheme = true, int sizePx = 24);
      static QIcon iconWithColor(const QString& iconId, const QString& primaryHex, int sizePx = 24);
      static QString svgDocument(const QString& iconId, const QString& primaryHex, int sizePx = 24);
      static QStringList allIconIds(); // 返回全部已注册图标 ID（>= 110 个）
      static bool hasIcon(const QString& iconId);
  };
  }
  ```
- **向后兼容**：`FluentTheme::makeSvgIcon(iconName, colorHex, sizePx)` 直接转发至 `PdsIconRegistry::iconWithColor`，原有 55+ 个 `iconName` 键名 100% 保留并全面升级为精雕双色线性 SVG，另补充 ~65 个 Tier 2 + 经典 UI 新图标键名（`ui_classic`, `ui_modern`, `seam_corner`, `match_seam`, `dart_pivot`, `dart_multi`, `dart_fan`, `pleat_knife`, `pleat_box`, `pleat_inverted`, `pleat_variable`, `pleat_toggle`, `notch_along`, `button_along`, `trace_piece`, `fold_piece`, `trim_internal`, `scale_piece`, `walk_segments`, `equal_segments`, `point_connection`, `segment_length`, `track_line`, `chamfer`, `subsegment`, `polygon_piece`, `sector_piece`, `arc_piece`, `spiral_piece`, `gusset`, `align_line`, `select_seg`, `select_internal`, `piece_bar`, `piece_table`, `pom_table`, `view_filter_f10`, `constraint_panel`, `batch_run`, `export_svg`, `export_pdf`, `export_csv`, `preferences`, `lock_piece`, `library_sync`, `library_replace`, `library_refresh`, `library_revert`, `library_save_new`, `library_separate`, `library_swap`, `save_placement`, `spread_pieces`, `gather_pieces`, `verify_names`, `cut_order`, `layer_table`, `pin_panel`, `dock_reset` 等）。

#### 3.6.2 单程序实时热切换双 UI 架构（`UiMode` + `MainWindow`）
- **枚举与持久化**：
  ```cpp
  enum class UiMode : int {
      ClassicPds = 0, // 默认启动：经典 Optitex PDS 风格（7 菜单 + 9 经典工具栏 + 顶部裁片缩略栏 + 左侧手风琴工具盒/属性/视图F10 + 停靠面板）
      Modern = 1      // 完整保留：现代护眼一体化 Ribbon + 12 CATIA 工具条 + 透明悬浮结构树 + 右侧抽屉
  };
  ```
  - `QSettings("PatternStudio", "PatternStudio")` 键：`"UI/Mode"`（默认 `0` = `ClassicPds`）、`"UI/DarkTheme"`（默认 `true`）、`"Shortcuts/Profile"`、`"Shortcuts/IndependentOverride"`。
  - `MainWindow` 公开接口：
    - `void setUiMode(UiMode mode, bool persist = true);`（**无重启实时热切换**，同步显隐经典/现代外壳组件、重建窗口样式与快捷键联动、不丢文档与撤销栈、切换耗时 `< 80ms`！）
    - `UiMode uiMode() const;`
    - `QMenuBar* classicMenuBar() const;`（严格仅含 **7 个真实 2D 顶层菜单**：`文件/编辑/纸样/设计/工具/视图/说明`，零死菜单！）
    - `bool saveClassicUiScreenshot(const QString& pngPath);`
    - `bool saveModernUiScreenshot(const QString& pngPath);`
  - `app/main/main.cpp` 新增 CLI 参数：`--ui-mode <classic|modern>`、`--classic-screenshot <path>`、`--modern-screenshot <path>`（用于自动化双 UI 回归与视觉验收，不覆写用户 `QSettings`）。

#### 3.6.3 经典 PDS UI 新增控件清单（均支持深/浅双主题与 100% 富提示）
| 新增头文件 | 控件类 | 核心职责 |
| --- | --- | --- |
| `libs/pds_ui/include/pds_ui/classic_chrome.hpp` | `ClassicMenuBarBuilder`<br>`ClassicToolbarManager` | 构建严格 **7 个真实 2D 顶层菜单**（零死菜单、上下文门禁灰显）与 **9 组可开关经典工具栏**（右键菜单栏勾选、QSettings 持久化、一键切换现代 UI 按钮） |
| `libs/pds_ui/include/pds_ui/piece_bar_widget.hpp` | `PieceBarWidget` | 顶部横排裁片缩略栏（快捷键 `1`）：实时矢量缩略图、面料色条、工作区/纸样库双缓冲角标、双击调入聚焦、右键“更新纸样”6 动作 |
| `libs/pds_ui/include/pds_ui/classic_docks.hpp` | `ViewSelectionPanel` (`F10`)<br>`CompareLengthPanel` (`5`)<br>`PomTablePanel`<br>`PieceSummaryTablePanel` (`6`)<br>`ConstraintManagerPanel`<br>`ClassicToolboxDock` (`3`) | 6 大专业停靠面板：`F10` 双列独立可见/可选矩阵、多段 `+`/`-` 长度比对表、单码 POM 测量表（含导出 CSV/PDF）、裁片总表 BOM 直编、M05 约束管理与一键求解、12 组手风琴+弹出子工具组（Flyout） |
| `libs/pds_ui/include/pds_ui/preferences_dialog.hpp` | `PreferencesDialog` (`\`)<br>`BatchRunnerDialog`<br>`CraftParamDialogs`（缝角/省道/褶皱/缩放/原型/多段步行弹窗） | 统一首选项树弹窗（UI 模式/主题/快捷键双预设与自定义/单位/工艺默认值/线型）、`.btf` 批处理执行器弹窗（启动/停止/继续/日志）、专业工艺参数弹窗 |

---

## 4. 并行编码文件所有权矩阵（严格防冲突边界）

为保证多工程师并发修改零合并冲突，文件写入权严格切分如下（未列出的共享头文件由对应 Owner 负责定稿后通知下游）：

| 角色 / 分工 | 独占写入文件范围 | 只读依赖 |
| --- | --- | --- |
| **`icon-designer`** | `libs/pds_ui/include/pds_ui/pds_icons.hpp`<br>`libs/pds_ui/src/pds_icons.cpp`<br>（以及 `fluent_theme.cpp` 中仅 `FluentTheme::makeSvgIcon` 委托对接段） | `tool_ids.hpp`、本文档 3.6.1 |
| **`geo-kernel-engineer`（几何/缝角/省褶/约束/工作区/测量）** | `libs/pds_geo/include/pds_geo/geo_tier2_types.hpp`<br>`libs/pds_geo/include/pds_geo/pattern_model.hpp` & `src/pattern_model.cpp`<br>`libs/pds_geo/include/pds_geo/geo_seam.hpp` & `src/geo_seam.cpp`<br>`libs/pds_geo/include/pds_geo/geo_ops.hpp` & `src/geo_ops.cpp`<br>`libs/pds_geo/include/pds_geo/geo_constraints.hpp` & `src/geo_constraints.cpp`<br>`libs/pds_geo/include/pds_geo/geo_workspace.hpp` & `src/geo_workspace.cpp`<br>`libs/pds_geo/include/pds_geo/geo_measure.hpp` & `src/geo_measure.cpp`<br>`libs/pds_geo/CMakeLists.txt`<br>`libs/pds_history/src/history_manager.cpp`（序列化 Tier 2 新字段） | 本文档 3.1 ~ 3.2 |
| **`io-batch-engineer`（SVG/PDF/CSV/图层表 + M10 批处理 & CLI）** | `libs/pds_io/include/pds_io/svg_exporter.hpp` & `src/svg_exporter.cpp`<br>`libs/pds_io/include/pds_io/pdf_exporter.hpp` & `src/pdf_exporter.cpp`<br>`libs/pds_io/include/pds_io/csv_report_exporter.hpp` & `src/csv_report_exporter.cpp`<br>`libs/pds_io/include/pds_io/dxf_layer_table.hpp` & `src/dxf_layer_table.cpp`<br>`libs/pds_io/CMakeLists.txt`<br>`libs/pds_batch/**`<br>`app/batch/**` | `pds_geo`、`pds_history`、`pds_nesting`、`pds_tools` |
| **`tools-workflow-engineer`（ToolId 扩展 + 快捷键双预设 + 交互流）** | `libs/pds_tools/include/pds_tools/tool_ids.hpp` & `src/tool_ids.cpp`<br>`libs/pds_tools/include/pds_tools/shortcut_profile.hpp` & `src/shortcut_profile.cpp`<br>`libs/pds_tools/include/pds_tools/tool_manager.hpp` & `src/tool_manager.cpp`<br>`libs/pds_tools/CMakeLists.txt` | `pds_geo`、`pds_history` |
| **`ui-classic-engineer`（双 UI 壳层、7 菜单、9 工具栏、缩略栏、停靠面板、设置弹窗、画布增强）** | `libs/pds_ui/include/pds_ui/classic_chrome.hpp` & `src/classic_chrome.cpp`<br>`libs/pds_ui/include/pds_ui/piece_bar_widget.hpp` & `src/piece_bar_widget.cpp`<br>`libs/pds_ui/include/pds_ui/classic_docks.hpp` & `src/classic_docks.cpp`<br>`libs/pds_ui/include/pds_ui/preferences_dialog.hpp` & `src/preferences_dialog.cpp`<br>`libs/pds_ui/include/pds_ui/main_window.hpp` & `src/main_window.cpp`<br>`libs/pds_ui/include/pds_ui/cad_canvas_widget.hpp` & `src/cad_canvas_widget.cpp`<br>`libs/pds_ui/src/fluent_ribbon.cpp`<br>`libs/pds_ui/CMakeLists.txt`<br>`app/main/main.cpp`<br>`libs/pds_guide/src/tool_help_registry.cpp`（同步补齐所有新按钮/工具的富提示词条！） | `pds_icons.hpp`、`pds_geo`、`pds_tools`、`pds_io`、`pds_batch` |
| **`qa-verifier`（全量单元测试、UI 审计、批处理 CLI 验真、双 UI 实拍验收）** | `tests/test_geo/test_geo.cpp`<br>`tests/test_history/test_history.cpp`<br>`tests/test_io/test_io.cpp`<br>`tests/test_tools/test_tools.cpp`<br>`tests/test_ui_audit/test_ui_audit.cpp`<br>`tests/test_batch/**`<br>根 `CMakeLists.txt`（汇总挂载 `pds_batch`、`app/batch`、`test_batch`） | 全仓库只读检查 + CTest + 截图核验 |

---

## 5. 最终验收检查清单（Definition of Done）

1. **编译与依赖干净**：`build_and_test.ps1 -Config Release` 零错误通过；`pds_geo`/`pds_io`/`pds_nesting` 零 Qt 依赖；`PatternStudioBatch.exe` 零 `Qt6::Widgets` 依赖；无未隔离 Win32 API 破坏 macOS 构建。
2. **全量 CTest 绿灯**：原有 7 套件 + 新增 `test_batch`（以及扩充的几何/工艺/约束/双缓冲/POM/SVG/PDF/CSV/双 UI/快捷键测试）100% 通过。
3. **双 UI 无重启热切换 & 零死菜单**：默认启动进入 `ClassicPds`，7 顶层菜单每项均绑定真实逻辑（零占位/零放码/零 3D），9 经典工具栏可开关，顶部裁片缩略栏 + 左侧手风琴工具盒（含子工具弹出组）+ 全部专业停靠面板 + 右键菜单 + 设置弹窗（`\`）齐全；点击切换按钮 `< 80ms` 无重启切换至 `Modern` Ribbon 模式且保留文档与撤销栈，反之亦然。
4. **图标与富提示 100% 达标**：`PdsIconRegistry` 覆盖全部 110+ 原创双色线性 SVG 图标，深/浅主题线条自动反色；`RichTooltipManager::auditWidgetTree` 在经典模式与现代模式下均 100% 通过。
5. **Git 洁净**：全部变更位于本地 `feat/tier2-dual-ui-pds`，`docs/optitex_pds19_benchmark/` 完整无损，绝不执行 `git push`。
