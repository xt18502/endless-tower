#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DummyTarget.generated.h"

class UStaticMeshComponent;
class UUIManager;

/**
 * 训练假人：引擎方块 + 血量，被击倒后 2 秒自动重置。
 * 不依赖任何项目美术资产；受伤时把血量同步到 HUD，并用 Toast 弹伤害数字。
 */
UCLASS()
class ENDLESSTOWER_API ADummyTarget : public AActor
{
    GENERATED_BODY()

public:
    ADummyTarget();

    virtual void BeginPlay() override;

    void ApplyDamage(float Amount);

    float GetHealth() const { return Health; }
    float GetMaxHealth() const { return MaxHealth; }

protected:
    void HandleReset();
    void RefreshHUD();

    UUIManager* GetUIManager() const;

    UPROPERTY(VisibleAnywhere, Category = "Visual")
    TObjectPtr<UStaticMeshComponent> BodyMesh;

    UPROPERTY(EditAnywhere, Category = "Combat")
    float MaxHealth = 100.0f;

    UPROPERTY(VisibleAnywhere, Category = "Combat")
    float Health = 100.0f;

    FTimerHandle ResetTimer;
};
