#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PortalActor.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UPrimitiveComponent;

/** 层间传送门：玩家走进触发盒后通知 GameMode 进入下一层 */
UCLASS()
class ENDLESSTOWER_API APortalActor : public AActor
{
    GENERATED_BODY()

public:
    APortalActor();

protected:
    virtual void BeginPlay() override;

    UFUNCTION()
    void HandleBeginOverlap(
        UPrimitiveComponent* OverlappedComponent,
        AActor* OtherActor,
        UPrimitiveComponent* OtherComp,
        int32 OtherBodyIndex,
        bool bFromSweep,
        const FHitResult& SweepResult);

    UPROPERTY(VisibleAnywhere, Category = "Portal")
    TObjectPtr<UBoxComponent> TriggerBox;

    UPROPERTY(VisibleAnywhere, Category = "Visual")
    TObjectPtr<UStaticMeshComponent> PortalMesh;

    bool bConsumed = false;
};
