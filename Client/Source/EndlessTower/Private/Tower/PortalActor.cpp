#include "Tower/PortalActor.h"

#include "Character/EndlessTowerCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EndlessTowerGameMode.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

APortalActor::APortalActor()
{
    PrimaryActorTick.bCanEverTick = false;

    TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
    SetRootComponent(TriggerBox);
    TriggerBox->SetBoxExtent(FVector(120.0f, 120.0f, 150.0f));
    TriggerBox->SetCollisionProfileName(TEXT("Trigger"));
    TriggerBox->SetGenerateOverlapEvents(true);

    PortalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PortalMesh"));
    PortalMesh->SetupAttachment(TriggerBox);
    PortalMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 150.0f));
    PortalMesh->SetRelativeScale3D(FVector(1.2f, 0.2f, 3.0f));
    PortalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeMesh.Succeeded())
    {
        PortalMesh->SetStaticMesh(CubeMesh.Object);
    }
}

void APortalActor::BeginPlay()
{
    Super::BeginPlay();

    if (TriggerBox)
    {
        TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &APortalActor::HandleBeginOverlap);
    }
}

void APortalActor::HandleBeginOverlap(
    UPrimitiveComponent* OverlappedComponent,
    AActor* OtherActor,
    UPrimitiveComponent* OtherComp,
    int32 OtherBodyIndex,
    bool bFromSweep,
    const FHitResult& SweepResult)
{
    if (bConsumed || OtherActor == nullptr)
    {
        return;
    }

    if (Cast<AEndlessTowerCharacter>(OtherActor) == nullptr)
    {
        return;
    }

    bConsumed = true;

    UWorld* World = GetWorld();
    AEndlessTowerGameMode* GameMode = World ? World->GetAuthGameMode<AEndlessTowerGameMode>() : nullptr;
    if (GameMode)
    {
        // 服务端模式下由 GameMode 决定是本地推进还是提交通关结算（CompleteFloor）
        UE_LOG(LogTemp, Log, TEXT("[Portal] 玩家进入传送门，提交通关结算"));
        GameMode->HandlePortalEntered();
    }
}
