#include "ResonanceManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include <algorithm>
#include <chrono>

ResonanceManager& ResonanceManager::Instance()
{
    static ResonanceManager instance;
    return instance;
}

bool ResonanceManager::Initialize()
{
    LoadResonanceData();
    LOG_INFO("ResonanceManager initialized with {} entries", resonance_entries_.size());
    return true;
}

void ResonanceManager::Shutdown()
{
    resonance_entries_.clear();
    LOG_INFO("ResonanceManager shutdown");
}

void ResonanceManager::LoadResonanceData()
{
    auto entry1 = std::make_shared<ResonanceEntry>();
    entry1->id = 1;
    entry1->type = ResonanceType::Basic;
    entry1->required_tags = {"damage", "physical"};
    entry1->bonus_effect = 1.1f;
    entry1->bonus_description = "Basic resonance: +10% physical damage";
    resonance_entries_[1] = entry1;

    auto entry2 = std::make_shared<ResonanceEntry>();
    entry2->id = 2;
    entry2->type = ResonanceType::Basic;
    entry2->required_tags = {"damage", "magic"};
    entry2->bonus_effect = 1.1f;
    entry2->bonus_description = "Basic resonance: +10% magic damage";
    resonance_entries_[2] = entry2;

    auto entry3 = std::make_shared<ResonanceEntry>();
    entry3->id = 3;
    entry3->type = ResonanceType::Advanced;
    entry3->required_tags = {"damage", "physical", "fire"};
    entry3->bonus_effect = 1.25f;
    entry3->bonus_description = "Advanced resonance: +25% fire physical damage";
    resonance_entries_[3] = entry3;

    auto entry4 = std::make_shared<ResonanceEntry>();
    entry4->id = 4;
    entry4->type = ResonanceType::Ultimate;
    entry4->required_tags = {"damage", "physical", "fire", "ice", "lightning"};
    entry4->bonus_effect = 1.5f;
    entry4->bonus_description = "Ultimate resonance: +50% elemental damage";
    resonance_entries_[4] = entry4;
}

ResonanceType ResonanceManager::CheckResonance(const std::vector<std::string>& equipped_tags)
{
    int match_count = 0;
    ResonanceType highest_type = ResonanceType::None;

    for (const auto& pair : resonance_entries_)
    {
        const auto& entry = pair.second;
        int entry_match = 0;

        for (const auto& tag : entry->required_tags)
        {
            if (std::find(equipped_tags.begin(), equipped_tags.end(), tag) != equipped_tags.end())
            {
                entry_match++;
            }
        }

        if (entry_match == static_cast<int>(entry->required_tags.size()))
        {
            if (entry->type > highest_type)
            {
                highest_type = entry->type;
            }
            match_count++;
        }
    }

    if (match_count >= 4)
        return ResonanceType::Ultimate;
    if (match_count >= 2)
        return ResonanceType::Advanced;
    if (match_count >= 1)
        return ResonanceType::Basic;

    return ResonanceType::None;
}

float ResonanceManager::CalculateResonanceBonus(const std::vector<std::string>& equipped_tags, uint32_t skill_level)
{
    auto resonance_type = CheckResonance(equipped_tags);
    float base_bonus = 1.0f;

    switch (resonance_type)
    {
        case ResonanceType::Basic:
            base_bonus = 1.1f;
            break;
        case ResonanceType::Advanced:
            base_bonus = 1.25f;
            break;
        case ResonanceType::Ultimate:
            base_bonus = 1.5f;
            break;
        default:
            base_bonus = 1.0f;
            break;
    }

    return base_bonus + (skill_level * 0.01f);
}

std::vector<std::shared_ptr<ResonanceEntry>> ResonanceManager::GetUnlockedResonances(uint64_t steam_id)
{
    std::vector<std::shared_ptr<ResonanceEntry>> result;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return result;

    std::ostringstream sql;
    sql << "SELECT resonance_id FROM player_resonance WHERE steam_id = " << steam_id << " AND unlocked = 1";

    if (db->Query(sql.str()))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = mysql_fetch_row(db->GetResult());
            uint32_t resonance_id = std::stoul(row[0]);
            auto it = resonance_entries_.find(resonance_id);
            if (it != resonance_entries_.end())
            {
                result.push_back(it->second);
            }
        }
        db->FreeResult();
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return result;
}

bool ResonanceManager::UnlockResonance(uint64_t steam_id, uint32_t resonance_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "INSERT INTO player_resonance (steam_id, resonance_id, unlocked, unlock_time) VALUES ("
        << steam_id << ", " << resonance_id << ", 1, " << GetCurrentTimestamp()
        << ") ON DUPLICATE KEY UPDATE unlocked = 1";

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}
uint64_t ResonanceManager::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}
