#include "MySqlMatchmakingRepository.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <sstream>
#include <utility>

namespace
{
constexpr const char* kTicketColumns =
    "ticket_id, steam_id, tower_id, tower_floor, start_floor, mode, party_id, party_size, "
    "power_score, selected_tags, status, match_id, created_at, expires_at, cancelled_at";

constexpr const char* kMatchColumns =
    "match_id, ticket_id, tower_id, tower_floor, steam_ids, status, run_id, created_at, "
    "confirm_deadline";

std::string Escape(DBConnection* conn, const std::string& value)
{
    return "'" + conn->EscapeString(value) + "'";
}

std::vector<uint64_t> ParseIds(const std::string& text)
{
    std::vector<uint64_t> ids;
    std::stringstream stream(text);
    std::string token;
    while (std::getline(stream, token, ','))
    {
        if (!token.empty())
        {
            ids.push_back(std::stoull(token));
        }
    }
    return ids;
}

std::string JoinIds(const std::vector<uint64_t>& ids)
{
    std::ostringstream oss;
    for (size_t i = 0; i < ids.size(); ++i)
    {
        if (i > 0) oss << ",";
        oss << ids[i];
    }
    return oss.str();
}

std::string JoinTags(const std::vector<uint32_t>& tags)
{
    std::ostringstream oss;
    for (size_t i = 0; i < tags.size(); ++i)
    {
        if (i > 0) oss << ",";
        oss << tags[i];
    }
    return oss.str();
}

std::vector<uint32_t> ParseTags(const std::string& text)
{
    std::vector<uint32_t> tags;
    std::stringstream stream(text);
    std::string token;
    while (std::getline(stream, token, ','))
    {
        if (!token.empty())
        {
            tags.push_back(static_cast<uint32_t>(std::stoul(token)));
        }
    }
    return tags;
}

std::atomic<uint64_t> g_sequence{1};

std::string MakeTicketId(uint64_t steam_id, uint64_t now)
{
    // 同一秒内重复发起也要保证票据 ID 唯一
    return "tk-" + std::to_string(steam_id) + "-" + std::to_string(now) + "-" +
           std::to_string(g_sequence.fetch_add(1));
}

std::string MakeMatchId(uint64_t steam_id, uint64_t now)
{
    return "match-" + std::to_string(steam_id) + "-" + std::to_string(now) + "-" +
           std::to_string(g_sequence.fetch_add(1));
}

MatchTicketRecord ReadTicket(MYSQL_ROW row)
{
    MatchTicketRecord ticket;
    ticket.ticket_id = row[0] ? row[0] : "";
    ticket.steam_id = row[1] ? std::stoull(row[1]) : 0;
    ticket.tower_id = row[2] ? row[2] : "";
    ticket.tower_floor = row[3] ? static_cast<uint32_t>(std::stoul(row[3])) : 0;
    ticket.start_floor = row[4] ? static_cast<uint32_t>(std::stoul(row[4])) : 0;
    ticket.mode = row[5] ? static_cast<uint32_t>(std::stoul(row[5])) : 0;
    ticket.party_id = row[6] ? row[6] : "";
    ticket.party_size = row[7] ? static_cast<uint32_t>(std::stoul(row[7])) : 1;
    ticket.power_score = row[8] ? static_cast<uint32_t>(std::stoul(row[8])) : 0;
    ticket.selected_tags = row[9] ? ParseTags(row[9]) : std::vector<uint32_t>{};
    ticket.status = row[10] ? static_cast<uint32_t>(std::stoul(row[10])) : 0;
    ticket.match_id = row[11] ? row[11] : "";
    ticket.created_at = row[12] ? std::stoull(row[12]) : 0;
    ticket.expires_at = row[13] ? std::stoull(row[13]) : 0;
    ticket.cancelled_at = row[14] ? std::stoull(row[14]) : 0;
    return ticket;
}

MatchFoundRecord ReadMatch(MYSQL_ROW row)
{
    MatchFoundRecord match;
    match.match_id = row[0] ? row[0] : "";
    match.ticket_id = row[1] ? row[1] : "";
    match.tower_id = row[2] ? row[2] : "";
    match.tower_floor = row[3] ? static_cast<uint32_t>(std::stoul(row[3])) : 0;
    match.steam_ids = row[4] ? ParseIds(row[4]) : std::vector<uint64_t>{};
    match.status = row[5] ? static_cast<uint32_t>(std::stoul(row[5])) : 0;
    match.run_id = row[6] ? row[6] : "";
    match.created_at = row[7] ? std::stoull(row[7]) : 0;
    match.confirm_deadline = row[8] ? std::stoull(row[8]) : 0;
    return match;
}

bool QueryTicket(DBConnection* conn, const std::string& ticket_id, MatchTicketRecord& ticket)
{
    const std::string sql = std::string("SELECT ") + kTicketColumns + " FROM match_ticket WHERE ticket_id = " +
                            Escape(conn, ticket_id);
    if (!conn->Query(sql))
    {
        return false;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return false;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    const bool found = row != nullptr;
    if (found)
    {
        ticket = ReadTicket(row);
    }
    mysql_free_result(result);
    return found;
}

bool QueryMatch(DBConnection* conn, const std::string& match_id, MatchFoundRecord& match)
{
    const std::string sql = std::string("SELECT ") + kMatchColumns + " FROM match_found WHERE match_id = " +
                            Escape(conn, match_id);
    if (!conn->Query(sql))
    {
        return false;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return false;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    const bool found = row != nullptr;
    if (found)
    {
        match = ReadMatch(row);
    }
    mysql_free_result(result);
    return found;
}

bool BlockedBetween(DBConnection* conn, uint64_t a, uint64_t b)
{
    const std::string sql =
        "SELECT COUNT(*) FROM player_blocklist WHERE (owner_steam_id = " + std::to_string(a) +
        " AND blocked_steam_id = " + std::to_string(b) + ") OR (owner_steam_id = " +
        std::to_string(b) + " AND blocked_steam_id = " + std::to_string(a) + ")";
    if (!conn->Query(sql))
    {
        return false;
    }
    MYSQL_RES* result = conn->GetResult();
    uint64_t count = 0;
    if (result != nullptr)
    {
        MYSQL_ROW row = mysql_fetch_row(result);
        count = row != nullptr && row[0] != nullptr ? std::stoull(row[0]) : 0;
        mysql_free_result(result);
    }
    return count > 0;
}
}

MySqlMatchmakingRepository::MySqlMatchmakingRepository(
    std::shared_ptr<const TowerGateCatalog> gate_catalog)
    : gate_catalog_(std::move(gate_catalog))
{
}

TicketResult MySqlMatchmakingRepository::CreateTicket(const CreateTicketParams& params)
{
    TicketResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const uint64_t now = GetCurrentTimestamp();
    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    conn->Execute("UPDATE match_ticket SET status = " + std::to_string(MATCH_TICKET_EXPIRED) +
                  " WHERE steam_id = " + std::to_string(params.steam_id) + " AND status = " +
                  std::to_string(MATCH_TICKET_QUEUED) + " AND expires_at <= " + std::to_string(now));

    // 取消后 30 秒冷却
    uint64_t cooldown_count = 0;
    const std::string cooldown_sql =
        "SELECT COUNT(*) FROM match_ticket WHERE steam_id = " + std::to_string(params.steam_id) +
        " AND status = " + std::to_string(MATCH_TICKET_CANCELLED) + " AND cancelled_at + " +
        std::to_string(MATCH_CANCEL_COOLDOWN_SECONDS) + " > " + std::to_string(now);
    if (conn->Query(cooldown_sql))
    {
        MYSQL_RES* cooldown_result = conn->GetResult();
        if (cooldown_result != nullptr)
        {
            MYSQL_ROW row = mysql_fetch_row(cooldown_result);
            cooldown_count = row != nullptr && row[0] != nullptr ? std::stoull(row[0]) : 0;
            mysql_free_result(cooldown_result);
        }
    }
    if (cooldown_count > 0)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::MATCH_COOLDOWN;
        return result;
    }

    // 超时后 10 秒重试间隔
    uint64_t last_expiry = 0;
    const std::string retry_sql =
        "SELECT COALESCE(MAX(expires_at), 0) FROM match_ticket WHERE steam_id = " +
        std::to_string(params.steam_id) + " AND tower_id = " + Escape(conn.get(), params.tower_id) +
        " AND status = " + std::to_string(MATCH_TICKET_EXPIRED);
    if (conn->Query(retry_sql))
    {
        MYSQL_RES* retry_result = conn->GetResult();
        if (retry_result != nullptr)
        {
            MYSQL_ROW row = mysql_fetch_row(retry_result);
            last_expiry = row != nullptr && row[0] != nullptr ? std::stoull(row[0]) : 0;
            mysql_free_result(retry_result);
        }
    }
    if (last_expiry != 0 && last_expiry + MATCH_RETRY_INTERVAL_SECONDS > now)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::MATCH_RETRY_TOO_SOON;
        return result;
    }

    // 已有排队票据直接复用
    const std::string active_sql =
        std::string("SELECT ") + kTicketColumns + " FROM match_ticket WHERE steam_id = " +
        std::to_string(params.steam_id) + " AND status = " + std::to_string(MATCH_TICKET_QUEUED) +
        " AND expires_at > " + std::to_string(now) + " ORDER BY created_at DESC LIMIT 1 FOR UPDATE";
    if (conn->Query(active_sql))
    {
        MYSQL_RES* active_result = conn->GetResult();
        if (active_result != nullptr)
        {
            MYSQL_ROW row = mysql_fetch_row(active_result);
            if (row != nullptr)
            {
                result.ticket = ReadTicket(row);
                mysql_free_result(active_result);
                conn->Execute("ROLLBACK");
                return result;
            }
            mysql_free_result(active_result);
        }
    }

    MatchTicketRecord ticket;
    ticket.ticket_id = MakeTicketId(params.steam_id, now);
    ticket.steam_id = params.steam_id;
    ticket.tower_id = params.tower_id;
    ticket.tower_floor = params.tower_floor;
    ticket.start_floor = params.start_floor;
    ticket.mode = params.mode;
    ticket.party_id = params.party_id;
    ticket.party_size = params.party_size;
    ticket.power_score = params.power_score;
    ticket.selected_tags = params.selected_tags;
    ticket.created_at = now;
    ticket.expires_at = now + MATCH_TICKET_TIMEOUT_SECONDS;

    std::ostringstream insert;
    insert << "INSERT INTO match_ticket (" << kTicketColumns << ") VALUES ("
           << Escape(conn.get(), ticket.ticket_id) << ", " << ticket.steam_id << ", "
           << Escape(conn.get(), ticket.tower_id) << ", " << ticket.tower_floor << ", "
           << ticket.start_floor << ", " << ticket.mode << ", " << Escape(conn.get(), ticket.party_id)
           << ", " << ticket.party_size << ", " << ticket.power_score << ", "
           << Escape(conn.get(), JoinTags(ticket.selected_tags)) << ", " << ticket.status << ", '', "
           << ticket.created_at << ", " << ticket.expires_at << ", 0)";
    if (!conn->Execute(insert.str()))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    // 组队：同塔/同模式/同目标人数且互不拉黑，满员即开
    std::vector<uint64_t> steam_ids{ticket.steam_id};
    std::vector<std::string> ticket_ids{ticket.ticket_id};
    if (ticket.party_size > 1)
    {
        const std::string candidates_sql =
            std::string("SELECT ") + kTicketColumns + " FROM match_ticket WHERE tower_id = " +
            Escape(conn.get(), ticket.tower_id) + " AND mode = " + std::to_string(ticket.mode) +
            " AND party_size = " + std::to_string(ticket.party_size) + " AND status = " +
            std::to_string(MATCH_TICKET_QUEUED) + " AND expires_at > " + std::to_string(now) +
            " AND ticket_id <> " + Escape(conn.get(), ticket.ticket_id) +
            " ORDER BY created_at ASC LIMIT " + std::to_string(MATCH_PARTY_MAX) + " FOR UPDATE";
        if (conn->Query(candidates_sql))
        {
            MYSQL_RES* candidates_result = conn->GetResult();
            std::vector<MatchTicketRecord> candidates;
            if (candidates_result != nullptr)
            {
                MYSQL_ROW row = nullptr;
                while ((row = mysql_fetch_row(candidates_result)) != nullptr)
                {
                    candidates.push_back(ReadTicket(row));
                }
                mysql_free_result(candidates_result);
            }

            for (const auto& candidate : candidates)
            {
                if (ticket_ids.size() >= ticket.party_size)
                {
                    break;
                }
                bool conflict = false;
                for (const auto& member : steam_ids)
                {
                    if (BlockedBetween(conn.get(), member, candidate.steam_id))
                    {
                        conflict = true;
                        break;
                    }
                }
                if (!conflict)
                {
                    steam_ids.push_back(candidate.steam_id);
                    ticket_ids.push_back(candidate.ticket_id);
                }
            }
        }
    }

    if (ticket_ids.size() >= ticket.party_size)
    {
        MatchFoundRecord match;
        match.match_id = MakeMatchId(ticket.steam_id, now);
        match.ticket_id = ticket.ticket_id;
        match.tower_id = ticket.tower_id;
        match.tower_floor = ticket.tower_floor;
        match.steam_ids = steam_ids;
        match.created_at = now;
        match.confirm_deadline = now + MATCH_CONFIRM_TIMEOUT_SECONDS;

        std::ostringstream insert_match;
        insert_match << "INSERT INTO match_found (" << kMatchColumns << ") VALUES ("
                     << Escape(conn.get(), match.match_id) << ", "
                     << Escape(conn.get(), match.ticket_id) << ", "
                     << Escape(conn.get(), match.tower_id) << ", " << match.tower_floor << ", "
                     << Escape(conn.get(), JoinIds(steam_ids)) << ", 0, '', " << match.created_at
                     << ", " << match.confirm_deadline << ")";
        if (!conn->Execute(insert_match.str()))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }

        std::ostringstream update_ticket;
        update_ticket << "UPDATE match_ticket SET status = " << MATCH_TICKET_MATCHED << ", match_id = "
                      << Escape(conn.get(), match.match_id) << " WHERE ticket_id IN (";
        for (size_t i = 0; i < ticket_ids.size(); ++i)
        {
            if (i > 0) update_ticket << ", ";
            update_ticket << Escape(conn.get(), ticket_ids[i]);
        }
        update_ticket << ")";
        if (!conn->Execute(update_ticket.str()))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }

        result.match = match;
        result.matched = true;
        ticket.status = MATCH_TICKET_MATCHED;
        ticket.match_id = match.match_id;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    result.ticket = ticket;
    return result;
}

TicketResult MySqlMatchmakingRepository::GetStatus(uint64_t steam_id, const std::string& ticket_id)
{
    TicketResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const uint64_t now = GetCurrentTimestamp();
    conn->Execute("UPDATE match_ticket SET status = " + std::to_string(MATCH_TICKET_EXPIRED) +
                  " WHERE ticket_id = " + Escape(conn.get(), ticket_id) + " AND status = " +
                  std::to_string(MATCH_TICKET_QUEUED) + " AND expires_at <= " + std::to_string(now));

    MatchTicketRecord ticket;
    if (!QueryTicket(conn.get(), ticket_id, ticket) || ticket.steam_id != steam_id)
    {
        result.error_code = ErrorCode::MATCH_TICKET_NOT_FOUND;
        return result;
    }

    result.ticket = ticket;
    if (!ticket.match_id.empty())
    {
        MatchFoundRecord match;
        if (QueryMatch(conn.get(), ticket.match_id, match))
        {
            result.match = match;
            result.matched = true;
        }
    }
    return result;
}

CancelTicketResult MySqlMatchmakingRepository::Cancel(uint64_t steam_id,
                                                      const std::string& ticket_id)
{
    CancelTicketResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    MatchTicketRecord ticket;
    if (!QueryTicket(conn.get(), ticket_id, ticket) || ticket.steam_id != steam_id)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::MATCH_TICKET_NOT_FOUND;
        return result;
    }
    if (ticket.status != MATCH_TICKET_QUEUED)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::MATCH_INVALID_STATE;
        return result;
    }

    const uint64_t now = GetCurrentTimestamp();
    if (!conn->Execute("UPDATE match_ticket SET status = " + std::to_string(MATCH_TICKET_CANCELLED) +
                       ", cancelled_at = " + std::to_string(now) + " WHERE ticket_id = " +
                       Escape(conn.get(), ticket_id)))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    result.cooldown_until = now + MATCH_CANCEL_COOLDOWN_SECONDS;
    return result;
}

RespondResult MySqlMatchmakingRepository::Respond(uint64_t steam_id, const std::string& match_id,
                                                  bool accepted)
{
    RespondResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    MatchFoundRecord match;
    if (!QueryMatch(conn.get(), match_id, match))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::MATCH_TICKET_NOT_FOUND;
        return result;
    }
    if (match.status != 0)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::MATCH_INVALID_STATE;
        return result;
    }
    if (std::find(match.steam_ids.begin(), match.steam_ids.end(), steam_id) ==
        match.steam_ids.end())
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::INVALID_PARAMETER;
        return result;
    }

    const uint64_t now = GetCurrentTimestamp();
    if (accepted)
    {
        const std::string run_id = "run-" + match_id;
        if (!conn->Execute("UPDATE match_found SET status = 1, run_id = " + Escape(conn.get(), run_id) +
                           " WHERE match_id = " + Escape(conn.get(), match_id)))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
        match.status = 1;
        match.run_id = run_id;
        result.run_id = run_id;
    }
    else
    {
        if (!conn->Execute("UPDATE match_found SET status = 2 WHERE match_id = " +
                           Escape(conn.get(), match_id)))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
        if (!conn->Execute("UPDATE match_ticket SET status = " + std::to_string(MATCH_TICKET_REJECTED) +
                           " WHERE match_id = " + Escape(conn.get(), match_id) + " AND steam_id = " +
                           std::to_string(steam_id)))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
        if (!conn->Execute("UPDATE match_ticket SET status = " + std::to_string(MATCH_TICKET_QUEUED) +
                           ", match_id = '', expires_at = " +
                           std::to_string(now + MATCH_TICKET_TIMEOUT_SECONDS) +
                           " WHERE match_id = " + Escape(conn.get(), match_id) + " AND steam_id <> " +
                           std::to_string(steam_id)))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
        match.status = 2;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    result.match = match;
    return result;
}

BlockResult MySqlMatchmakingRepository::Block(uint64_t steam_id, uint64_t target_steam_id,
                                              const std::string& reason)
{
    BlockResult result;
    if (steam_id == target_steam_id)
    {
        result.error_code = ErrorCode::INVALID_PARAMETER;
        return result;
    }

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    BlockRecord record;
    record.owner_steam_id = steam_id;
    record.blocked_steam_id = target_steam_id;
    record.reason = reason;
    record.created_at = GetCurrentTimestamp();

    const std::string sql =
        "INSERT INTO player_blocklist (owner_steam_id, blocked_steam_id, reason, created_at) VALUES (" +
        std::to_string(steam_id) + ", " + std::to_string(target_steam_id) + ", " +
        Escape(conn.get(), reason) + ", " + std::to_string(record.created_at) +
        ") ON DUPLICATE KEY UPDATE reason = VALUES(reason)";
    if (!conn->Execute(sql))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    result.entry = record;
    result.already_blocked = conn->GetAffectedRows() == 0;
    return result;
}

UnblockResult MySqlMatchmakingRepository::Unblock(uint64_t steam_id, uint64_t target_steam_id)
{
    UnblockResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const std::string sql = "DELETE FROM player_blocklist WHERE owner_steam_id = " +
                            std::to_string(steam_id) + " AND blocked_steam_id = " +
                            std::to_string(target_steam_id);
    if (!conn->Execute(sql))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    result.removed = conn->GetAffectedRows() > 0;
    return result;
}

std::vector<BlockRecord> MySqlMatchmakingRepository::GetBlocklist(uint64_t steam_id)
{
    std::vector<BlockRecord> records;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return records;
    }

    const std::string sql =
        "SELECT owner_steam_id, blocked_steam_id, reason, created_at FROM player_blocklist "
        "WHERE owner_steam_id = " + std::to_string(steam_id) + " ORDER BY created_at ASC";
    if (!conn->Query(sql))
    {
        return records;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return records;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        BlockRecord record;
        record.owner_steam_id = row[0] ? std::stoull(row[0]) : 0;
        record.blocked_steam_id = row[1] ? std::stoull(row[1]) : 0;
        record.reason = row[2] ? row[2] : "";
        record.created_at = row[3] ? std::stoull(row[3]) : 0;
        records.push_back(record);
    }
    mysql_free_result(result);
    return records;
}

bool MySqlMatchmakingRepository::IsGateOpen(uint64_t steam_id, const std::string& tower_id)
{
    // 门号只认配置：未收录的塔没有可用塔门，按未开处理
    uint32_t gate_id = 0;
    if (!gate_catalog_ || !gate_catalog_->FindGateId(tower_id, &gate_id))
    {
        LOG_WARN("IsGateOpen: tower='{}' is not in the tower gate map, treat gate as closed",
                 tower_id);
        return false;
    }

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    const std::string sql =
        "SELECT unlocked FROM tower_gate_unlock WHERE steam_id = " + std::to_string(steam_id) +
        " AND tower_id = " + Escape(conn.get(), tower_id) +
        " AND gate_id = " + std::to_string(gate_id);
    if (!conn->Query(sql))
    {
        return false;
    }
    MYSQL_RES* result = conn->GetResult();
    bool open = false;
    if (result != nullptr)
    {
        MYSQL_ROW row = mysql_fetch_row(result);
        open = row != nullptr && row[0] != nullptr && std::string(row[0]) == "1";
        mysql_free_result(result);
    }
    return open;
}

uint32_t MySqlMatchmakingRepository::GetPlayerMaxFloor(uint64_t steam_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return 0;
    }

    const std::string sql =
        "SELECT highest_floor FROM player_tower_progress WHERE steam_id = " + std::to_string(steam_id);
    if (!conn->Query(sql))
    {
        return 0;
    }
    MYSQL_RES* result = conn->GetResult();
    uint32_t floor = 0;
    if (result != nullptr)
    {
        MYSQL_ROW row = mysql_fetch_row(result);
        floor = row != nullptr && row[0] != nullptr ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
        mysql_free_result(result);
    }
    return floor;
}

bool MySqlMatchmakingRepository::IsSeasonOpen(const std::string& tower_id)
{
    // TODO(8005)：赛季开关由 SeasonService 下发，当前默认开放
    (void)tower_id;
    return true;
}

void MySqlMatchmakingRepository::SeedGate(uint64_t steam_id, const std::string& tower_id, bool open)
{
    uint32_t gate_id = 0;
    if (!gate_catalog_ || !gate_catalog_->FindGateId(tower_id, &gate_id))
    {
        LOG_WARN("SeedGate: tower='{}' is not in the tower gate map, skip seeding", tower_id);
        return;
    }

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return;
    }

    const uint64_t now = GetCurrentTimestamp();
    std::ostringstream sql;
    sql << "INSERT INTO tower_gate_unlock (steam_id, tower_id, gate_id, current_fragments, "
           "required_fragments, unlocked, unlocked_at, updated_at) VALUES ("
        << steam_id << ", " << Escape(conn.get(), tower_id) << ", " << gate_id << ", 0, 3, "
        << (open ? 1 : 0) << ", " << (open ? now : 0) << ", " << now << ") "
        << "ON DUPLICATE KEY UPDATE unlocked = VALUES(unlocked), "
        << "unlocked_at = VALUES(unlocked_at), updated_at = VALUES(updated_at)";
    conn->Execute(sql.str());
}

void MySqlMatchmakingRepository::SeedMaxFloor(uint64_t steam_id, uint32_t floor)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return;
    }

    const uint64_t now = GetCurrentTimestamp();
    std::ostringstream sql;
    sql << "INSERT INTO player_tower_progress (steam_id, current_floor, highest_floor, last_save_time) "
           "VALUES ("
        << steam_id << ", " << floor << ", " << floor << ", " << now << ") "
        << "ON DUPLICATE KEY UPDATE highest_floor = VALUES(highest_floor), current_floor = VALUES(current_floor)";
    conn->Execute(sql.str());
}

void MySqlMatchmakingRepository::SeedSeasonOpen(const std::string& tower_id, bool open)
{
    // 赛季开关暂未落库，MySQL 实现固定开放
    (void)tower_id;
    (void)open;
}
