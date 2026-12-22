#pragma once

#include "MatchmakingTypes.h"

// 8003 匹配域持久化抽象：内存实现用于测试/无 MySQL 降级，MySQL 实现见
// MySqlMatchmakingRepository（表结构见 DataLayer/MySQL/migrations/005_matchmaking.sql）。
class IMatchmakingRepository
{
public:
    virtual ~IMatchmakingRepository() = default;

    virtual const char* Name() const = 0;

    // ---------- 票据 ----------
    virtual TicketResult CreateTicket(const CreateTicketParams& params) = 0;
    virtual TicketResult GetStatus(uint64_t steam_id, const std::string& ticket_id) = 0;
    virtual CancelTicketResult Cancel(uint64_t steam_id, const std::string& ticket_id) = 0;
    virtual RespondResult Respond(uint64_t steam_id, const std::string& match_id, bool accepted) = 0;

    // ---------- 拉黑 ----------
    virtual BlockResult Block(uint64_t steam_id, uint64_t target_steam_id,
                              const std::string& reason) = 0;
    virtual UnblockResult Unblock(uint64_t steam_id, uint64_t target_steam_id) = 0;
    virtual std::vector<BlockRecord> GetBlocklist(uint64_t steam_id) = 0;

    // ---------- 发起校验数据源 ----------
    virtual bool IsGateOpen(uint64_t steam_id, const std::string& tower_id) = 0;
    virtual uint32_t GetPlayerMaxFloor(uint64_t steam_id) = 0;
    virtual bool IsSeasonOpen(const std::string& tower_id) = 0;

    // ---------- 测试/运营种子 ----------
    virtual void SeedGate(uint64_t steam_id, const std::string& tower_id, bool open) = 0;
    virtual void SeedMaxFloor(uint64_t steam_id, uint32_t floor) = 0;
    virtual void SeedSeasonOpen(const std::string& tower_id, bool open) = 0;
};
