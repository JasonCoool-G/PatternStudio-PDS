#include "pds_tools/shortcut_profile.hpp"
#include "pds_tools/tool_ids.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <cctype>

namespace pds::tools {

namespace {

std::string toLowerTrimmed(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) {
        if (!std::isspace(ch)) {
            out.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    return out;
}

std::vector<std::string> splitKeyParts(const std::string& raw) {
    std::vector<std::string> parts;
    std::string cur;
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (c == '+' && !cur.empty()) {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) {
        parts.push_back(cur);
    }
    return parts;
}

} // namespace

std::string ShortcutProfileManager::normalizeKeySequence(const std::string& keySeq) {
    std::string clean = toLowerTrimmed(keySeq);
    if (clean.empty()) return {};

    auto parts = splitKeyParts(clean);
    if (parts.empty()) return {};

    bool hasCtrl = false;
    bool hasAlt = false;
    bool hasShift = false;
    bool hasMeta = false;
    std::string mainKey;

    for (auto& part : parts) {
        if (part == "ctrl" || part == "control") {
            hasCtrl = true;
        } else if (part == "alt" || part == "option") {
            hasAlt = true;
        } else if (part == "shift") {
            hasShift = true;
        } else if (part == "meta" || part == "cmd" || part == "command") {
            hasMeta = true;
        } else {
            if (part == "delete" || part == "backspace" || part == "bksp") part = "del";
            else if (part == "escape") part = "esc";
            else if (part == "return") part = "enter";
            else if (part == "plus") part = "+";
            else if (part == "minus") part = "-";
            else if (part == "equal") part = "=";
            else if (part == "backslash") part = "\\";
            else if (part == "slash") part = "/";
            mainKey = part;
        }
    }

    if (mainKey.empty()) return {};

    // Canonical modifier order: ctrl + alt + shift + meta + key
    std::string result;
    if (hasCtrl) result += "ctrl+";
    if (hasAlt) result += "alt+";
    if (hasShift) result += "shift+";
    if (hasMeta) result += "meta+";
    result += mainKey;
    return result;
}

ShortcutProfileManager::ShortcutProfileManager() {
    initDefaultBindings();
}

void ShortcutProfileManager::setProfile(ShortcutProfile p) {
    profile_ = p;
}

void ShortcutProfileManager::initDefaultBindings() {
    bindings_.clear();
    bindings_.reserve(140);

    // 1. All 76 tools from ToolDescriptor registry
    for (const auto& desc : allToolDescriptors()) {
        ShortcutBinding b;
        b.actionId = std::string("tool:") + desc.key;
        b.labelZh = desc.nameZh;
        b.categoryZh = std::string("工具 · ") + (desc.categoryZh ? desc.categoryZh : "通用");
        b.optitexKey = desc.shortcut ? desc.shortcut : "";
        b.modernKey = (desc.modernShortcut && desc.modernShortcut[0] != '\0')
                          ? desc.modernShortcut
                          : b.optitexKey;
        bindings_.push_back(std::move(b));
    }

    auto addCmd = [&](const char* id, const char* labelZh, const char* catZh,
                      const char* optKey, const char* modKey) {
        bindings_.push_back(ShortcutBinding{id, labelZh, catZh, optKey, modKey, ""});
    };

    // 2. Core file / edit / workspace commands (exact OptitexNative vs PatternStudioHabit diff)
    addCmd("cmd:new_doc",           "新建款式文档",           "文件", "Ctrl+N",          "Ctrl+N");
    addCmd("cmd:open_file",         "打开工程文件",           "文件", "Ctrl+O",          "Ctrl+O");
    addCmd("cmd:save",              "保存工程",               "文件", "Ctrl+S",          "Ctrl+S");
    addCmd("cmd:save_as",           "另存为工程",             "文件", "Ctrl+Shift+S",    "Ctrl+Shift+S");
    addCmd("cmd:import_dxf",        "导入 DXF 纸样",          "文件", "Ctrl+I",          "Ctrl+I");
    addCmd("cmd:export_dxf",        "导出 DXF 纸样",          "文件", "Ctrl+E",          "Ctrl+E");
    addCmd("cmd:batch_runner",      "批处理脚本(.btf)执行器", "文件", "Ctrl+Shift+B",    "Ctrl+Shift+B");

    addCmd("cmd:undo",              "撤销",                   "编辑", "Ctrl+Z",          "Ctrl+Z");
    addCmd("cmd:redo",              "重做",                   "编辑", "Ctrl+Y",          "Ctrl+Shift+Z");
    addCmd("cmd:copy",              "复制裁片",               "编辑", "Ctrl+C",          "Ctrl+C");
    addCmd("cmd:paste",             "粘贴裁片",               "编辑", "Ctrl+V",          "Ctrl+V");
    addCmd("cmd:select_all",        "全选裁片",               "编辑", "Ctrl+A",          "Ctrl+A");
    addCmd("cmd:preferences",       "系统首选项设置",         "编辑", "\\",              "\\");

    // 3. Key difference table: OptitexNative vs PatternStudioHabit
    //    F3: Optitex=锁片 / Modern=折叠悬浮结构树
    //    =/Shift+=: Optitex=水平/垂直翻转 / Modern=顺时针微旋 +1°/+5°
    //    -/Shift+-: Optitex=选线水平/垂直 / Modern=逆时针微旋 -1°/-5°
    addCmd("cmd:lock_piece",        "锁定/解锁选中裁片",      "纸样", "F3",              "Ctrl+L");
    addCmd("cmd:flip_h",            "水平翻转裁片",           "纸样", "=",               "Alt+H");
    addCmd("cmd:flip_v",            "垂直翻转裁片",           "纸样", "Shift+=",         "Alt+V");
    addCmd("cmd:rot_seg_h",         "选定线段旋转至水平",     "纸样", "-",               "Alt+Left");
    addCmd("cmd:rot_seg_v",         "选定线段旋转至垂直",     "纸样", "Shift+-",         "Alt+Up");
    addCmd("cmd:rotate_ccw_90",     "逆时针旋转 90°",         "纸样", "[",               "[");
    addCmd("cmd:rotate_cw_90",      "顺时针旋转 90°",         "纸样", "]",               "]");
    addCmd("cmd:rotate_ccw_1",      "逆时针微旋 1°",          "纸样", "Ctrl+Left",       "-");
    addCmd("cmd:rotate_ccw_5",      "逆时针微旋 5°",          "纸样", "Ctrl+Shift+Left", "Shift+-");
    addCmd("cmd:rotate_cw_1",       "顺时针微旋 1°",          "纸样", "Ctrl+Right",      "=");
    addCmd("cmd:rotate_cw_5",       "顺时针微旋 5°",          "纸样", "Ctrl+Shift+Right","Shift+=");

    // 4. Seam, Grainline, Walk, Library & Constraints commands
    addCmd("cmd:toggle_sew_cut",    "切换内外缝份主线(F5)",   "缝份", "F5",              "F5");
    addCmd("cmd:swap_sew_cut",      "交换净/毛几何",          "缝份", "Shift+F5",        "Shift+F5");
    addCmd("cmd:convert_all_cut",   "全部切换为毛样主线",     "缝份", "Ctrl+F5",         "Ctrl+F5");
    addCmd("cmd:align_grain",       "按布纹线摆正裁片",       "基线", "Ctrl+/",          "Ctrl+/");
    addCmd("cmd:reset_grain",       "布纹线居中重置",         "基线", "Shift+/",         "Shift+/");
    addCmd("cmd:separate_library",  "从纸样库分离裁片(F9)",   "纸样", "F9",              "F9");
    addCmd("cmd:walk_options",      "步行拼合选项窗口",       "步行", "Ctrl+W",          "Ctrl+W");
    addCmd("cmd:walk_dir",          "切换步行方向",           "步行", "F11",             "F11");
    addCmd("cmd:walk_pivot_cw",     "步行顺时针微调枢轴",     "步行", "Shift+F11",       "Shift+F11");
    addCmd("cmd:walk_pivot_ccw",    "步行逆时针微调枢轴",     "步行", "Ctrl+F11",        "Ctrl+F11");
    addCmd("cmd:walk_notch_both",   "步行双片同时打眼刀",     "步行", "F12",             "F12");
    addCmd("cmd:walk_notch_stat",   "步行固定片打眼刀",       "步行", "Ctrl+F12",        "Ctrl+F12");
    addCmd("cmd:walk_notch_move",   "步行移动片打眼刀",       "步行", "Shift+F12",       "Shift+F12");
    addCmd("cmd:solve_constraints", "全局求解跨片约束",       "约束", "Ctrl+Alt+S",      "Ctrl+Alt+S");

    // 5. Panels & View shortcuts (1 / 3 / 5 / 6 / F10 / F3 tree / UI switch)
    addCmd("panel:piece_bar",       "顶部裁片缩略栏",         "视图与面板", "1",         "1");
    addCmd("panel:piece_tree",      "裁片结构树/纸样库",      "视图与面板", "2",         "F3");
    addCmd("panel:toolbox",         "左侧工具箱面板",         "视图与面板", "3",         "3");
    addCmd("panel:compare_length",  "长度比对停靠面板",       "视图与面板", "5",         "5");
    addCmd("panel:piece_summary",   "裁片总表(BOM)",          "视图与面板", "6",         "6");
    addCmd("panel:pom_table",       "POM 测量尺寸表",         "视图与面板", "7",         "7");
    addCmd("panel:constraints",     "跨片约束管理面板",       "视图与面板", "8",         "8");
    addCmd("panel:view_selection",  "视图与选择过滤器(F10)",  "视图与面板", "F10",       "F10");
    addCmd("cmd:fit_all",           "全景自适应缩放",         "视图与面板", "Home",      "Home");
    addCmd("cmd:switch_ui_mode",    "切换经典 PDS / 现代 UI", "视图与面板", "Ctrl+Alt+U","Ctrl+Alt+U");
    addCmd("cmd:help_guide",        "新手交互指南",           "说明",       "F1",        "F1");
}

const ShortcutBinding* ShortcutProfileManager::findBinding(const std::string& actionId) const {
    for (const auto& b : bindings_) {
        if (b.actionId == actionId) return &b;
    }
    return nullptr;
}

std::string ShortcutProfileManager::effectiveKey(const std::string& actionId) const {
    const auto* b = findBinding(actionId);
    if (!b) return {};
    if (!b->customKey.empty()) return b->customKey;
    return (profile_ == ShortcutProfile::OptitexNative) ? b->optitexKey : b->modernKey;
}

std::string ShortcutProfileManager::resolveActionForKey(const std::string& keySequence) const {
    const std::string norm = normalizeKeySequence(keySequence);
    if (norm.empty()) return {};

    // Pass 1: user custom overrides always win
    for (const auto& b : bindings_) {
        if (!b.customKey.empty() && normalizeKeySequence(b.customKey) == norm) {
            return b.actionId;
        }
    }

    // Pass 2: active profile defaults (only for bindings not overridden to a different key)
    for (const auto& b : bindings_) {
        if (!b.customKey.empty()) continue;
        const std::string& defKey =
            (profile_ == ShortcutProfile::OptitexNative) ? b.optitexKey : b.modernKey;
        if (!defKey.empty() && normalizeKeySequence(defKey) == norm) {
            return b.actionId;
        }
    }

    return {};
}

void ShortcutProfileManager::setCustomKey(const std::string& actionId, const std::string& keySeq) {
    for (auto& b : bindings_) {
        if (b.actionId == actionId) {
            b.customKey = keySeq;
            return;
        }
    }
}

void ShortcutProfileManager::clearCustomKey(const std::string& actionId) {
    setCustomKey(actionId, "");
}

void ShortcutProfileManager::resetCustomKeys() {
    for (auto& b : bindings_) {
        b.customKey.clear();
    }
}

std::unordered_map<std::string, std::string> ShortcutProfileManager::customKeyMap() const {
    std::unordered_map<std::string, std::string> out;
    for (const auto& b : bindings_) {
        if (!b.customKey.empty()) {
            out[b.actionId] = b.customKey;
        }
    }
    return out;
}

std::string ShortcutProfileManager::exportStateJson() const {
    QJsonObject root;
    root.insert(QStringLiteral("profile"), static_cast<int>(profile_));
    root.insert(QStringLiteral("independentOverride"), independentOverride_);

    QJsonObject customObj;
    for (const auto& b : bindings_) {
        if (!b.customKey.empty()) {
            customObj.insert(QString::fromStdString(b.actionId),
                             QString::fromStdString(b.customKey));
        }
    }
    root.insert(QStringLiteral("customKeys"), customObj);

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return std::string(bytes.constData(), static_cast<size_t>(bytes.size()));
}

bool ShortcutProfileManager::importStateJson(const std::string& json) {
    if (json.empty()) return false;
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(json.data(), static_cast<qsizetype>(json.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return false;
    }

    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("profile"))) {
        int pv = root.value(QStringLiteral("profile")).toInt(0);
        profile_ = (pv == static_cast<int>(ShortcutProfile::PatternStudioHabit))
                       ? ShortcutProfile::PatternStudioHabit
                       : ShortcutProfile::OptitexNative;
    }
    if (root.contains(QStringLiteral("independentOverride"))) {
        independentOverride_ = root.value(QStringLiteral("independentOverride")).toBool(false);
    }

    resetCustomKeys();
    const QJsonObject customObj = root.value(QStringLiteral("customKeys")).toObject();
    for (auto it = customObj.begin(); it != customObj.end(); ++it) {
        if (it.value().isString()) {
            setCustomKey(it.key().toStdString(), it.value().toString().toStdString());
        }
    }
    return true;
}

} // namespace pds::tools
