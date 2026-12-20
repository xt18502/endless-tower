#include "ResonanceManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/TimeUtil.h"
#include "../../../Common/include/ConfigManager.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/RedisPool.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <sstream>

namespace
{
    constexpr uint32_t kEquippedTtlSeconds = 30 * 24 * 3600;

    std::string EquippedKey(uint64_t steam_id)
    {
        return "resonance:equipped:" + std::to_string(steam_id);
    }

    std::string BuffKey(uint64_t steam_id)
    {
        return "resonance:buff:" + std::to_string(steam_id);
    }

    std::vector<std::string> SplitTags(const std::string& text)
    {
        std::vector<std::string> tags;
        std::stringstream stream(text);
        std::string item;
        while (std::getline(stream, item, ','))
        {
            if (!item.empty()) tags.push_back(item);
        }
        return tags;
    }

    bool Contains(const std::vector<std::string>& values, const std::string& value)
    {
        return std::find(values.begin(), values.end(), value) != values.end();
    }

    bool Contains(const std::vector<uint32_t>& values, uint32_t value)
    {
        return std::find(values.begin(), values.end(), value) != values.end();
    }
} // namespace

ResonanceManager& ResonanceManager::Instance()
{
    static ResonanceManager instance;
    return instance;
}

bool ResonanceManager::Initialize()
{
    entries_.clear();
    LoadDefaults();
    LoadFromConfig();
    LOG_INFO("ResonanceManager initialized with {} entries, max_slots={}", entries_.size(), max_slots_);
    return true;
}

void ResonanceManager::Shutdown()
{
    entries_.clear();
    LOG_INFO("ResonanceManager shutdown");
}

void ResonanceManager::LoadDefaults()
{
    auto basic = std::make_shared<ResonanceEntry>();
    basic->id = 1;
    basic->type = ResonanceType::Basic;
    basic->required_tags = {"damage", "physical"};
    basic->bonus = 0.10f;
    basic->description = "基础共鸣：物理伤害 +10%";
    entries_[basic->id] = basic;

    auto advanced = std::make_shared<ResonanceEntry>();
    advanced->id = 101;
    advanced->type = ResonanceType::Advanced;
    advanced->required_skill_ids = {1, 2, 3};
    advanced->required_tags = {"damage", "fire", "swift"};
    advanced->bonus = 0.25f;
    advanced->description = "进阶共鸣：技能组合伤害 +25%";
    entries_[advanced->id] = advanced;

    auto ultimate = std::make_shared<ResonanceEntry>();
    ultimate->id = 201;
    ultimate->type = ResonanceType::Ultimate;
    ultimate->required_tags = {"lightning", "ice", "shadow"};
    ultimate->bonus = 0.50f;
    ultimate->description = "终极共鸣：元素伤害 +50%";
    entries_[ultimate->id] = ultimate;
}

void ResonanceManager::LoadFromConfig()
{
    auto& config = ConfigManager::Instance();
    max_slots_ = config.GetUint32("resonance", "max_slots", 3);
    level_bonus_per_level_ =
        config.GetJson("resonance", "skill_level_bonus_per_level").is_number()
            ? config.GetJson("resonance", "skill_level_bonus_per_level").get<float>()
            : 0.01f;
    proficiency_bonus_per_level_ =
        config.GetJson("resonance", "proficiency_bonus_per_level").is_number()
            ? config.GetJson("resonance", "proficiency_bonus_per_level").get<float>()
            : 0.005f;

    const Json entries = config.GetJson("resonance", "entries");
    if (!entries.is_array() || entries.empty())
    {
        LOG_WARN("resonance.entries 未配置，使用内置默认共鸣配置");
        return;
    }

    std::map<uint32_t, std::shared_ptr<ResonanceEntry>> loaded;
    for (const auto& item : entries)
    {
        if (!item.is_object()) continue;

        auto entry = std::make_shared<ResonanceEntry>();
        entry->id = item.value("id", 0u);
        if (entry->id == 0) continue;

        const std::string type = item.value("type", std::string("basic"));
        if (type == "advanced") entry->type = ResonanceType::Advanced;
        else if (type == "ultimate") entry->type = ResonanceType::Ultimate;
        else entry->type = ResonanceType::Basic;

        entry->bonus = item.value("bonus", 0.0f);
        if (item.contains("tags") && item["tags"].is_array())
        {
            for (const auto& tag : item["tags"])
            {
                if (tag.is_string()) entry->required_tags.push_back(tag.get<std::string>());
            }
        }
        if (item.contains("skill_ids") && item["skill_ids"].is_array())
        {
            for (const auto& skill : item["skill_ids"])
            {
                if (skill.is_number_unsigned() || skill.is_number_integer())
                {
                    entry->required_skill_ids.push_back(skill.get<uint32_t>());
                }
            }
        }

        std::ostringstream description;
        description << "共鸣 " << entry->id << "：" << static_cast<int>(entry->type) << " 类，加成 +"
                    << static_cast<int>(entry->bonus * 100) << "%";
        entry->description = description.str();

        loaded[entry->id] = entry;
    }

    if (!loaded.empty())
    {
        entries_ = std::move(loaded);
    }
}

std::vector<std::shared_ptr<ResonanceEntry>> ResonanceManager::GetAllEntries() const
{
    std::vector<std::shared_ptr<ResonanceEntry>> result;
    result.reserve(entries_.size());
    for (const auto& pair : entries_)
    {
        result.push_back(pair.second);
    }
    return result;
}

std::shared_ptr<ResonanceEntry> ResonanceManager::GetEntry(uint32_t resonance_id) const
{
    const auto it = entries_.find(resonance_id);
    return it != entries_.end() ? it->second : nullptr;
}

bool ResonanceManager::Matches(const ResonanceEntry& entry, const ResonanceProfile& profile) const
{
    // 标签条件必须全部命中（双标签=基础、三标签=终极都由配置决定）
    for (const auto& tag : entry.required_tags)
    {
        if (!Contains(profile.tags, tag)) return false;
    }
    // 进阶共鸣还要求特定技能组合全部装备
    for (uint32_t skill_id : entry.required_skill_ids)
    {
        if (!Contains(profile.equipped_skill_ids, skill_id)) return false;
    }
    return !entry.required_tags.empty() || !entry.required_skill_ids.empty();
}

ResonanceType ResonanceManager::HighestMatch(const ResonanceProfile& profile) const
{
    ResonanceType highest = ResonanceType::None;
    for (const auto& pair : entries_)
    {
        if (Matches(*pair.second, profile) && pair.second->type > highest)
        {
            highest = pair.second->type;
        }
    }
    return highest;
}

std::vector<PlayerResonanceRecord> ResonanceManager::GetPlayerResonances(uint64_t steam_id)
{
    std::vector<PlayerResonanceRecord> result;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return result;

    const std::string sql =
        "SELECT resonance_id, unlocked, unlock_time FROM player_resonance WHERE steam_id = " +
        std::to_string(steam_id);
    if (db->Query(sql))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = db->GetRow();
            if (!row) continue;
            PlayerResonanceRecord record;
            record.resonance_id = static_cast<uint32_t>(std::stoul(row[0] ? row[0] : "0"));
            record.unlocked = std::stoi(row[1] ? row[1] : "0") == 1;
            record.unlock_time = std::stoull(row[2] ? row[2] : "0");
            result.push_back(record);
        }
        db->FreeResult();
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return result;
}

bool ResonanceManager::IsUnlocked(uint64_t steam_id, uint32_t resonance_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    bool unlocked = false;
    const std::string sql = "SELECT unlocked FROM player_resonance WHERE steam_id = " +
                            std::to_string(steam_id) + " AND resonance_id = " +
                            std::to_string(resonance_id);
    if (db->Query(sql) && db->NextRow())
    {
        MYSQL_ROW row = db->GetRow();
        unlocked = row != nullptr && std::stoi(row[0] ? row[0] : "0") == 1;
    }

    db->FreeResult();
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return unlocked;
}

bool ResonanceManager::UnlockResonance(uint64_t steam_id, uint32_t resonance_id, uint32_t season_id)
{
    auto entry = GetEntry(resonance_id);
    if (!entry) return false;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    const uint64_t now = TimeUtil::NowSeconds();

    std::ostringstream unlock_sql;
    unlock_sql << "INSERT INTO player_resonance (steam_id, resonance_id, unlocked, unlock_time) VALUES ("
               << steam_id << ", " << resonance_id << ", 1, " << now
               << ") ON DUPLICATE KEY UPDATE unlocked = 1, unlock_time = IF(unlock_time = 0, " << now
               << ", unlock_time)";
    if (!db->Execute(unlock_sql.str()))
    {
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return false;
    }

    // 图鉴只增不删：首次登记标签快照，重复解锁不覆盖等级/快照
    std::string tag_set;
    for (size_t i = 0; i < entry->required_tags.size(); ++i)
    {
        if (i > 0) tag_set += ',';
        tag_set += entry->required_tags[i];
    }

    std::ostringstream codex_sql;
    codex_sql << "INSERT INTO resonance_codex (steam_id, codex_id, resonance_level, skill_tag_set, unlocked,"
              << " season_id, unlock_time, update_time) VALUES (" << steam_id << ", " << resonance_id
              << ", 1, '" << db->EscapeString(tag_set) << "', 1, " << season_id << ", " << now << ", "
              << now << ") ON DUPLICATE KEY UPDATE unlocked = 1, season_id = VALUES(season_id), update_time = "
              << now;
    const bool success = db->Execute(codex_sql.str());

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

std::vector<CodexRecord> ResonanceManager::GetCodex(uint64_t steam_id)
{
    std::vector<CodexRecord> result;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return result;

    const std::string sql =
        "SELECT codex_id, resonance_level, unlocked, skill_tag_set, season_id, unlock_time "
        "FROM resonance_codex WHERE steam_id = " + std::to_string(steam_id) + " ORDER BY codex_id";
    if (db->Query(sql))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = db->GetRow();
            if (!row) continue;
            CodexRecord record;
            record.codex_id = static_cast<uint32_t>(std::stoul(row[0] ? row[0] : "0"));
            record.resonance_level = static_cast<uint32_t>(std::stoul(row[1] ? row[1] : "0"));
            record.unlocked = std::stoi(row[2] ? row[2] : "0") == 1;
            record.tags = SplitTags(row[3] ? row[3] : "");
            record.season_id = static_cast<uint32_t>(std::stoul(row[4] ? row[4] : "0"));
            record.unlock_time = std::stoull(row[5] ? row[5] : "0");
            result.push_back(record);
        }
        db->FreeResult();
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return result;
}

std::vector<EquippedResonance> ResonanceManager::GetEquipped(uint64_t steam_id)
{
    std::vector<EquippedResonance> result;
    if (!RedisPool::Instance().IsInitialized())
    {
        return result;
    }

    try
    {
        auto raw = RedisPool::Instance().Get(EquippedKey(steam_id));
        if (!raw.has_value()) return result;

        const auto records = nlohmann::json::parse(*raw);
        for (const auto& item : records)
        {
            EquippedResonance equipped;
            equipped.resonance_id = item.value("id", 0u);
            equipped.slot_index = item.value("slot", 0u);
            equipped.priority = item.value("priority", 0u);
            if (equipped.resonance_id != 0) result.push_back(equipped);
        }
    }
    catch (const std::exception& e)
    {
        LOG_WARN("读取共鸣装备状态失败: {}", e.what());
    }

    std::sort(result.begin(), result.end(),
              [](const EquippedResonance& lhs, const EquippedResonance& rhs) {
                  return lhs.priority != rhs.priority ? lhs.priority < rhs.priority
                                                      : lhs.slot_index < rhs.slot_index;
              });
    return result;
}

bool ResonanceManager::SaveEquipped(uint64_t steam_id, const std::vector<EquippedResonance>& equipped)
{
    if (!RedisPool::Instance().IsInitialized())
    {
        LOG_WARN("Redis 不可用，无法保存共鸣装备状态: steam_id={}", steam_id);
        return false;
    }

    nlohmann::json records = nlohmann::json::array();
    for (const auto& item : equipped)
    {
        records.push_back({{"id", item.resonance_id}, {"slot", item.slot_index}, {"priority", item.priority}});
    }

    try
    {
        return RedisPool::Instance().Set(EquippedKey(steam_id), records.dump(),
                                         std::chrono::seconds(kEquippedTtlSeconds));
    }
    catch (const std::exception& e)
    {
        LOG_WARN("保存共鸣装备状态失败: {}", e.what());
        return false;
    }
}

float ResonanceManager::CalculatePermanentBonus(const ResonanceProfile& profile,
                                               const std::vector<EquippedResonance>& equipped) const
{
    // 只有“已装备且当前仍满足条件”的共鸣才提供常驻增益
    float bonus = 0.0f;
    for (const auto& item : equipped)
    {
        auto entry = GetEntry(item.resonance_id);
        if (!entry) continue;
        if (!Matches(*entry, profile)) continue;
        bonus += entry->bonus;
    }

    // 技能等级与熟练度提供小额常驻加成（数值来自配置）
    bonus += static_cast<float>(profile.min_skill_level) * level_bonus_per_level_;
    bonus += static_cast<float>(profile.min_proficiency) * proficiency_bonus_per_level_;
    return bonus;
}

bool ResonanceManager::RefreshPermanentBuff(uint64_t steam_id, float bonus)
{
    if (!RedisPool::Instance().IsInitialized())
    {
        return false;
    }

    nlohmann::json record;
    record["total_bonus"] = bonus;
    record["update_time"] = TimeUtil::NowSeconds();
    try
    {
        return RedisPool::Instance().Set(BuffKey(steam_id), record.dump(),
                                         std::chrono::seconds(24 * 3600));
    }
    catch (const std::exception& e)
    {
        LOG_WARN("写入常驻增益失败: {}", e.what());
        return false;
    }
}
