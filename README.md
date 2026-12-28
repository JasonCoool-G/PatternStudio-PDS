# PatternStudio PDS v1.0

现代、轻量、高性能的 2D 服装纸样快速调整 CAD 软件，核心交互与快捷键深度对标 **Optitex PDS 19**（不含放码与 3D）。

## 核心特性

- **7 个独立动态库 (DLL) + 主程序模块化架构**（无循环依赖，`pds_geo` / `pds_io` / `pds_nesting` 零 Qt 依赖）：
  - `pds_geo.dll`：纯 C++20 二维纸样几何内核（三次 Bézier 弧长参数化、零漂移 F5 外轮廓与内部闭合图形内外缝边切换、连续点击步行拼合、13 类选择过滤空间索引、褶皱/省道/加容位/半片对称等）
  - `pds_history.dll`：增量 JSON 操作历史（撤销/重做/任意节点跳转、分支存档、原版差异比对、`.pdsx` 压缩+CRC32 原子保存、崩溃自动恢复）
  - `pds_io.dll`：AAMA/ASTM 与通用 AutoCAD DXF 导入导出、HPGL `.plt` 绘图仪导出、内置 3 套示例样板
  - `pds_nesting.dll`：多面料自动排料（固定套数 1~10+ 或按幅宽×长度限套、左右成对镜像、布纹约束、零重叠、可取消）
  - `pds_tools.dll`：48 个交互工具、Optitex PDS 19 快捷键对齐、实测 Click-to-Walk（`W` / `Ctrl+W` / `F11` / `F12`）、`M` 移动点确认框、13 项过滤标志与 8 套预设
  - `pds_guide.dll`：199 条中文富提示卡片（AutoCAD 暗色护眼卡片 + 淡入动画）、8 章新手使用指南、5 步交互式导览
  - `pds_ui.dll` + `PatternStudio.exe`：AutoCAD 护眼深色/浅色双主题、**单行合并无边框标题栏 + Office 横向可折叠 Ribbon**、12 条可自由停靠/浮动的 CATIA 环绕工具条、**透明悬浮式 CATIA 面料-裁片结构树 (`F3`)**、默认折叠的右侧属性/历史动画抽屉、全局菜单弹出动画与鼠标旁工具说明 HUD

## 界面亮点 (v1.0 / Round 7)

1. **单行一体化顶部栏**：合并原生标题栏、快速访问栏（新建/打开/保存/撤销/重做/全图）与 9 组 Ribbon 标签，支持原生 Win32 拖动、边缘缩放、Aero Snap 与双击最大化。
2. **CATIA 透明悬浮结构树**：直接悬浮于工作区左上角（无独立不透明图框），按面料分组并显示色块（未分配面料默认灰白色 `#C8CDD4`，双击面料节点自定义颜色），支持 `F3` 一键折叠。
3. **默认折叠右侧抽屉**：启动时属性检查器与操作历史收起为右侧细条（`属性` / `历史`），点击平滑滑出/收起。
4. **全暗色悬浮提示与弹出动画**：悬停富提示卡片采用 AutoCAD 暗色护眼配色（`#222832`）配合 140ms 淡入上滑动画，所有菜单与面板均有流畅过渡动画。

## 编译构建 (Windows MSVC + Qt 6.8 + CMake + Ninja)

```powershell
# 确保已加载 Visual Studio Developer Command Prompt (vcvars64.bat)
cmake --preset release
cmake --build build/Release --config Release
ctest --test-dir build/Release --output-on-failure
```

## 打包与安装程序

```powershell
# 生成绿色便携版
pwsh scripts/package_portable.ps1

# 生成单文件 Windows 安装向导 (dist/PatternStudio_PDS_Setup_v1.0.exe)
pwsh installer/build_installer.ps1
```

## 质量指标

- **CTest 单元测试**：7/7 套件全部通过（含几何、历史、DXF/PLT IO、排料、工具、UI 审计与全流程业务验证）
- **严格对标评分**：≥ 9.90 / 10.00（`benchmark_score.exe`）
- **性能**：100 裁片 / 20,000 顶点渲染 P95 `< 8 ms`，内存占用 `< 180 MB`
- **提示覆盖率**：100.0%（0 缺失）
