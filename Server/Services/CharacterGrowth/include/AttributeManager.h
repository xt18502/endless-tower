#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

struct AttributeModifier
{
    std::string attribute_type;
    float base_value;
    float growth_rate;
    uint32_t max_value;
};

class AttributeManager
{
public:
    static AttributeManager& Instance();

    bool Initialize();
    void Shutdown();

    float GetAttributeValue(const std::string& attribute_type, uint32_t level);
    uint32_t GetMaxAttributeValue(const std::string& attribute_type);
    bool IsValidAttributeType(const std::string& attribute_type);

    float CalculateDamageBonus(uint32_t strength);
    float CalculateAttackSpeed(uint32_t agility);
    float CalculateSpellPower(uint32_t intelligence);
    float CalculateHealth(uint32_t constitution);

private:
    AttributeManager() = default;
    ~AttributeManager() = default;
    AttributeManager(const AttributeManager&) = delete;
    AttributeManager& operator=(const AttributeManager&) = delete;

    void LoadAttributeConfig();

    std::unordered_map<std::string, AttributeModifier> attribute_config_;
};