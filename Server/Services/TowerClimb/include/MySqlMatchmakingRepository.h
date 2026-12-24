#pragma once

#include "IMatchmakingRepository.h"
#include "TowerGateCatalog.h"

#include <memory>

// MySQL 实现：表结构见 DataLayer/MySQL/migrations/005_matchmaking.sql，
// 依赖 player_blocklist / tower_gate_unlock / player_tower_progress。
class MySqlMatchmakingRepository final : public IMatchmakingRepository
{
public:
    // 塔门查询按配置里的 tower_id -> gate_id 取门，不再固定 gate_id=1
    explicit MySqlMatchmakingRepository(std::shared_ptr<const TowerGateCatalog> gate_catalog);
    const char* Name() const override { return "MySQL"; }

    TicketResult CreateTicket(const CreateTicketParams& params) override;
    TicketResult GetStatus(uint64_t steam_id, const std::string& ticket_id) override;
    CancelTicketResult Cancel(uint64_t steam_id, const std::string& ticket_id) override;
    RespondResult Respond(uint64_t steam_id, const std::string& match_id, bool accepted) override;

    BlockResult Block(uint64_t steam_id, uint64_t target_steam_id,
                      const std::string& reason) override;
    UnblockResult Unblock(uint64_t steam_id, uint64_t target_steam_id) override;
    std::vector<BlockRecord> GetBlocklist(uint64_t steam_id) override;

    bool IsGateOpen(uint64_t steam_id, const std::string& tower_id) override;
    uint32_t GetPlayerMaxFloor(uint64_t steam_id) override;
    bool IsSeasonOpen(const std::string& tower_id) override;

    void SeedGate(uint64_t steam_id, const std::string& tower_id, bool open) override;
    void SeedMaxFloor(uint64_t steam_id, uint32_t floor) override;
    void SeedSeasonOpen(const std::string& tower_id, bool open) override;

private:
    std::shared_ptr<const TowerGateCatalog> gate_catalog_;
};
