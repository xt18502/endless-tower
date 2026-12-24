#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

// 塔门映射目录：唯一数据源是 Config/tower_gate_map.json（tower_id -> gate_id）。
// 门的归属只以本配置为准；未收录的塔视为「没有可用塔门」，调用方一律拒绝（fail-closed）。
class TowerGateCatalog
{
public:
    TowerGateCatalog() = default;
    explicit TowerGateCatalog(std::unordered_map<std::string, uint32_t> gate_by_tower);

    // 命中返回 true 并写入 gate_id；未收录该塔返回 false。
    bool FindGateId(const std::string& tower_id, uint32_t* gate_id) const;
    // 目标门是否确实归属该塔：tower_id 已收录且配置的 gate_id 与入参一致。
    bool Owns(const std::string& tower_id, uint32_t gate_id) const;

    bool Empty() const { return gate_by_tower_.empty(); }
    std::size_t Size() const { return gate_by_tower_.size(); }

    // 显式路径为空时依次查找 Config/tower_gate_map.json 等候选路径，
    // 并支持 ENDLESS_TOWER_GATE_CONFIG 覆盖。文件缺失或解析失败返回空目录。
    static TowerGateCatalog LoadFromFile(const std::string& explicit_path = "");

private:
    std::unordered_map<std::string, uint32_t> gate_by_tower_;
};
