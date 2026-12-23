#pragma once

#include "CosmeticTypes.h"

#include <cstdint>
#include <string>
#include <vector>

// 外观目录：唯一数据源是 Config/cosmetic_catalog.json（与 skill_variants.json 同目录）。
// 文件缺失或解析失败只告警并返回空目录，不在代码里内置任何条目。
class CosmeticCatalog
{
public:
    CosmeticCatalog() = default;
    CosmeticCatalog(std::vector<CosmeticCatalogEntryRecord> entries, uint32_t content_version);

    uint32_t ContentVersion() const { return content_version_; }
    const std::vector<CosmeticCatalogEntryRecord>& Entries() const { return entries_; }

    bool Find(const std::string& cosmetic_id, CosmeticCatalogEntryRecord* out) const;

    // 显式路径为空时依次查找 Config/cosmetic_catalog.json 等候选路径，
    // 并支持 ENDLESS_TOWER_COSMETIC_CATALOG 覆盖。
    static CosmeticCatalog LoadFromFile(const std::string& explicit_path = "");

private:
    std::vector<CosmeticCatalogEntryRecord> entries_;
    uint32_t content_version_ = 0;
};
