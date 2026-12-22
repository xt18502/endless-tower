#include "InMemoryMatchmakingRepository.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"

#include <algorithm>

namespace
{
std::string MakeTicketId(uint64_t steam_id, uint64_t now, uint64_t sequence)
{
    return "tk-" + std::to_string(steam_id) + "-" + std::to_string(now) + "-" +
           std::to_string(sequence);
}

std::string MakeMatchId(uint64_t steam_id, uint64_t now, uint64_t sequence)
{
    return "match-" + std::to_string(steam_id) + "-" + std::to_string(now) + "-" +
           std::to_string(sequence);
}
}

bool InMemoryMatchmakingRepository::IsBlockedLocked(uint64_t a, uint64_t b) const
{
    return blocks_.find(BlockKey(a, b)) != blocks_.end() ||
           blocks_.find(BlockKey(b, a)) != blocks_.end();
}

void InMemoryMatchmakingRepository::ExpireStaleLocked(uint64_t steam_id, uint64_t now)
{
    for (auto& entry : tickets_)
    {
        MatchTicketRecord& ticket = entry.second;
        if (ticket.steam_id == steam_id && ticket.status == MATCH_TICKET_QUEUED &&
            ticket.expires_at <= now)
        {
            ticket.status = MATCH_TICKET_EXPIRED;
        }
    }
}

bool InMemoryMatchmakingRepository::HasRecentCancelLocked(uint64_t steam_id, uint64_t now) const
{
    for (const auto& entry : tickets_)
    {
        const MatchTicketRecord& ticket = entry.second;
        if (ticket.steam_id == steam_id && ticket.status == MATCH_TICKET_CANCELLED &&
            ticket.cancelled_at + MATCH_CANCEL_COOLDOWN_SECONDS > now)
        {
            return true;
        }
    }
    return false;
}

uint64_t InMemoryMatchmakingRepository::LatestExpiryLocked(uint64_t steam_id,
                                                           const std::string& tower_id) const
{
    uint64_t latest = 0;
    for (const auto& entry : tickets_)
    {
        const MatchTicketRecord& ticket = entry.second;
        if (ticket.steam_id == steam_id && ticket.tower_id == tower_id &&
            ticket.status == MATCH_TICKET_EXPIRED && ticket.expires_at > latest)
        {
            latest = ticket.expires_at;
        }
    }
    return latest;
}

bool InMemoryMatchmakingRepository::TryFormMatchLocked(MatchTicketRecord& ticket, uint64_t now)
{
    std::vector<std::string> group{ticket.ticket_id};

    if (ticket.party_size > 1)
    {
        std::vector<const MatchTicketRecord*> candidates;
        for (const auto& entry : tickets_)
        {
            const MatchTicketRecord& other = entry.second;
            if (other.ticket_id == ticket.ticket_id || other.status != MATCH_TICKET_QUEUED ||
                other.expires_at <= now || other.tower_id != ticket.tower_id ||
                other.mode != ticket.mode || other.party_size != ticket.party_size)
            {
                continue;
            }
            candidates.push_back(&other);
        }

        std::sort(candidates.begin(), candidates.end(),
                  [](const MatchTicketRecord* a, const MatchTicketRecord* b) {
                      if (a->created_at != b->created_at) return a->created_at < b->created_at;
                      return a->ticket_id < b->ticket_id;
                  });

        for (const MatchTicketRecord* candidate : candidates)
        {
            if (group.size() >= ticket.party_size)
            {
                break;
            }

            bool conflict = false;
            for (const auto& member_id : group)
            {
                const auto& member = tickets_.at(member_id);
                if (IsBlockedLocked(member.steam_id, candidate->steam_id))
                {
                    conflict = true;
                    break;
                }
            }
            if (!conflict)
            {
                group.push_back(candidate->ticket_id);
            }
        }
    }

    if (group.size() < ticket.party_size)
    {
        return false;
    }

    MatchFoundRecord match;
    match.match_id = MakeMatchId(ticket.steam_id, now, next_sequence_++);
    match.ticket_id = ticket.ticket_id;
    match.tower_id = ticket.tower_id;
    match.tower_floor = ticket.tower_floor;
    match.status = 0;
    match.created_at = now;
    match.confirm_deadline = now + MATCH_CONFIRM_TIMEOUT_SECONDS;

    for (const auto& ticket_id : group)
    {
        MatchTicketRecord& member = tickets_.at(ticket_id);
        member.status = MATCH_TICKET_MATCHED;
        member.match_id = match.match_id;
        match.steam_ids.push_back(member.steam_id);
    }

    matches_[match.match_id] = match;
    ticket = tickets_.at(ticket.ticket_id);
    return true;
}

TicketResult InMemoryMatchmakingRepository::CreateTicket(const CreateTicketParams& params)
{
    std::lock_guard<std::mutex> lock(mutex_);
    TicketResult result;
    const uint64_t now = GetCurrentTimestamp();

    ExpireStaleLocked(params.steam_id, now);

    if (HasRecentCancelLocked(params.steam_id, now))
    {
        result.error_code = ErrorCode::MATCH_COOLDOWN;
        return result;
    }

    const uint64_t last_expiry = LatestExpiryLocked(params.steam_id, params.tower_id);
    if (last_expiry != 0 && last_expiry + MATCH_RETRY_INTERVAL_SECONDS > now)
    {
        result.error_code = ErrorCode::MATCH_RETRY_TOO_SOON;
        return result;
    }

    // 同一玩家已有排队票据时直接返回，避免重复排队
    for (const auto& entry : tickets_)
    {
        const MatchTicketRecord& existing = entry.second;
        if (existing.steam_id == params.steam_id && existing.status == MATCH_TICKET_QUEUED &&
            existing.expires_at > now)
        {
            result.ticket = existing;
            return result;
        }
    }

    MatchTicketRecord ticket;
    ticket.ticket_id = MakeTicketId(params.steam_id, now, next_sequence_++);
    ticket.steam_id = params.steam_id;
    ticket.tower_id = params.tower_id;
    ticket.tower_floor = params.tower_floor;
    ticket.start_floor = params.start_floor;
    ticket.mode = params.mode;
    ticket.party_id = params.party_id;
    ticket.party_size = params.party_size;
    ticket.power_score = params.power_score;
    ticket.selected_tags = params.selected_tags;
    ticket.status = MATCH_TICKET_QUEUED;
    ticket.created_at = now;
    ticket.expires_at = now + MATCH_TICKET_TIMEOUT_SECONDS;

    tickets_[ticket.ticket_id] = ticket;

    if (TryFormMatchLocked(ticket, now))
    {
        result.matched = true;
        result.match = matches_.at(ticket.match_id);
    }
    result.ticket = ticket;
    return result;
}

TicketResult InMemoryMatchmakingRepository::GetStatus(uint64_t steam_id,
                                                      const std::string& ticket_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    TicketResult result;
    const uint64_t now = GetCurrentTimestamp();
    ExpireStaleLocked(steam_id, now);

    auto ticket = tickets_.find(ticket_id);
    if (ticket == tickets_.end() || ticket->second.steam_id != steam_id)
    {
        result.error_code = ErrorCode::MATCH_TICKET_NOT_FOUND;
        return result;
    }

    result.ticket = ticket->second;
    if (!ticket->second.match_id.empty())
    {
        auto match = matches_.find(ticket->second.match_id);
        if (match != matches_.end())
        {
            result.match = match->second;
            result.matched = true;
        }
    }
    return result;
}

CancelTicketResult InMemoryMatchmakingRepository::Cancel(uint64_t steam_id,
                                                         const std::string& ticket_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    CancelTicketResult result;
    const uint64_t now = GetCurrentTimestamp();

    auto ticket = tickets_.find(ticket_id);
    if (ticket == tickets_.end() || ticket->second.steam_id != steam_id)
    {
        result.error_code = ErrorCode::MATCH_TICKET_NOT_FOUND;
        return result;
    }
    if (ticket->second.status != MATCH_TICKET_QUEUED)
    {
        result.error_code = ErrorCode::MATCH_INVALID_STATE;
        return result;
    }

    ticket->second.status = MATCH_TICKET_CANCELLED;
    ticket->second.cancelled_at = now;
    result.cooldown_until = now + MATCH_CANCEL_COOLDOWN_SECONDS;
    return result;
}

RespondResult InMemoryMatchmakingRepository::Respond(uint64_t steam_id, const std::string& match_id,
                                                     bool accepted)
{
    std::lock_guard<std::mutex> lock(mutex_);
    RespondResult result;
    const uint64_t now = GetCurrentTimestamp();

    auto match = matches_.find(match_id);
    if (match == matches_.end())
    {
        result.error_code = ErrorCode::MATCH_TICKET_NOT_FOUND;
        return result;
    }
    if (match->second.status != 0)
    {
        result.error_code = ErrorCode::MATCH_INVALID_STATE;
        return result;
    }
    if (std::find(match->second.steam_ids.begin(), match->second.steam_ids.end(), steam_id) ==
        match->second.steam_ids.end())
    {
        result.error_code = ErrorCode::INVALID_PARAMETER;
        return result;
    }

    if (accepted)
    {
        match->second.status = 1;
        match->second.run_id = "run-" + match_id;
        for (const auto& id : match->second.steam_ids)
        {
            for (auto& entry : tickets_)
            {
                if (entry.second.steam_id == id && entry.second.match_id == match_id)
                {
                    entry.second.status = MATCH_TICKET_MATCHED;
                }
            }
        }
        result.run_id = match->second.run_id;
    }
    else
    {
        match->second.status = 2;
        for (auto& entry : tickets_)
        {
            if (entry.second.match_id != match_id)
            {
                continue;
            }
            if (entry.second.steam_id == steam_id)
            {
                entry.second.status = MATCH_TICKET_REJECTED;
            }
            else
            {
                // 其余成员放回队列，重新等待
                entry.second.status = MATCH_TICKET_QUEUED;
                entry.second.match_id.clear();
                entry.second.expires_at = now + MATCH_TICKET_TIMEOUT_SECONDS;
            }
        }
    }

    result.match = match->second;
    return result;
}

BlockResult InMemoryMatchmakingRepository::Block(uint64_t steam_id, uint64_t target_steam_id,
                                                 const std::string& reason)
{
    std::lock_guard<std::mutex> lock(mutex_);
    BlockResult result;
    if (steam_id == target_steam_id)
    {
        result.error_code = ErrorCode::INVALID_PARAMETER;
        return result;
    }

    const std::string key = BlockKey(steam_id, target_steam_id);
    auto existing = blocks_.find(key);
    if (existing != blocks_.end())
    {
        result.entry = existing->second;
        result.already_blocked = true;
        return result;
    }

    BlockRecord record;
    record.owner_steam_id = steam_id;
    record.blocked_steam_id = target_steam_id;
    record.reason = reason;
    record.created_at = GetCurrentTimestamp();
    blocks_[key] = record;
    result.entry = record;
    return result;
}

UnblockResult InMemoryMatchmakingRepository::Unblock(uint64_t steam_id, uint64_t target_steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    UnblockResult result;
    result.removed = blocks_.erase(BlockKey(steam_id, target_steam_id)) > 0;
    return result;
}

std::vector<BlockRecord> InMemoryMatchmakingRepository::GetBlocklist(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<BlockRecord> records;
    for (const auto& entry : blocks_)
    {
        if (entry.second.owner_steam_id == steam_id)
        {
            records.push_back(entry.second);
        }
    }
    std::sort(records.begin(), records.end(), [](const BlockRecord& a, const BlockRecord& b) {
        if (a.created_at != b.created_at) return a.created_at < b.created_at;
        return a.blocked_steam_id < b.blocked_steam_id;
    });
    return records;
}

bool InMemoryMatchmakingRepository::IsGateOpen(uint64_t steam_id, const std::string& tower_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return gates_.find(GateKey(steam_id, tower_id)) != gates_.end();
}

uint32_t InMemoryMatchmakingRepository::GetPlayerMaxFloor(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = max_floors_.find(steam_id);
    return it == max_floors_.end() ? 0 : it->second;
}

bool InMemoryMatchmakingRepository::IsSeasonOpen(const std::string& tower_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = seasons_.find(tower_id);
    // 未配置时默认开放，由 8005 后续接入真实开关
    return it == seasons_.end() ? true : it->second;
}

void InMemoryMatchmakingRepository::SeedGate(uint64_t steam_id, const std::string& tower_id,
                                             bool open)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string key = GateKey(steam_id, tower_id);
    if (open)
    {
        gates_.insert(key);
    }
    else
    {
        gates_.erase(key);
    }
}

void InMemoryMatchmakingRepository::SeedMaxFloor(uint64_t steam_id, uint32_t floor)
{
    std::lock_guard<std::mutex> lock(mutex_);
    max_floors_[steam_id] = floor;
}

void InMemoryMatchmakingRepository::SeedSeasonOpen(const std::string& tower_id, bool open)
{
    std::lock_guard<std::mutex> lock(mutex_);
    seasons_[tower_id] = open;
}
