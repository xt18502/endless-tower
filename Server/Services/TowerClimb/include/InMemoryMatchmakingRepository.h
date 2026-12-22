#pragma once

#include "IMatchmakingRepository.h"

#include <mutex>
#include <unordered_map>
#include <unordered_set>

// 内存实现：默认测试实现，也是无 MySQL 时的降级实现。
class InMemoryMatchmakingRepository final : public IMatchmakingRepository
{
public:
    const char* Name() const override { return "InMemory"; }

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
    static std::string GateKey(uint64_t steam_id, const std::string& tower_id)
    {
        return std::to_string(steam_id) + "|" + tower_id;
    }

    static std::string BlockKey(uint64_t owner, uint64_t target)
    {
        return std::to_string(owner) + "|" + std::to_string(target);
    }

    bool IsBlockedLocked(uint64_t a, uint64_t b) const;
    void ExpireStaleLocked(uint64_t steam_id, uint64_t now);
    bool TryFormMatchLocked(MatchTicketRecord& ticket, uint64_t now);
    bool HasRecentCancelLocked(uint64_t steam_id, uint64_t now) const;
    uint64_t LatestExpiryLocked(uint64_t steam_id, const std::string& tower_id) const;

    std::mutex mutex_;
    std::unordered_map<std::string, MatchTicketRecord> tickets_;
    std::unordered_map<std::string, MatchFoundRecord> matches_;
    std::unordered_map<std::string, BlockRecord> blocks_;
    std::unordered_set<std::string> gates_;
    std::unordered_map<uint64_t, uint32_t> max_floors_;
    std::unordered_map<std::string, bool> seasons_;
    uint64_t next_sequence_ = 1;
};
