#pragma once

#include "pds_ui/ui_export.hpp"
#include <QIcon>
#include <QString>
#include <QStringList>

namespace pds::ui {

enum class IconCategory : int {
    Geometry = 0,     // 几何/草图/点线编辑/常规主操作（冰蓝）
    Craft = 1,        // 裁片工艺：缝份/13类缝角/省道/褶皱/加容位/刀口/钻孔（琥珀橙）
    Measure = 2,      // 测量/步行拼合/比较长度/约束/POM/矢量与报表导出（翠绿）
    Destructive = 3,  // 剪开/删除/修剪/清理/移除（珊瑚红）
    Workspace = 4     // 文件/工作区与纸样库/排料/批处理/视图/双UI切换/面板（紫罗兰）
};

/**
 * @brief PatternStudio 原创现代双色线性矢量 SVG 图标注册表（Duotone Line SVG）。
 *
 * - 统一 24x24 viewBox，圆角线帽/拐角（stroke-width 1.55~1.9），完美支持 1x / 2x / 3x HiDPI 渲染。
 * - 主线条占位符 currentColor 自动随深/浅主题反色（深色 #E6EAF0 / 浅色 #1E293B），
 *   也可通过 iconWithColor() 指定任意自定义主色。
 * - 语义强调色占位符 accentColor 按功能域自动配色并针对深/浅主题微调对比度。
 */
class PDS_UI_API PdsIconRegistry {
public:
    static QIcon icon(const QString& iconId, bool darkTheme = true, int sizePx = 24);
    static QIcon iconWithColor(const QString& iconId, const QString& primaryHex, int sizePx = 24);
    static QString svgDocument(const QString& iconId, const QString& primaryHex, int sizePx = 24);
    static QString svgDocumentForTheme(const QString& iconId, bool darkTheme = true, int sizePx = 24);
    static QStringList allIconIds();
    static bool hasIcon(const QString& iconId);
    static IconCategory categoryOf(const QString& iconId);
    static QString accentForCategory(IconCategory category, bool darkTheme = true);
    static QString primaryForTheme(bool darkTheme = true);

    // 兼容别名方法（与 PdsIconCatalog 命名对齐）
    static QIcon makeIcon(const QString& iconName, bool darkTheme = true, int sizePx = 24) {
        return icon(iconName, darkTheme, sizePx);
    }
    static QStringList allIconNames() { return allIconIds(); }
    static QString renderSvg(const QString& iconName, bool darkTheme = true, int sizePx = 24) {
        return svgDocumentForTheme(iconName, darkTheme, sizePx);
    }
};

using PdsIconCatalog = PdsIconRegistry;

} // namespace pds::ui
