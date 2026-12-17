#include "Managers/CharacterManager.h"

bool UCharacterManager::Initialize()
{
    // Initialize default values
    Strength = 0;
    Agility = 0;
    Intelligence = 0;
    Constitution = 0;
    BaseLevel = 1;
    SeasonLevel = 0;
    AvailablePoints = 0;
    CurrentExperience = 0;

    UE_LOG(LogTemp, Log, TEXT("CharacterManager initialized"));
    return true;
}

void UCharacterManager::Shutdown()
{
    UE_LOG(LogTemp, Log, TEXT("CharacterManager shutdown"));
}

void UCharacterManager::SetAttributes(uint32 NewStrength, uint32 NewAgility, uint32 NewIntelligence, uint32 NewConstitution)
{
    Strength = NewStrength;
    Agility = NewAgility;
    Intelligence = NewIntelligence;
    Constitution = NewConstitution;

    UE_LOG(LogTemp, Log, TEXT("Attributes set: Strength=%d, Agility=%d, Intelligence=%d, Constitution=%d"),
           Strength, Agility, Intelligence, Constitution);
}

void UCharacterManager::GetAttributes(uint32& OutStrength, uint32& OutAgility, uint32& OutIntelligence, uint32& OutConstitution) const
{
    OutStrength = Strength;
    OutAgility = Agility;
    OutIntelligence = Intelligence;
    OutConstitution = Constitution;
}

void UCharacterManager::SetLevel(uint32 NewBaseLevel, uint32 NewSeasonLevel)
{
    BaseLevel = NewBaseLevel;
    SeasonLevel = NewSeasonLevel;

    UE_LOG(LogTemp, Log, TEXT("Level set: Base=%d, Season=%d"), BaseLevel, SeasonLevel);
}

void UCharacterManager::GetLevel(uint32& OutBaseLevel, uint32& OutSeasonLevel) const
{
    OutBaseLevel = BaseLevel;
    OutSeasonLevel = SeasonLevel;
}

void UCharacterManager::AddExperience(uint64 Experience)
{
    CurrentExperience += Experience;
    UE_LOG(LogTemp, Log, TEXT("Experience added: %llu, Total: %llu"), Experience, CurrentExperience);
}

uint64 UCharacterManager::GetCurrentExperience() const
{
    return CurrentExperience;
}

void UCharacterManager::SetAvailablePoints(uint32 Points)
{
    AvailablePoints = Points;
    UE_LOG(LogTemp, Log, TEXT("Available points set: %d"), AvailablePoints);
}

uint32 UCharacterManager::GetAvailablePoints() const
{
    return AvailablePoints;
}

bool UCharacterManager::AllocateAttribute(const FString& AttributeType, uint32 Points)
{
    if (AvailablePoints < Points)
    {
        UE_LOG(LogTemp, Warning, TEXT("Not enough available points: %d required, %d available"), Points, AvailablePoints);
        return false;
    }

    if (AttributeType == "Strength")
    {
        Strength += Points;
    }
    else if (AttributeType == "Agility")
    {
        Agility += Points;
    }
    else if (AttributeType == "Intelligence")
    {
        Intelligence += Points;
    }
    else if (AttributeType == "Constitution")
    {
        Constitution += Points;
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("Invalid attribute type: %s"), *AttributeType);
        return false;
    }

    AvailablePoints -= Points;
    UE_LOG(LogTemp, Log, TEXT("Allocated %d points to %s, remaining: %d"), Points, *AttributeType, AvailablePoints);
    return true;
}

void UCharacterManager::ResetAttributes()
{
    AvailablePoints += Strength + Agility + Intelligence + Constitution;
    Strength = 0;
    Agility = 0;
    Intelligence = 0;
    Constitution = 0;

    UE_LOG(LogTemp, Log, TEXT("Attributes reset, available points: %d"), AvailablePoints);
}

float UCharacterManager::GetDamageBonus() const
{
    return BaseDamageBonus + (Strength * StrengthDamageMultiplier);
}

float UCharacterManager::GetAttackSpeed() const
{
    return BaseAttackSpeed + (Agility * AgilityAttackSpeedMultiplier);
}

float UCharacterManager::GetSpellPower() const
{
    return BaseSpellPower + (Intelligence * IntelligenceSpellPowerMultiplier);
}

float UCharacterManager::GetMaxHealth() const
{
    return BaseMaxHealth + (Constitution * ConstitutionHealthMultiplier);
}