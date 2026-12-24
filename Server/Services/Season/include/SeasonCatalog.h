#pragma once

#include "SeasonTypes.h"

#include <cstdint>
#include <string>
#include <vector>

// 赛季定义目录：唯一数据源是 Config/season_config.json。
// 文件缺失或解析失败只告警并返回空目录，不在代码里内置任何赛季或任务。
// 配置带 "placeholder": true 时视为占位内容，加载即打 WARN，正式内容回填后必须去掉该字段。
class SeasonCatalog
{
public:
    SeasonCatalog() = default;
    SeasonCatalog(std::vector<SeasonDefinition> seasons, uint32_t current_season_id,
                  bool placeholder = false);

    bool HasConfig() const { return Current() != nullptr; }
    bool IsPlaceholder() const { return placeholder_; }
    const SeasonDefinition* Current() const;
    const SeasonDefinition* Find(uint32_t season_id) const;
    const std::vector<SeasonDefinition>& Seasons() const { return seasons_; }

    // 显式路径为空时依次查找 Config/season_config.json 等候选路径，
    // 并支持 ENDLESS_TOWER_SEASON_CONFIG 覆盖。
    static SeasonCatalog LoadFromFile(const std::string& explicit_path = "");

private:
    std::vector<SeasonDefinition> seasons_;
    uint32_t current_season_id_ = 0;
    bool placeholder_ = false;
};
