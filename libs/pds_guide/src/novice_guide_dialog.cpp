#include "pds_guide/novice_guide_dialog.hpp"
#include "pds_guide/rich_tooltip.hpp"
#include "pds_guide/tool_help_registry.hpp"
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <vector>

namespace pds::guide {

namespace {

struct GuideChapter {
    QString title;
    QString toolKey;
    QString htmlBody;
};

const std::vector<GuideChapter>& guideChapters() {
    static const std::vector<GuideChapter> kChapters = {
        {
            QStringLiteral("1. 5分钟快速上手"),
            QStringLiteral("select"),
            QStringLiteral(
                "<h2>欢迎使用 PatternStudio PDS</h2>"
                "<p>这是一款对标 <b>Optitex PDS 19</b> 的专业 2D 服装打版改版软件，采用现代 <b>Office Fluent</b> 界面，零基础也能快速上手。</p>"
                "<h3>三步完成第一次改版</h3>"
                "<ol>"
                "<li><b>加载样板</b>：点击工具栏「示例样板 → 男装经典衬衫」，或点击「导入 DXF」打开自有图纸。</li>"
                "<li><b>选择改版</b>：按 <b>Q</b>（框选多点移动），在要拉长的下摆区域向右拉框选中所有点，拖动或底部输入 ΔY 回车。</li>"
                "<li><b>自动排料导出</b>：点击顶部「排版与导出 → 分面料自动排料」，一键按主布/里布/粘合衬导出 PLT / DXF！</li>"
                "</ol>"
                "<div style='background:#F3F9FD;border-left:4px solid #0F6CBD;padding:8px 12px;margin-top:10px;'>"
                "<b>小技巧：</b>画布内滚轮以光标为中心缩放，按住中键或 <b>空格+左键</b> 平移画布，随时按 <b>Home</b> 全图适应。"
                "</div>"
            )
        },
        {
            QStringLiteral("2. 导入DXF与示例样板"),
            QStringLiteral("file_import_dxf"),
            QStringLiteral(
                "<h2>导入 DXF 与内置示例样板</h2>"
                "<p>支持标准 <b>AAMA/ASTM</b> 服装 DXF（自动识别边界、刀口、钻孔、布纹线、缝份与文本标签）以及通用 <b>AutoCAD DXF</b>（自动拼接松散线段）。</p>"
                "<ul>"
                "<li><b>编码兼容</b>：自动安全识别 UTF-8 与 GBK 中文裁片名称。</li>"
                "<li><b>单位识别</b>：读取 <code>$INSUNITS</code> 并换算至毫米 (mm)。</li>"
                "<li><b>异步不卡顿</b>：大文件后台线程解析，界面零冻结。</li>"
                "<li><b>3套内置示例</b>：女装原型上衣、男装经典衬衫（多面料+成对镜像）、A字半身裙。</li>"
                "</ul>"
                "<p>点击下方「加载示例」按钮可立即体验男装经典衬衫多面料样板。</p>"
            )
        },
        {
            QStringLiteral("3. 选择过滤器与多点框选改版"),
            QStringLiteral("multi_move"),
            QStringLiteral(
                "<h2>11项选择过滤器与智能框选</h2>"
                "<p>底部状态栏提供完整的 <b>11 类图元选择过滤开关</b> 与 <b>4 个一键预设</b>：</p>"
                "<ul>"
                "<li><b>全选</b>：默认开启所有图元。</li>"
                "<li><b>仅选点</b>：只选角点与弧线点，批量改版绝不误拖整片。</li>"
                "<li><b>仅内部</b>：专选内部线、刀口、钻孔、省道、布纹与文字。</li>"
                "<li><b>仅整片</b>：快速拖动整理裁片布局。</li>"
                "</ul>"
                "<h3>AutoCAD / Optitex 经典框选规则</h3>"
                "<ul>"
                "<li><b>从左向右拉框（蓝色实线）</b>：包含选择，仅选中完全落入框内的图元。</li>"
                "<li><b>从右向左拉框（绿色虚线）</b>：交叉选择，框边碰到的图元也会一并选中。</li>"
                "<li><b>Shift 加选 / Ctrl 减选</b>：精细组合复杂选区。</li>"
                "</ul>"
            )
        },
        {
            QStringLiteral("4. 曲线/缝份/刀口/省道全流程"),
            QStringLiteral("seam_allowance"),
            QStringLiteral(
                "<h2>核心工艺操作全流程</h2>"
                "<ol>"
                "<li><b>加点与曲线</b>：按 <b>O</b> 在轮廓边加点，按 <b>Shift+O</b> 切换弧线光滑点，按 <b>A</b> 两点成弧，按 <b>Ctrl+R</b> 圆角倒角。</li>"
                "<li><b>缝份管理</b>：按 <b>S</b> 加改整片或单边缝份（默认 10mm），<b>Shift+S</b> 一键移除。</li>"
                "<li><b>内外缝边切换 (F5) 与交换 (Shift+F5)</b>：按 <b>F5</b> 进行严格 1:1 无损切换（顶点数、弧度与物理轮廓零漂移）：【净样·外缝】= 藏青实线净样 + 朱红长虚线毛样；【毛样·内缝】= 炭黑实线毛样 + 鲜蓝长虚线净样。按 <b>Shift+F5</b> 物理交换主从轮廓，<b>Ctrl+F5</b> 统一全部裁片。</li>"
                "<li><b>移动点 (M) 与多点移动 (Q)</b>：支持【按住拖动】和经典【单击-移动-单击】（短击后移动鼠标实时显示 ΔX/ΔY/L，再击确认，右键/Esc 取消复位）。<b>Q</b> 框选后点击选区包围盒内任意位置即可整组平移。</li>"
                "<li><b>刀口与钻孔</b>：按 <b>N</b> 在线段上加刀口（V型/平口/T型/凹口），<b>Shift+N</b> 点上加刀口，<b>Ctrl+Alt+B</b> 放钻孔钮位。</li>"
                "<li><b>完整 12 分类工具盒</b>：左侧「工具盒」面板 1:1 复刻 Optitex PDS 19 全部 12 大分类：<b>我的喜爱工具 / 一般工具 / 输入 / 点-剪口-钮位 / 移动 / 旋转 / 建立及裁剪 / 图形 / 缝份 / 死褶及生褶 / 对称半片 / 基线</b>。</li>"
                "<li><b>旋转与图形</b>：「旋转」分类提供自由旋转、±90° 步进、边转水平/垂直、翻转与复原之前位置 (<b>Ctrl+Alt+R</b>)；「图形」分类涵盖内部草图 (<b>D</b>)、弧形 (<b>A</b>)、内部圆 (<b>Ctrl+Alt+C</b>)、平行偏移 (<b>P</b>)、延伸 (<b>E</b>) 与圆角 (<b>Ctrl+R</b>)。</li>"
                "<li><b>死褶及生褶</b>：支持创建/转移省道 (<b>Ctrl+Alt+D</b>)、关闭死褶、生褶/工字褶 (<b>L</b>)、生褶线 (<b>Shift+L</b>) 与剪开加容位。</li>"
                "</ol>"
            )
        },
        {
            QStringLiteral("5. 剪开/合并/对称展开与走边校验"),
            QStringLiteral("walk_piece"),
            QStringLiteral(
                "<h2>结构编辑与拼合走边校验</h2>"
                "<ul>"
                "<li><b>两点剪开 (C)</b>：单击两点拉出剪开线，一分为二自动补缝份。</li>"
                "<li><b>沿内部线剪开 (Ctrl+Shift+C)</b>：适合育克分割与公主线分割。</li>"
                "<li><b>合并裁片 (J)</b>：依次选择两条待拼合边自动对齐合片。</li>"
                "<li><b>对称半片 (H) 与展开 (Shift+H)</b>：只改半边省时省力，一键镜像展开全片。</li>"
                "<li><b>长度比对 (5)</b>：精确计算两条边弧长差值与吃势 %。</li>"
                "<li><b>拼合走边 / 步行校验 (W & Ctrl+W)</b>：完全复刻 Optitex PDS 19 点选步行：<b>第 1 击</b>点选【移动纸样】（红点锚定），<b>第 2 击</b>点选【固定纸样】立即外法向零重叠吸附（红点，<b>悬停移动不会误跳纸样</b>）；<b>第 3 击起</b>在固定纸样边上单击即可跨多边走动并显示<b>大红 X</b> 接触标记。随时按 <b>Ctrl+W</b> 打开非模态浮动「步行状态及选项」窗口查看比率/距离/最近点距、步进与一键打眼刀；按 <b>F11</b> 换向，<b>Shift/Ctrl+F11</b> 枢转 ±5°，<b>F12</b> 双片打眼刀，<b>Esc</b> 弹出「您想要回复步行前纸样位置?」确认（已打眼刀永久保留并继续留在步行工具）。</li>"
                "</ul>"
            )
        },
        {
            QStringLiteral("6. 操作历史回溯与原版对比"),
            QStringLiteral("panel_history_list"),
            QStringLiteral(
                "<h2>永久操作历史与原版差异叠加</h2>"
                "<p>每一次编辑（拖动整段自动合并为 1 步）都以紧凑增量记录在右侧「操作历史」面板中，并随 <b>.pdsx</b> 工程文件永久保存。</p>"
                "<ul>"
                "<li><b>点击任意行跳转</b>：瞬间回到任意历史节点复查。</li>"
                "<li><b>分支安全归档</b>：在历史节点继续编辑时，旧分支自动归档永不丢失。</li>"
                "<li><b>叠加原版对比</b>：开启后画布用<b>橙色虚线</b>叠加初始底板，并实时汇报最大偏移量 (mm)。</li>"
                "<li><b>崩溃自动恢复</b>：内置自动保护快照，意外关闭重开即可恢复。</li>"
                "</ul>"
            )
        },
        {
            QStringLiteral("7. 面料分类与自动排料导出PLT/DXF"),
            QStringLiteral("nest_open"),
            QStringLiteral(
                "<h2>分面料自动排料与批量导出</h2>"
                "<p>点击顶部「排版与导出 → 分面料自动排料」，系统自动将裁片按 <b>主布 / 里布 / 粘合衬</b> 分组独立管理：</p>"
                "<ul>"
                "<li><b>左右镜像与单套数量</b>：自动展开成对镜像 L/R 裁片，绝不错向。</li>"
                "<li><b>严格布纹约束</b>：支持 0° 单向顺毛、0°/180° 双向、0°/90°/180°/270° 任意角度。</li>"
                "<li><b>两种模式</b>：固定套数（1/3/5/10+套）算用料长度，或定长布料求最大完整套数。</li>"
                "<li><b>独立批量导出</b>：按面料自动输出独立 <code>.plt</code> 与 <code>.dxf</code> 及 CSV/TXT 汇总报表。</li>"
                "</ul>"
            )
        },
        {
            QStringLiteral("8. Optitex PDS 快捷键完全对照表"),
            QStringLiteral("select"),
            QStringLiteral(
                "<h2>Optitex PDS 19 快捷键完全对照表</h2>"
                "<table border='0' cellspacing='0' cellpadding='5' width='100%'>"
                "<tr style='background:#EBF3FC;color:#0F6CBD;'>"
                "<th align='left'>快捷键</th><th align='left'>功能</th><th align='left'>英文原名</th></tr>"
                "<tr><td><b>Z / Esc</b></td><td>选择工具</td><td>Select Tool</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>M</b></td><td>移动控制点</td><td>Move Point</td></tr>"
                "<tr><td><b>Q</b></td><td>框选多点移动</td><td>Multi Move</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>Ctrl+M</b></td><td>比例移动</td><td>Move Proportional</td></tr>"
                "<tr><td><b>Ctrl+Shift+M</b></td><td>平行移动边</td><td>Move Parallel</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>Shift+M</b></td><td>沿线滑动点</td><td>Slide Point</td></tr>"
                "<tr><td><b>O / Shift+O</b></td><td>线上加点 / 弧线切换</td><td>Add / Curve Point</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>A / Ctrl+R</b></td><td>弧形 / 圆角倒角</td><td>Arc / Round Corner</td></tr>"
                "<tr><td><b>Del</b></td><td>删除选中图元</td><td>Delete Entity</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>S / Shift+S</b></td><td>加改缝份 / 移除缝份</td><td>Seam / Remove Seam</td></tr>"
                "<tr><td><b>F5 / Shift+F5 / Ctrl+F5</b></td><td>切换内外缝边 / 交换净毛几何 / 全片切毛样</td><td>Toggle / Swap / All Cut</td></tr>"
                "<tr><td><b>N / Shift+N</b></td><td>边上刀口 / 点上刀口</td><td>Add Notch</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>Ctrl+Alt+B</b></td><td>钻孔/钮位</td><td>Drill Hole</td></tr>"
                "<tr><td><b>D / P / E</b></td><td>内部线 / 平行线 / 延伸</td><td>Internal / Parallel / Extend</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>Ctrl+Alt+C / D</b></td><td>内部圆 / 省道转省</td><td>Circle / Dart</td></tr>"
                "<tr><td><b>T</b></td><td>内部文字标注</td><td>Text Tool</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>C / Ctrl+Shift+C</b></td><td>两点剪开 / 沿内部线剪开</td><td>Cut Piece</td></tr>"
                "<tr><td><b>J / B</b></td><td>合并裁片 / 提取建新片</td><td>Join / Build Piece</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>H / Shift+H</b></td><td>对称半片 / 展开全片</td><td>Half / Unfold</td></tr>"
                "<tr><td><b>R / G / /</b></td><td>旋转 / 对齐点 / 布纹线</td><td>Rotate / Align / Grainline</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>Ctrl+D / 5 / W</b></td><td>测距 / 比对边长 / 拼合走边</td><td>Measure / Compare / Walk</td></tr>"
                "<tr><td><b>F11 / F12</b></td><td>步行换向 / 双片打眼刀 (Ctrl/Shift 单片)</td><td>Walk Dir / Walk Notch</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>Ctrl+W</b></td><td>打开浮动「步行状态及选项」窗口</td><td>Walk Status & Options</td></tr>"
                "<tr><td><b>Shift+F11 / Ctrl+F11</b></td><td>步行枢转 ±5°（顺/逆时针）</td><td>Pivot Walking Piece</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>L / Shift+L</b></td><td>生褶/工字褶 / 生褶线</td><td>Pleat / Pleat Line</td></tr>"
                "<tr><td><b>Ctrl+Q / Ctrl+H</b></td><td>清除多余点 / 关闭对称半片</td><td>Cleanup / Close Half</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>Ctrl+C / Ctrl+V / Ctrl+K</b></td><td>复制 / 粘贴 / 按排工作区</td><td>Copy / Paste / Arrange</td></tr>"
                "<tr><td><b>Ctrl+Alt+R</b></td><td>复原裁片初始位置</td><td>Restore Position</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>[ / ] / - / =</b></td><td>旋转 ±90° / ±1° (Shift ±5°)</td><td>Rotate Piece</td></tr>"
                "<tr><td><b>/ / Ctrl+/ / Shift+/</b></td><td>布纹线 / 按布纹摆正 / 布纹居中</td><td>Grainline Tools</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>F8 / Home</b></td><td>显示边长 / 全图适应</td><td>Lengths / Fit All</td></tr>"
                "<tr><td><b>Ctrl+Z / Ctrl+Y</b></td><td>撤销 / 重做</td><td>Undo / Redo</td></tr>"
                "<tr style='background:#F8F9FA;'><td><b>F1</b></td><td>新手使用指南</td><td>User Guide</td></tr>"
                "</table>"
            )
        }
    };
    return kChapters;
}

} // namespace

// ============================================================================
// NoviceGuideDialog
// ============================================================================
NoviceGuideDialog::NoviceGuideDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("PatternStudio PDS — 新手使用指南与快捷键手册"));
    resize(860, 580);
    const bool dark = RichTooltipManager::instance().isDarkTheme();
    if (dark) {
        setStyleSheet(
            "QDialog { background: #1B2028; }"
            "QLineEdit {"
            "  background: #242931; border: 1px solid #3E4A5C; border-radius: 6px;"
            "  padding: 6px 10px; font-size: 13px; color: #E6EAF0;"
            "}"
            "QLineEdit:focus { border-color: #3AA0FF; }"
            "QListWidget {"
            "  background: #222832; border: 1px solid #364152; border-radius: 6px;"
            "  outline: none; font-size: 13px; padding: 4px; color: #DCE3EC;"
            "}"
            "QListWidget::item { padding: 8px 10px; border-radius: 4px; color: #DCE3EC; }"
            "QListWidget::item:selected { background: #1E3A5F; color: #7CC4FF; font-weight: 600; }"
            "QTextBrowser {"
            "  background: #222832; border: 1px solid #364152; border-radius: 6px;"
            "  padding: 12px; font-size: 13px; color: #DCE3EC;"
            "}"
            "QPushButton {"
            "  padding: 6px 16px; border-radius: 5px; font-size: 12px;"
            "  border: 1px solid #3E4A5C; background: #2B313B; color: #E6EAF0;"
            "}"
            "QPushButton:hover { background: #364152; }"
            "QPushButton#primaryBtn { background: #0F6CBD; color: #FFFFFF; border: none; font-weight: 600; }"
            "QPushButton#primaryBtn:hover { background: #1E7FD3; }"
        );
    } else {
        setStyleSheet(
            "QDialog { background: #F5F6F8; }"
            "QLineEdit {"
            "  background: #FFFFFF; border: 1px solid #D1D5DB; border-radius: 6px;"
            "  padding: 6px 10px; font-size: 13px; color: #201F1E;"
            "}"
            "QLineEdit:focus { border-color: #0F6CBD; }"
            "QListWidget {"
            "  background: #FFFFFF; border: 1px solid #E1DFDD; border-radius: 6px;"
            "  outline: none; font-size: 13px; padding: 4px;"
            "}"
            "QListWidget::item { padding: 8px 10px; border-radius: 4px; color: #323130; }"
            "QListWidget::item:selected { background: #EBF3FC; color: #0F6CBD; font-weight: 600; }"
            "QTextBrowser {"
            "  background: #FFFFFF; border: 1px solid #E1DFDD; border-radius: 6px;"
            "  padding: 12px; font-size: 13px; color: #201F1E;"
            "}"
            "QPushButton {"
            "  padding: 6px 16px; border-radius: 5px; font-size: 12px;"
            "  border: 1px solid #D1D5DB; background: #FFFFFF; color: #201F1E;"
            "}"
            "QPushButton:hover { background: #F3F2F1; }"
            "QPushButton#primaryBtn { background: #0F6CBD; color: #FFFFFF; border: none; font-weight: 600; }"
            "QPushButton#primaryBtn:hover { background: #115EA3; }"
        );
    }
    buildUi();
    populateChapters();
    showChapter(0);
}

void NoviceGuideDialog::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    // Search row
    auto* topRow = new QHBoxLayout();
    auto* titleLbl = new QLabel(QStringLiteral("新手指南"), this);
    const bool dark = RichTooltipManager::instance().isDarkTheme();
    titleLbl->setStyleSheet(dark
        ? "font-size: 17px; font-weight: 700; color: #F0F4F8;"
        : "font-size: 17px; font-weight: 700; color: #1B1A19;");
    searchEdit_ = new QLineEdit(this);
    searchEdit_->setPlaceholderText(QStringLiteral("搜索工具、功能、快捷键（如：框选、缝份、排料、Ctrl+D）..."));
    searchEdit_->setClearButtonEnabled(true);
    topRow->addWidget(titleLbl);
    topRow->addSpacing(12);
    topRow->addWidget(searchEdit_, 1);
    root->addLayout(topRow);

    // Main split
    auto* split = new QHBoxLayout();
    split->setSpacing(12);
    chapterList_ = new QListWidget(this);
    chapterList_->setFixedWidth(240);
    contentBrowser_ = new QTextBrowser(this);
    contentBrowser_->setOpenExternalLinks(false);
    split->addWidget(chapterList_);
    split->addWidget(contentBrowser_, 1);
    root->addLayout(split, 1);

    // Bottom buttons
    auto* bot = new QHBoxLayout();
    auto* sampleBtn = new QPushButton(QStringLiteral("加载示例样板（男装衬衫）"), this);
    tryToolBtn_ = new QPushButton(QStringLiteral("立即使用此工具"), this);
    tryToolBtn_->setObjectName("primaryBtn");
    auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);

    bot->addWidget(sampleBtn);
    bot->addStretch(1);
    bot->addWidget(tryToolBtn_);
    bot->addWidget(closeBtn);
    root->addLayout(bot);

    connect(chapterList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0) {
            int idx = chapterList_->item(row)->data(Qt::UserRole).toInt();
            showChapter(idx);
        }
    });
    connect(searchEdit_, &QLineEdit::textChanged, this, &NoviceGuideDialog::applySearch);
    connect(tryToolBtn_, &QPushButton::clicked, this, [this]() {
        if (!currentToolKey_.isEmpty()) {
            emit tryToolRequested(currentToolKey_);
        }
        accept();
    });
    connect(sampleBtn, &QPushButton::clicked, this, [this]() {
        emit loadSampleRequested(1);
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void NoviceGuideDialog::populateChapters() {
    chapterList_->clear();
    const auto& chaps = guideChapters();
    for (int i = 0; i < static_cast<int>(chaps.size()); ++i) {
        auto* item = new QListWidgetItem(chaps[i].title, chapterList_);
        item->setData(Qt::UserRole, i);
    }
    if (chapterList_->count() > 0) {
        chapterList_->setCurrentRow(0);
    }
}

void NoviceGuideDialog::showChapter(int idx) {
    const auto& chaps = guideChapters();
    if (idx < 0 || idx >= static_cast<int>(chaps.size())) return;
    currentToolKey_ = chaps[idx].toolKey;
    QString html = chaps[idx].htmlBody;
    if (RichTooltipManager::instance().isDarkTheme()) {
        html.replace(QStringLiteral("#F3F9FD"), QStringLiteral("#1B2C42"));
        html.replace(QStringLiteral("#EBF3FC"), QStringLiteral("#1E3A5F"));
        html.replace(QStringLiteral("#F8F9FA"), QStringLiteral("#262D38"));
        html.replace(QStringLiteral("#0F6CBD"), QStringLiteral("#7CC4FF"));
        html = QStringLiteral("<div style='color:#DCE3EC;'>") + html + QStringLiteral("</div>");
    }
    contentBrowser_->setHtml(html);
}

void NoviceGuideDialog::applySearch(const QString& text) {
    const QString q = text.trimmed();
    chapterList_->clear();
    const auto& chaps = guideChapters();
    for (int i = 0; i < static_cast<int>(chaps.size()); ++i) {
        if (q.isEmpty() ||
            chaps[i].title.contains(q, Qt::CaseInsensitive) ||
            chaps[i].htmlBody.contains(q, Qt::CaseInsensitive)) {
            auto* item = new QListWidgetItem(chaps[i].title, chapterList_);
            item->setData(Qt::UserRole, i);
        }
    }

    if (!q.isEmpty()) {
        auto matches = ToolHelpRegistry::instance().search(q.toStdString());
        if (!matches.empty()) {
            const bool dark = RichTooltipManager::instance().isDarkTheme();
            const QString bdr = dark ? QStringLiteral("#364152") : QStringLiteral("#EDEBE9");
            const QString acc = dark ? QStringLiteral("#7CC4FF") : QStringLiteral("#0F6CBD");
            const QString pillBg = dark ? QStringLiteral("#1E3A5F") : QStringLiteral("#EBF3FC");
            const QString muted = dark ? QStringLiteral("#98A6B8") : QStringLiteral("#605E5C");
            const QString txt = dark ? QStringLiteral("#DCE3EC") : QStringLiteral("#201F1E");
            QString html = QStringLiteral("<h3 style='color:%1;'>工具帮助检索结果（共 %2 条）</h3>").arg(acc).arg(matches.size());
            for (size_t i = 0; i < matches.size() && i < 15; ++i) {
                const auto& m = matches[i];
                html += QStringLiteral(
                    "<div style='border-bottom:1px solid %1;padding:8px 0;color:%2;'>"
                    "<b style='color:%3;'>%4</b> %5 "
                    "<span style='color:%6;'>(%7)</span><br/>"
                    "<span>%8</span>"
                    "</div>")
                    .arg(bdr, txt, acc, QString::fromStdString(m.titleZh).toHtmlEscaped())
                    .arg(m.shortcut.empty() ? QString() : QStringLiteral("<span style='background:%1;color:%2;padding:1px 5px;border-radius:3px;'>%3</span>").arg(pillBg, acc, QString::fromStdString(m.shortcut)))
                    .arg(muted, QString::fromStdString(m.titleEn).toHtmlEscaped())
                    .arg(QString::fromStdString(m.summary).toHtmlEscaped());
            }
            contentBrowser_->setHtml(html);
            currentToolKey_ = QString::fromStdString(matches.front().id);
            return;
        }
    }

    if (chapterList_->count() > 0) {
        chapterList_->setCurrentRow(0);
    } else {
        const QString muted = RichTooltipManager::instance().isDarkTheme() ? QStringLiteral("#98A6B8") : QStringLiteral("#605E5C");
        contentBrowser_->setHtml(QStringLiteral("<p style='color:%1;'>未找到匹配内容，请尝试其他关键词。</p>").arg(muted));
    }
}

void NoviceGuideDialog::openSection(int index) {
    searchEdit_->clear();
    const int clamped = qBound(0, index, chapterCount() - 1);
    chapterList_->setCurrentRow(clamped);
    showChapter(clamped);
}

void NoviceGuideDialog::searchAndHighlight(const QString& query) {
    searchEdit_->setText(query);
    applySearch(query);
}

int NoviceGuideDialog::chapterCount() const {
    return static_cast<int>(guideChapters().size());
}

// ============================================================================
// OnboardingTourDialog (5-step interactive wizard)
// ============================================================================
OnboardingTourDialog::OnboardingTourDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("快速入门导览 — PatternStudio PDS"));
    setFixedSize(560, 360);
    const bool dark = RichTooltipManager::instance().isDarkTheme();
    if (dark) {
        setStyleSheet(
            "QDialog { background: #1B2028; }"
            "QFrame#tourCard {"
            "  background: #222832; border: 1px solid #3E4A5C; border-radius: 10px;"
            "}"
            "QPushButton {"
            "  padding: 6px 16px; border-radius: 5px; font-size: 12px;"
            "  border: 1px solid #3E4A5C; background: #2B313B; color: #E6EAF0;"
            "}"
            "QPushButton:hover { background: #364152; }"
            "QPushButton#primaryBtn { background: #0F6CBD; color: #FFFFFF; border: none; font-weight: 600; }"
            "QPushButton#primaryBtn:hover { background: #1E7FD3; }"
        );
    } else {
        setStyleSheet(
            "QDialog { background: #F3F2F1; }"
            "QFrame#tourCard {"
            "  background: #FFFFFF; border: 1px solid #E1DFDD; border-radius: 10px;"
            "}"
            "QPushButton {"
            "  padding: 6px 16px; border-radius: 5px; font-size: 12px;"
            "  border: 1px solid #D1D5DB; background: #FFFFFF; color: #201F1E;"
            "}"
            "QPushButton:hover { background: #F3F2F1; }"
            "QPushButton#primaryBtn { background: #0F6CBD; color: #FFFFFF; border: none; font-weight: 600; }"
            "QPushButton#primaryBtn:hover { background: #115EA3; }"
        );
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 16);
    root->setSpacing(12);

    card_ = new QFrame(this);
    card_->setObjectName("tourCard");
    auto* cardLay = new QVBoxLayout(card_);
    cardLay->setContentsMargins(24, 20, 24, 20);
    cardLay->setSpacing(10);

    stepBadge_ = new QLabel(card_);
    stepBadge_->setStyleSheet(dark
        ? "font-size: 12px; font-weight: 600; color: #7CC4FF;"
        : "font-size: 12px; font-weight: 600; color: #0F6CBD;");
    titleLabel_ = new QLabel(card_);
    titleLabel_->setStyleSheet(dark
        ? "font-size: 19px; font-weight: 700; color: #F0F4F8;"
        : "font-size: 19px; font-weight: 700; color: #1B1A19;");
    bodyLabel_ = new QLabel(card_);
    bodyLabel_->setWordWrap(true);
    bodyLabel_->setStyleSheet(dark
        ? "font-size: 13px; color: #DCE3EC; line-height: 1.55;"
        : "font-size: 13px; color: #323130; line-height: 1.55;");
    bodyLabel_->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    actionBtn_ = new QPushButton(card_);
    actionBtn_->setStyleSheet(dark
        ? "background: #1E3A5F; color: #7CC4FF; border: 1px solid #3AA0FF;"
          "border-radius: 5px; padding: 6px 14px; font-weight: 600;"
        : "background: #EBF3FC; color: #0F6CBD; border: 1px solid #CFE4FA;"
          "border-radius: 5px; padding: 6px 14px; font-weight: 600;");

    cardLay->addWidget(stepBadge_);
    cardLay->addWidget(titleLabel_);
    cardLay->addWidget(bodyLabel_, 1);
    cardLay->addWidget(actionBtn_, 0, Qt::AlignLeft);
    root->addWidget(card_, 1);

    auto* nav = new QHBoxLayout();
    prevBtn_ = new QPushButton(QStringLiteral("上一步"), this);
    nextBtn_ = new QPushButton(QStringLiteral("下一步"), this);
    nextBtn_->setObjectName("primaryBtn");
    nav->addWidget(prevBtn_);
    nav->addStretch(1);
    nav->addWidget(nextBtn_);
    root->addLayout(nav);

    connect(prevBtn_, &QPushButton::clicked, this, [this]() {
        if (step_ > 0) { --step_; updateStepUi(); }
    });
    connect(nextBtn_, &QPushButton::clicked, this, [this]() {
        if (step_ + 1 < stepCount()) { ++step_; updateStepUi(); }
        else { accept(); }
    });
    connect(actionBtn_, &QPushButton::clicked, this, [this]() {
        if (step_ == 0 || step_ == 1) {
            emit loadSampleRequested(1);
        } else if (step_ == 3) {
            emit openNestingRequested();
        } else {
            emit openGuideRequested();
        }
    });

    updateStepUi();
}

void OnboardingTourDialog::updateStepUi() {
    struct StepData {
        const char* title;
        const char* body;
        const char* action;
    };
    static const StepData kSteps[5] = {
        {"欢迎使用 PatternStudio PDS",
         "专业 2D 服装打版改版平台，完整对标 Optitex PDS 19 快捷键与工艺流程。\n\n"
         "界面采用清爽的 Office Fluent 风格，所有按钮悬停均提供中文步骤卡片，按 F1 可随时打开新手指南。",
         "立即加载男装衬衫示例"},
        {"第 2 步：11项过滤器与多点框选",
         "使用底部 11 项选择过滤器开关或「仅选点 / 仅内部 / 仅整片」预设精准控制选区。\n\n"
         "向右拉框 = 包含选择（蓝框）；向左拉框 = 交叉选择（绿框）；按住 Shift 加选、Ctrl 减选，拖动任意一点同步平移全部选中点！",
         "加载示例体验框选"},
        {"第 3 步：缝份、曲线、刀口与走边",
         "掌握最常用的单键命令：\n"
         "• O 加点 / Shift+O 弧线点切换\n"
         "• S 加改缝份 / N 添加刀口 / D 画内部线\n"
         "• C 两点剪开 / J 合并 / W 拼合走边校验",
         "查看完整快捷键手册"},
        {"第 4 步：分面料自动排料与导出",
         "左侧裁片面板支持按主布/里布/粘合衬分组设置单套数量、左右镜像成对与布纹角度约束。\n\n"
         "后台线程自动求解零重叠排料图，并一键批量导出独立的 .plt 和 .dxf 文件。",
         "打开自动排料窗口"},
        {"第 5 步：永久历史与原版对比",
         "每一步操作（整段拖动自动合并）均安全保存于 .pdsx 工程文件中。\n\n"
         "在右侧「操作历史」面板单击任意步骤即可瞬间回溯，开启「叠加原版对比」还能以橙色虚线核对改版偏移量。",
         "打开详细新手指南"}
    };

    const auto& s = kSteps[step_];
    QString dots;
    for (int i = 0; i < 5; ++i) {
        dots += (i == step_) ? QStringLiteral(" ● ") : QStringLiteral(" ○ ");
    }
    stepBadge_->setText(QStringLiteral("步骤 %1 / 5   %2").arg(step_ + 1).arg(dots));
    titleLabel_->setText(QString::fromUtf8(s.title));
    bodyLabel_->setText(QString::fromUtf8(s.body));
    actionBtn_->setText(QString::fromUtf8(s.action));
    prevBtn_->setEnabled(step_ > 0);
    nextBtn_->setText(step_ == 4 ? QStringLiteral("开始使用") : QStringLiteral("下一步"));
}

} // namespace pds::guide
