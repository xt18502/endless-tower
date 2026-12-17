#include "AttributeManager.h"
#include "../../../Common/include/Logger.h"

AttributeManager& AttributeManager::Instance()
{
    static AttributeManager instance;
    return instance;
}

bool AttributeManager::Initialize()
{
    LoadAttributeConfig();
    LOG_INFO("AttributeManager initialized with {} attribute types", attribute_config_.size());
    return true;
}

void AttributeManager::Shutdown()
{
    attribute_config_.clear();
    LOG_INFO("AttributeManager shutdown");
}

void AttributeManager::LoadAttributeConfig()
{
    AttributeModifier strength;
    strength.attribute_type = "strength";
    strength.base_value = 1.0f;
    strength.growth_rate = 0.5f;
    strength.max_value = 1000;
    attribute_config_["strength"] = strength;

    AttributeModifier agility;
    agility.attribute_type = "agility";
    agility.base_value = 1.0f;
    agility.growth_rate = 0.3f;
    agility.max_value = 1000;
    attribute_config_["agility"] = agility;

    AttributeModifier intelligence;
    intelligence.attribute_type = "intelligence";
    intelligence.base_value = 1.0f;
    intelligence.growth_rate = 0.5f;
    intelligence.max_value = 1000;
    attribute_config_["intelligence"] = intelligence;

    AttributeModifier constitution;
    constitution.attribute_type = "constitution";
    constitution.base_value = 10.0f;
    constitution.growth_rate = 1.0f;
    constitution.max_value = 1000;
    attribute_config_["constitution"] = constitution;
}

float AttributeManager::GetAttributeValue(const std::string& attribute_type, uint32_t level)
{
    auto it = attribute_config_.find(attribute_type);
    if (it == attribute_config_.end())
        return 0.0f;

    const AttributeModifier& mod = it->second;
    return mod.base_value + mod.growth_rate * level;
}

uint32_t AttributeManager::GetMaxAttributeValue(const std::string& attribute_type)
{
    auto it = attribute_config_.find(attribute_type);
    if (it == attribute_config_.end())
        return 0;

    return it->second.max_value;
}

bool AttributeManager::IsValidAttributeType(const std::string& attribute_type)
{
    return attribute_config_.find(attribute_type) != attribute_config_.end();
}

float AttributeManager::CalculateDamageBonus(uint32_t strength)
{
    return 1.0f + (strength * 0.01f);
}

float AttributeManager::CalculateAttackSpeed(uint32_t agility)
{
    return 1.0f + (agility * 0.002f);
}

float AttributeManager::CalculateSpellPower(uint32_t intelligence)
{
    return 1.0f + (intelligence * 0.015f);
}

float AttributeManager::CalculateHealth(uint32_t constitution)
{
    return 100.0f + (constitution * 10.0f);
}