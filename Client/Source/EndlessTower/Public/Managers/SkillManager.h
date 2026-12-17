#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "SkillManager.generated.h"

UENUM(BlueprintType)
enum class ESkillType : uint8
{
    Active,
    Passive
};

UENUM(BlueprintType)
enum class ESkillRarity : uint8
{
    Common,
    Rare,
    Epic,
    Legendary
};

USTRUCT(BlueprintType)
struct FSkillData
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    int32 SkillID;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    FString SkillName;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    ESkillType Type;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    ESkillRarity Rarity;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    FString FunctionTag;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    FString DamageTag;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    int32 BaseLevel;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    int32 MaxLevel;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    float BaseEffect;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    float EffectGrowth;

    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    int32 ProficiencyLimit;
};

USTRUCT(BlueprintType)
struct FPlayerSkill
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Player Skill")
    int32 SkillID;

    UPROPERTY(BlueprintReadOnly, Category = "Player Skill")
    int32 Level;

    UPROPERTY(BlueprintReadOnly, Category = "Player Skill")
    int32 Proficiency;

    UPROPERTY(BlueprintReadOnly, Category = "Player Skill")
    bool bIsEquipped;

    UPROPERTY(BlueprintReadOnly, Category = "Player Skill")
    int32 SlotIndex;

    UPROPERTY(BlueprintReadOnly, Category = "Player Skill")
    int64 UnlockTime;
};

UCLASS()
class ENDLESSTOWER_API USkillManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // Skill management
    void AddSkill(const FSkillData& Skill);
    TArray<FSkillData> GetAllSkills() const;
    FSkillData GetSkillByID(int32 SkillID) const;

    // Player skills
    void AddPlayerSkill(const FPlayerSkill& Skill);
    TArray<FPlayerSkill> GetPlayerSkills() const;
    FPlayerSkill GetPlayerSkillByID(int32 SkillID) const;

    // Skill equipment
    bool EquipSkill(int32 SkillID, int32 SlotIndex);
    bool UnequipSkill(int32 SkillID);
    TArray<FPlayerSkill> GetEquippedSkills() const;

    // Skill proficiency
    void AddProficiency(int32 SkillID, int32 Exp);
    int32 GetProficiencyLevel(int32 SkillID) const;
    bool CanChallengeMastery(int32 SkillID) const;
    bool UnlockMastery(int32 SkillID);

    // Skill resonance
    TArray<FString> GetEquippedSkillTags() const;
    float CalculateResonanceBonus(const TArray<FString>& Tags, int32 SkillLevel) const;

protected:
    TMap<int32, FSkillData> AllSkills;
    TMap<int32, FPlayerSkill> PlayerSkills;
    const int32 MaxEquippedSkills = 6; // 3 active, 3 passive
    const int32 MaxProficiencyLevel = 10;
};
