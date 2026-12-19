#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// gRPC 1.30（Ubuntu 22.04）里 grpc::Channel 是 typedef，不能前置声明成 class；
// 统一包含官方头文件，避免新老版本差异。
#include <grpcpp/channel.h>

// 赛季重置同步编排（D-07）。
//
// 顺序固定（文档 3.1.1 第（5）节）：
//   1 冻结赛季（Season 自身）→ 2 排名快照 → 3 生成领奖单
//   → 4 角色成长 → 5 技能体系 → 6 道具 → 7 共鸣 → 8 爬塔 → 9 开启新赛季
//
// 幂等与续跑：
//   - 每一步的幂等键为 season:reset:{season_id}:{step}（Common/SeasonReset，Redis Hash，TTL 7 天），
//     第 4~8 步按玩家维度写 field，第 1/2/3/9 步的 field 固定为 season；
//   - 进度写 season:reset:{season_id}:progress，失败时保留最后成功的步骤号，
//     用同一 season_id 重新调用即从失败步骤续跑，已完成步骤不会重复执行；
//   - 任一步失败立即中止，不回滚已完成步骤（文档要求只能向前修复），并写 ERROR 日志（trace_id=season_id）。
class SeasonResetOrchestrator
{
public:
    static SeasonResetOrchestrator& Instance();

    // 同步执行 1~9 步；返回 false 时 error 带失败步骤与原因
    bool Run(uint32_t season_id, std::string& error);

    // 执行单步（供 SeasonService 的编排接口复用，幂等语义与 Run 一致）
    bool RunStep(uint32_t season_id, uint32_t step, std::string& error);

    // 下游地址解析/通道缓存（SeasonService 领奖时也要直调 ItemService）
    std::string ResolveTarget(const std::string& service_name);
    std::shared_ptr<grpc::Channel> ChannelFor(const std::string& service_name);

private:
    SeasonResetOrchestrator() = default;
    ~SeasonResetOrchestrator() = default;
    SeasonResetOrchestrator(const SeasonResetOrchestrator&) = delete;
    SeasonResetOrchestrator& operator=(const SeasonResetOrchestrator&) = delete;

    bool FreezeSeason(uint32_t season_id, std::string& error);
    bool SnapshotRanking(uint32_t season_id, std::string& error);
    bool GenerateRewardClaims(uint32_t season_id, std::string& error);
    bool OpenNextSeason(uint32_t season_id, std::string& error);

    // 第 4~8 步：按参与者逐个调用下游重置接口
    bool ResetPlayers(uint32_t season_id, uint32_t step, std::string& error);

    std::vector<uint64_t> LoadParticipants(uint32_t season_id);
};
