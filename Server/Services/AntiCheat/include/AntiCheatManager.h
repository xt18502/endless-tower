#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>

enum class ViolationType
{
    None,
    SpeedHack,
    DamageHack,
    ItemHack,
    ProgressionHack,
    BotUsage
};

struct ViolationRecord
{
    uint64_t steam_id;
    ViolationType type;
    uint32_t severity;
    std::string evidence;
    uint64_t report_time;
    bool confirmed;
    uint64_t confirm_time;
};

struct PlayerAntiCheatStatus
{
    uint64_t steam_id;
    bool is_suspicious;
    uint32_t violation_count;
    uint64_t last_check_time;
    bool banned;
    uint64_t ban_time;
};

class AntiCheatManager
{
public:
    static AntiCheatManager& Instance();

    bool Initialize();
    void Shutdown();

    bool ReportViolation(uint64_t steam_id, ViolationType type, const std::string& evidence);
    bool ConfirmViolation(uint64_t steam_id, ViolationType type);
    bool BanPlayer(uint64_t steam_id, const std::string& reason);

    std::shared_ptr<PlayerAntiCheatStatus> GetPlayerStatus(uint64_t steam_id);
    std::vector<std::shared_ptr<ViolationRecord>> GetPlayerRecords(uint64_t steam_id);

    bool IsPlayerBanned(uint64_t steam_id);
    bool UnbanPlayer(uint64_t steam_id);

private:
    AntiCheatManager() = default;
    ~AntiCheatManager() = default;
    AntiCheatManager(const AntiCheatManager&) = delete;
    AntiCheatManager& operator=(const AntiCheatManager&) = delete;

    void SaveViolationToDatabase(const ViolationRecord& record);
    void UpdatePlayerStatus(uint64_t steam_id);

    std::unordered_map<uint64_t, std::shared_ptr<PlayerAntiCheatStatus>> player_status_cache_;

    uint64_t GetCurrentTimestamp();
};