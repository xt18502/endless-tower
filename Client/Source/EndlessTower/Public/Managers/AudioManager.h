#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "AudioManager.generated.h"

class UFMODAudioComponent;

UCLASS()
class ENDLESSTOWER_API UAudioManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // FMOD Studio integration
    void PlaySound(const FString& SoundName, const FVector& Location = FVector::ZeroVector);
    void PlayMusic(const FString& MusicName, float FadeTime = 1.0f);
    void StopMusic(float FadeTime = 1.0f);
    void SetMusicVolume(float Volume);
    void SetSFXVolume(float Volume);

    // Sound categories
    void PlayUISound(const FString& SoundName);
    void PlayCharacterSound(const FString& SoundName, const FVector& Location);
    void PlayEnvironmentSound(const FString& SoundName, const FVector& Location);
    void PlayCombatSound(const FString& SoundName, const FVector& Location);

protected:
    // FMOD banks
    TMap<FString, FString> SoundBanks;
    
    // Volume levels
    float MusicVolume;
    float SFXVolume;
    float UIVolume;

    // Helper functions
    void LoadSoundBanks();
    void UnloadSoundBanks();
    void PlaySoundInternal(const FString& SoundName, const FVector& Location, float VolumeMultiplier = 1.0f);
};
