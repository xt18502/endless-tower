#include "Managers/SkillManager.h"

bool USkillManager::Initialize()
{
    // Add some default skills
    FSkillData Skill1;
    Skill1.SkillID = 1;
    Skill1.SkillName = "Power Strike";
    Skill1.Type = ESkillType::Active;
    Skill1.Rarity = ESkillRarity::Common;
    Skill1.FunctionTag = "damage";
    Skill1.DamageTag = "physical";
    Skill1.BaseLevel = 1;
    Skill1.MaxLevel = 20;
    Skill1.BaseEffect = 100.0f;
    Skill1.EffectGrowth = 10.0f;
    Skill1.ProficiencyLimit = 10;
    AllSkills.Add(Skill1.SkillID, Skill1);

    FSkillData Skill2;
    Skill2.SkillID = 2;
    Skill2.SkillName = "Fireball";
    Skill2.Type = ESkillType::Active;
    Skill2.Rarity = ESkillRarity::Rare;
    Skill2.FunctionTag = "damage";
    Skill2.DamageTag = "magic";
    Skill2.BaseLevel = 1;
    Skill2.MaxLevel = 20;
    Skill2.BaseEffect = 150.0f;
    Skill2.EffectGrowth = 15.0f;
    Skill2.ProficiencyLimit = 10;
    AllSkills.Add(Skill2.SkillID, Skill2);

    FSkillData Skill3;
    Skill3.SkillID = 3;
    Skill3.SkillName = "Swift Blade";
    Skill3.Type = ESkillType::Passive;
    Skill3.Rarity = ESkillRarity::Epic;
    Skill3.FunctionTag = "buff";
    Skill3.DamageTag = "physical";
    Skill3.BaseLevel = 1;
    Skill3.MaxLevel = 10;
    Skill3.BaseEffect = 5.0f;
    Skill3.EffectGrowth = 0.5f;
    Skill3.ProficiencyLimit = 10;
    AllSkills.Add(Skill3.SkillID, Skill3);

    UE_LOG(LogTemp, Log, TEXT("SkillManager initialized with %d skills"), AllSkills.Num());
    return true;
}

void USkillManager::Shutdown()
{
    AllSkills.Empty();
    PlayerSkills.Empty();
    UE_LOG(LogTemp, Log, TEXT("SkillManager shutdown"));
}

void USkillManager::AddSkill(const FSkillData& Skill)
{
    AllSkills.Add(Skill.SkillID, Skill);
    UE_LOG(LogTemp, Log, TEXT("Skill added: %s (ID: %d)"), *Skill.SkillName, Skill.SkillID);
}

TArray<FSkillData> USkillManager::GetAllSkills() const
{
    TArray<FSkillData> Skills;
    AllSkills.GenerateValueArray(Skills);
    return Skills;
}

FSkillData USkillManager::GetSkillByID(int32 SkillID) const
{
    FSkillData DefaultSkill;
    return AllSkills.Contains(SkillID) ? AllSkills[SkillID] : DefaultSkill;
}

void USkillManager::AddPlayerSkill(const FPlayerSkill& Skill)
{
    PlayerSkills.Add(Skill.SkillID, Skill);
    UE_LOG(LogTemp, Log, TEXT("Player skill added: ID=%d, Level=%d"), Skill.SkillID, Skill.Level);
}

TArray<FPlayerSkill> USkillManager::GetPlayerSkills() const
{
    TArray<FPlayerSkill> Skills;
    PlayerSkills.GenerateValueArray(Skills);
    return Skills;
}

FPlayerSkill USkillManager::GetPlayerSkillByID(int32 SkillID) const
{
    FPlayerSkill DefaultSkill;
    return PlayerSkills.Contains(SkillID) ? PlayerSkills[SkillID] : DefaultSkill;
}

bool USkillManager::EquipSkill(int32 SkillID, int32 SlotIndex)
{
    if (!PlayerSkills.Contains(SkillID))
    {
        UE_LOG(LogTemp, Warning, TEXT("Skill not found: %d"), SkillID);
        return false;
    }

    if (SlotIndex < 0 || SlotIndex >= MaxEquippedSkills)
    {
        UE_LOG(LogTemp, Warning, TEXT("Invalid slot index: %d"), SlotIndex);
        return false;
    }

    // Check if slot is already occupied
    for (const auto& Pair : PlayerSkills)
    {
        const FPlayerSkill& Skill = Pair.Value;
        if (Skill.bIsEquipped && Skill.SlotIndex == SlotIndex && Skill.SkillID != SkillID)
        {
            UE_LOG(LogTemp, Warning, TEXT("Slot %d is already occupied"), SlotIndex);
            return false;
        }
    }

    FPlayerSkill& Skill = PlayerSkills[SkillID];
    Skill.bIsEquipped = true;
    Skill.SlotIndex = SlotIndex;

    UE_LOG(LogTemp, Log, TEXT("Skill %d equipped to slot %d"), SkillID, SlotIndex);
    return true;
}

bool USkillManager::UnequipSkill(int32 SkillID)
{
    if (!PlayerSkills.Contains(SkillID))
    {
        UE_LOG(LogTemp, Warning, TEXT("Skill not found: %d"), SkillID);
        return false;
    }

    FPlayerSkill& Skill = PlayerSkills[SkillID];
    if (!Skill.bIsEquipped)
    {
        UE_LOG(LogTemp, Warning, TEXT("Skill %d is not equipped"), SkillID);
        return false;
    }

    Skill.bIsEquipped = false;
    Skill.SlotIndex = -1;

    UE_LOG(LogTemp, Log, TEXT("Skill %d unequipped"), SkillID);
    return true;
}

TArray<FPlayerSkill> USkillManager::GetEquippedSkills() const
{
    TArray<FPlayerSkill> EquippedSkills;
    for (const auto& Pair : PlayerSkills)
    {
        const FPlayerSkill& Skill = Pair.Value;
        if (Skill.bIsEquipped)
        {
            EquippedSkills.Add(Skill);
        }
    }
    return EquippedSkills;
}

void USkillManager::AddProficiency(int32 SkillID, int32 Exp)
{
    if (!PlayerSkills.Contains(SkillID))
    {
        UE_LOG(LogTemp, Warning, TEXT("Skill not found: %d"), SkillID);
        return;
    }

    FPlayerSkill& Skill = PlayerSkills[SkillID];
    Skill.Proficiency += Exp;

    // Check for level up
    int32 NewLevel = (Skill.Proficiency / 100) + 1;
    if (NewLevel > MaxProficiencyLevel)
    {
        NewLevel = MaxProficiencyLevel;
        Skill.Proficiency = MaxProficiencyLevel * 100;
    }

    UE_LOG(LogTemp, Log, TEXT("Skill %d proficiency: %d, Level: %d"), SkillID, Skill.Proficiency, NewLevel);
}

int32 USkillManager::GetProficiencyLevel(int32 SkillID) const
{
    if (!PlayerSkills.Contains(SkillID))
    {
        return 0;
    }
    return (PlayerSkills[SkillID].Proficiency / 100) + 1;
}

bool USkillManager::CanChallengeMastery(int32 SkillID) const
{
    if (!PlayerSkills.Contains(SkillID))
    {
        return false;
    }
    return GetProficiencyLevel(SkillID) >= MaxProficiencyLevel;
}

bool USkillManager::UnlockMastery(int32 SkillID)
{
    if (!CanChallengeMastery(SkillID))
    {
        return false;
    }

    // TODO: Implement mastery unlock logic
    UE_LOG(LogTemp, Log, TEXT("Mastery unlocked for skill %d"), SkillID);
    return true;
}

TArray<FString> USkillManager::GetEquippedSkillTags() const
{
    TArray<FString> Tags;
    for (const auto& Pair : PlayerSkills)
    {
        const FPlayerSkill& Skill = Pair.Value;
        if (Skill.bIsEquipped && AllSkills.Contains(Skill.SkillID))
        {
            const FSkillData& SkillData = AllSkills[Skill.SkillID];
            Tags.Add(SkillData.FunctionTag);
            Tags.Add(SkillData.DamageTag);
        }
    }
    return Tags;
}

float USkillManager::CalculateResonanceBonus(const TArray<FString>& Tags, int32 SkillLevel) const
{
    // Count tag occurrences
    TMap<FString, int32> TagCounts;
    for (const FString& Tag : Tags)
    {
        TagCounts.FindOrAdd(Tag)++;
    }

    // Calculate bonus based on tag counts
    float Bonus = 1.0f;
    for (const auto& Pair : TagCounts)
    {
        int32 Count = Pair.Value;
        if (Count >= 3)
        {
            Bonus += 0.25f; // 25% bonus for 3+ same tags
        }
        else if (Count >= 2)
        {
            Bonus += 0.1f; // 10% bonus for 2 same tags
        }
    }

    // Add skill level bonus
    Bonus += (SkillLevel * 0.01f);

    return Bonus;
}