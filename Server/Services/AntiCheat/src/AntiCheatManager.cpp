#include "AntiCheatManager.h"
#include "BehaviorAnalyzer.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include <chrono>
#include <sstream>

AntiCheatManager& AntiCheatManager::Instance()
{
    static AntiCheatManager instance;
    return instance;
}

bool AntiCheatManager::Initialize()
{
    LOG_INFO("AntiCheatManager initialized");
    return true;
}

void AntiCheatManager::Shutdown()
{
    player_status_cache_.clear();
    LOG_INFO("AntiCheatManager shutdown");
}

bool AntiCheatManager::ReportViolation(uint64_t steam_id, ViolationType type, const std::string& evidence)
{
    ViolationRecord record;
    record.steam_id = steam_id;
    record.type = type;
    record.severity = 1;
    record.evidence = evidence;
    record.report_time = GetCurrentTimestamp();
    record.confirmed = false;

    SaveViolationToDatabase(record);
    UpdatePlayerStatus(steam_id);

    LOG_WARN("Violation reported: steam_id={}, type={}", steam_id, static_cast<int>(type));
    return true;
}

bool AntiCheatManager::ConfirmViolation(uint64_t steam_id, ViolationType type)
{
    auto status = GetPlayerStatus(steam_id);
    if (!status) return false;

    status->violation_count++;
    if (status->violation_count >= 3)
    {
        BanPlayer(steam_id, "Multiple violations confirmed");
        return true;
    }

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "UPDATE player_anti_cheat_status SET violation_count = " << status->violation_count
        << " WHERE steam_id = " << steam_id;

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

bool AntiCheatManager::BanPlayer(uint64_t steam_id, const std::string& reason)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "UPDATE player_anti_cheat_status SET banned = 1, ban_time = " << GetCurrentTimestamp()
        << ", ban_reason = '" << reason << "' WHERE steam_id = " << steam_id;

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    if (success)
    {
        auto it = player_status_cache_.find(steam_id);
        if (it != player_status_cache_.end())
        {
            it->second->banned = true;
            it->second->ban_time = GetCurrentTimestamp();
        }
        LOG_WARN("Player banned: steam_id={}, reason={}", steam_id, reason);
    }

    return success;
}

std::shared_ptr<PlayerAntiCheatStatus> AntiCheatManager::GetPlayerStatus(uint64_t steam_id)
{
    auto it = player_status_cache_.find(steam_id);
    if (it != player_status_cache_.end())
    {
        return it->second;
    }

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return nullptr;

    std::ostringstream sql;
    sql << "SELECT steam_id, is_suspicious, violation_count, last_check_time, banned, ban_time "
        << "FROM player_anti_cheat_status WHERE steam_id = " << steam_id;

    auto status = std::make_shared<PlayerAntiCheatStatus>();

    if (db->Query(sql.str()) && db->NextRow())
    {
        MYSQL_ROW row = mysql_fetch_row(db->GetResult());
        status->steam_id = std::stoull(row[0]);
        status->is_suspicious = std::stoi(row[1]) == 1;
        status->violation_count = std::stoul(row[2]);
        status->last_check_time = std::stoull(row[3]);
        status->banned = std::stoi(row[4]) == 1;
        status->ban_time = std::stoull(row[5]);

        db->FreeResult();
        DatabasePool::Instance().ReturnConnection(std::move(db));
        player_status_cache_[steam_id] = status;
        return status;
    }

    db->FreeResult();
    DatabasePool::Instance().ReturnConnection(std::move(db));

    status->steam_id = steam_id;
    status->is_suspicious = false;
    status->violation_count = 0;
    status->last_check_time = GetCurrentTimestamp();
    status->banned = false;
    status->ban_time = 0;

    player_status_cache_[steam_id] = status;
    return status;
}

std::vector<std::shared_ptr<ViolationRecord>> AntiCheatManager::GetPlayerRecords(uint64_t steam_id)
{
    std::vector<std::shared_ptr<ViolationRecord>> result;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return result;

    std::ostringstream sql;
    sql << "SELECT steam_id, violation_type, severity, evidence, report_time, confirmed, confirm_time "
        << "FROM violation_records WHERE steam_id = " << steam_id << " ORDER BY report_time DESC LIMIT 100";

    if (db->Query(sql.str()))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = mysql_fetch_row(db->GetResult());
            auto record = std::make_shared<ViolationRecord>();
            record->steam_id = std::stoull(row[0]);
            record->type = static_cast<ViolationType>(std::stoi(row[1]));
            record->severity = std::stoul(row[2]);
            record->evidence = row[3];
            record->report_time = std::stoull(row[4]);
            record->confirmed = std::stoi(row[5]) == 1;
            record->confirm_time = std::stoull(row[6]);
            result.push_back(record);
        }
        db->FreeResult();
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return result;
}

bool AntiCheatManager::IsPlayerBanned(uint64_t steam_id)
{
    auto status = GetPlayerStatus(steam_id);
    return status ? status->banned : false;
}

bool AntiCheatManager::UnbanPlayer(uint64_t steam_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "UPDATE player_anti_cheat_status SET banned = 0, violation_count = 0 WHERE steam_id = " << steam_id;

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    if (success)
    {
        auto it = player_status_cache_.find(steam_id);
        if (it != player_status_cache_.end())
        {
            it->second->banned = false;
            it->second->violation_count = 0;
        }
    }

    return success;
}

void AntiCheatManager::SaveViolationToDatabase(const ViolationRecord& record)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return;

    std::ostringstream sql;
    sql << "INSERT INTO violation_records (steam_id, violation_type, severity, evidence, report_time, confirmed) VALUES ("
        << record.steam_id << ", " << static_cast<int>(record.type) << ", " << record.severity
        << ", '" << record.evidence << "', " << record.report_time << ", 0)";

    db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
}

void AntiCheatManager::UpdatePlayerStatus(uint64_t steam_id)
{
    auto status = GetPlayerStatus(steam_id);
    if (!status) return;

    status->is_suspicious = true;
    status->last_check_time = GetCurrentTimestamp();

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return;

    std::ostringstream sql;
    sql << "UPDATE player_anti_cheat_status SET is_suspicious = 1, last_check_time = " << status->last_check_time
        << " WHERE steam_id = " << steam_id;

    db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
}
uint64_t AntiCheatManager::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}
