#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "CharacterManager.generated.h"

UCLASS()
class ENDLESSTOWER_API UCharacterManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // Character attributes
    void SetAttributes(uint32 Strength, uint32 Agility, uint32 Intelligence, uint32 Constitution);
    void GetAttributes(uint32& OutStrength, uint32& OutAgility, uint32& OutIntelligence, uint32& OutConstitution) const;

    // Level management
    void SetLevel(uint32 BaseLevel, uint32 SeasonLevel);
    void GetLevel(uint32& OutBaseLevel, uint32& OutSeasonLevel) const;
    void AddExperience(uint64 Experience);
    uint64 GetCurrentExperience() const;

    // Attribute points
    void SetAvailablePoints(uint32 Points);
    uint32 GetAvailablePoints() const;
    bool AllocateAttribute(const FString& AttributeType, uint32 Points);
    void ResetAttributes();

    // Calculate derived stats
    float GetDamageBonus() const;
    float GetAttackSpeed() const;
    float GetSpellPower() const;
    float GetMaxHealth() const;

protected:
    // Character data
    uint32 Strength;
    uint32 Agility;
    uint32 Intelligence;
    uint32 Constitution;
    uint32 BaseLevel;
    uint32 SeasonLevel;
    uint32 AvailablePoints;
    uint64 CurrentExperience;

    // Constants
    const float BaseDamageBonus = 1.0f;
    const float BaseAttackSpeed = 1.0f;
    const float BaseSpellPower = 1.0f;
    const float BaseMaxHealth = 100.0f;

    const float StrengthDamageMultiplier = 0.01f;
    const float AgilityAttackSpeedMultiplier = 0.002f;
    const float IntelligenceSpellPowerMultiplier = 0.015f;
    const float ConstitutionHealthMultiplier = 10.0f;
};
