#pragma once

#include "pds_tools/tools_export.hpp"
#include <string>
#include <unordered_map>
#include <vector>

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
    ShortcutProfileManager();

    ShortcutProfile profile() const { return profile_; }
    void setProfile(ShortcutProfile p);

    bool isIndependentOverride() const { return independentOverride_; }
    void setIndependentOverride(bool on) { independentOverride_ = on; }

    std::string effectiveKey(const std::string& actionId) const;
    std::string resolveActionForKey(const std::string& keySequence) const;
    const ShortcutBinding* findBinding(const std::string& actionId) const;

    void setCustomKey(const std::string& actionId, const std::string& keySeq);
    void clearCustomKey(const std::string& actionId);
    void resetCustomKeys();

    const std::vector<ShortcutBinding>& allBindings() const { return bindings_; }
    std::unordered_map<std::string, std::string> customKeyMap() const;

    // JSON serialization for QSettings persistence
    std::string exportStateJson() const;
    bool importStateJson(const std::string& json);

    // Canonical key normalization (e.g. "Control+Shift+M" -> "ctrl+shift+m")
    static std::string normalizeKeySequence(const std::string& keySeq);

private:
    void initDefaultBindings();

    ShortcutProfile profile_ = ShortcutProfile::OptitexNative;
    bool independentOverride_ = false;
    std::vector<ShortcutBinding> bindings_;
};

} // namespace pds::tools
