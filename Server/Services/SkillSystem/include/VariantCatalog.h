#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

// 8002 变体配置：配置表为每个变体标注 season_id，空值（null/省略）表示常驻变体。
// 判定优先读配置；配置缺失、解析失败或未收录该变体时，回退 variant_id >= 1000 的号段规则。
// 配置带 "placeholder": true 时视为占位内容，加载即打 WARN，正式内容回填后必须去掉该字段。
class VariantCatalog
{
public:
    VariantCatalog() = default;
    explicit VariantCatalog(std::unordered_map<uint32_t, uint32_t> season_by_variant,
                            bool placeholder = false);

    bool IsSeasonVariant(uint32_t variant_id) const;
    bool IsPlaceholder() const { return placeholder_; }

    // 从 JSON 文件加载；显式路径为空时按 Config/skill_variants.json 等候选路径查找，
    // 并支持 ENDLESS_TOWER_VARIANT_CONFIG 覆盖。文件缺失或解析失败返回空目录（全部走号段兜底）。
    static VariantCatalog LoadFromFile(const std::string& explicit_path = "");

private:
    // variant_id -> season_id，0 表示常驻变体
    std::unordered_map<uint32_t, uint32_t> season_by_variant_;
    bool placeholder_ = false;
};
