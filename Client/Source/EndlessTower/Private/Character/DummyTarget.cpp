#include "Character/DummyTarget.h"

#include "Components/StaticMeshComponent.h"
#include "EndlessTowerGameInstance.h"
#include "Engine/World.h"
#include "Managers/UIManager.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

ADummyTarget::ADummyTarget()
{
    PrimaryActorTick.bCanEverTick = false;

    BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
    SetRootComponent(BodyMesh);
    BodyMesh->SetCollisionProfileName(TEXT("BlockAll"));
    BodyMesh->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.8f));

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeMesh.Succeeded())
    {
        BodyMesh->SetStaticMesh(CubeMesh.Object);
    }
}

void ADummyTarget::BeginPlay()
{
    Super::BeginPlay();

    Health = MaxHealth;
    RefreshHUD();

    UE_LOG(LogTemp, Log, TEXT("[Dummy] 假人生成 HP=%.0f/%.0f"), Health, MaxHealth);
}

UUIManager* ADummyTarget::GetUIManager() const
{
    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        return GameInstance->GetUIManager();
    }
    return nullptr;
}

void ADummyTarget::ApplyDamage(float Amount)
{
    if (Health <= 0.0f)
    {
        // 已倒地，等重置
        return;
    }

    Health = FMath::Clamp(Health - Amount, 0.0f, MaxHealth);
    RefreshHUD();

    if (UUIManager* UIManager = GetUIManager())
    {
        // 伤害数字：复用 Toast
        UIManager->ShowToast(
            FText::FromString(FString::Printf(TEXT("-%d"), FMath::RoundToInt(Amount))),
            1.0f,
            FLinearColor(1.0f, 0.45f, 0.2f, 1.0f));
    }

    if (Health <= 0.0f)
    {
        UE_LOG(LogTemp, Log, TEXT("[Dummy] 假人倒地，2 秒后重置"));

        if (UUIManager* UIManager = GetUIManager())
        {
            UIManager->ShowSuccess(TEXT("假人倒地，2 秒后重置"), 2.0f);
        }

        if (UWorld* World = GetWorld())
        {
            World->GetTimerManager().SetTimer(ResetTimer, this, &ADummyTarget::HandleReset, 2.0f, false);
        }
    }
}

void ADummyTarget::HandleReset()
{
    Health = MaxHealth;
    RefreshHUD();

    if (UUIManager* UIManager = GetUIManager())
    {
        UIManager->ShowNotification(TEXT("假人已重置"), 1.5f);
    }

    UE_LOG(LogTemp, Log, TEXT("[Dummy] 假人已重置 HP=%.0f"), Health);
}

void ADummyTarget::RefreshHUD()
{
    if (UUIManager* UIManager = GetUIManager())
    {
        UIManager->UpdateDummyHealthHUD(Health, MaxHealth);
    }
}
