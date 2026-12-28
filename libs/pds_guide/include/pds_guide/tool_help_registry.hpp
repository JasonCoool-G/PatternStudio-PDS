#pragma once

#include "pds_guide/guide_export.hpp"
#include <string>
#include <vector>

namespace pds::guide {

struct ToolHelpItem {
    std::string id;
    std::string titleZh;
    std::string titleEn;
    std::string shortcut;
    std::string category;
    std::string summary;
    std::vector<std::string> steps;
    std::string tips;
};

class PDS_GUIDE_API ToolHelpRegistry {
public:
    static const ToolHelpRegistry& instance();

    const ToolHelpItem* find(const std::string& id) const;
    const std::vector<ToolHelpItem>& allItems() const { return items_; }
    std::vector<ToolHelpItem> search(const std::string& query) const;

private:
    ToolHelpRegistry();
    std::vector<ToolHelpItem> items_;
};

} // namespace pds::guide
