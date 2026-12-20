#pragma once

#include <cstdint>
#include <vector>

// 基础等级数值基线（角色成长模块详细设计 3.1.1）：
//   - 等级范围 1~100，每级固定发放 5 点属性点；
//   - 满级累计 495 点 = (100 - 1) * 5，1 级新建角色可用点数为 0；
//   - 升级经验曲线：1 级升 2 级需 100 经验，
//     1~50 级每级 ×1.05、51~80 级每级 ×1.10、81~100 级每级 ×1.15。
// 经验用整数定点（×105/100 等）计算，避免浮点误差导致客户端/服务端判定不一致。
struct LevelExpTable
{
    uint32_t level = 1;
    uint64_t required_exp = 0;   // 达到该等级所需的累计经验
};

class LevelManager
{
public:
    static LevelManager& Instance();

    bool Initialize();
    void Shutdown();

    uint32_t GetMaxBaseLevel() const { return max_base_level_; }
    uint32_t GetPointsPerLevel() const { return points_per_level_; }

    // 达到指定等级所需的累计经验（等级 1 为 0）
    uint64_t GetExpRequiredForLevel(uint32_t level) const;
    // 指定等级累计获得的属性点（等级 1 为 0，等级 100 为 495）
    uint32_t GetTotalPointsForLevel(uint32_t level) const;
    // 按累计经验换算等级，结果落在 [1, 100]
    uint32_t CalculateLevelFromExp(uint64_t total_exp) const;
    // 是否满足升到下一级的经验
    bool CanLevelUp(uint32_t current_level, uint64_t total_exp) const;
    // 距离下一级还差多少经验（满级返回 0）
    uint32_t GetExpToNextLevel(uint32_t current_level, uint64_t current_exp) const;

private:
    LevelManager() = default;
    ~LevelManager() = default;
    LevelManager(const LevelManager&) = delete;
    LevelManager& operator=(const LevelManager&) = delete;

    void BuildExpTable();

    std::vector<LevelExpTable> exp_table_;
    uint32_t max_base_level_ = 100;
    uint32_t points_per_level_ = 5;
};
