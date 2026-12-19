#include "Managers/AudioManager.h"

// FMOD 插件在 T1 基线中关闭；插件恢复后头文件可用时自动启用
#if __has_include("fmod_studio.hpp")
#include "fmod_studio.hpp"
#endif

bool UAudioManager::Initialize()
{
    // Initialize volume levels
    MusicVolume = 0.7f;
    SFXVolume = 0.8f;
    UIVolume = 0.9f;

    // Load sound banks
    LoadSoundBanks();

    UE_LOG(LogTemp, Log, TEXT("AudioManager initialized"));
    return true;
}

void UAudioManager::Shutdown()
{
    StopMusic();
    UnloadSoundBanks();
    UE_LOG(LogTemp, Log, TEXT("AudioManager shutdown"));
}

void UAudioManager::PlaySound(const FString& SoundName, const FVector& Location)
{
    PlaySoundInternal(SoundName, Location, 1.0f);
}

void UAudioManager::PlayMusic(const FString& MusicName, float FadeTime)
{
    // TODO: Implement FMOD music playback
    UE_LOG(LogTemp, Log, TEXT("Music played: %s"), *MusicName);
}

void UAudioManager::StopMusic(float FadeTime)
{
    // TODO: Implement FMOD music stop
    UE_LOG(LogTemp, Log, TEXT("Music stopped"));
}

void UAudioManager::SetMusicVolume(float Volume)
{
    MusicVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
    UE_LOG(LogTemp, Log, TEXT("Music volume set to: %f"), MusicVolume);
}

void UAudioManager::SetSFXVolume(float Volume)
{
    SFXVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
    UE_LOG(LogTemp, Log, TEXT("SFX volume set to: %f"), SFXVolume);
}

void UAudioManager::PlayUISound(const FString& SoundName)
{
    PlaySoundInternal(SoundName, FVector::ZeroVector, UIVolume);
}

void UAudioManager::PlayCharacterSound(const FString& SoundName, const FVector& Location)
{
    PlaySoundInternal(SoundName, Location, SFXVolume);
}

void UAudioManager::PlayEnvironmentSound(const FString& SoundName, const FVector& Location)
{
    PlaySoundInternal(SoundName, Location, SFXVolume * 0.8f);
}

void UAudioManager::PlayCombatSound(const FString& SoundName, const FVector& Location)
{
    PlaySoundInternal(SoundName, Location, SFXVolume);
}

void UAudioManager::LoadSoundBanks()
{
    // TODO: Implement FMOD bank loading
    UE_LOG(LogTemp, Log, TEXT("Sound banks loaded"));
}

void UAudioManager::UnloadSoundBanks()
{
    // TODO: Implement FMOD bank unloading
    UE_LOG(LogTemp, Log, TEXT("Sound banks unloaded"));
}

void UAudioManager::PlaySoundInternal(const FString& SoundName, const FVector& Location, float VolumeMultiplier)
{
    // TODO: Implement FMOD sound playback
    UE_LOG(LogTemp, Log, TEXT("Sound played: %s at location (%.2f, %.2f, %.2f) with volume %.2f"),
           *SoundName, Location.X, Location.Y, Location.Z, VolumeMultiplier);
}