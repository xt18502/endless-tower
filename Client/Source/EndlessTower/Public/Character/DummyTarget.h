#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "DummyTarget.generated.h"

class UStaticMeshComponent;
class UUIManager;
class ATowerFloorActor;

/**
 * 训练假人：引擎方块 + 血量。
 * - 独立摆放时：被击倒后 2 秒自动重置；
 * - 属于某一层塔（SetOwningFloor）时：击倒后通知层并销毁，用于「清空本层出传送门」。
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

    /** 归属塔层：击倒后不再自动重置，改为通知该层 */
    void SetOwningFloor(ATowerFloorActor* InFloor);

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

    /** 非塔层假人：倒地后是否自动重置 */
    UPROPERTY(EditAnywhere, Category = "Combat")
    bool bAutoReset = true;

    TWeakObjectPtr<ATowerFloorActor> OwningFloor;

    FTimerHandle ResetTimer;
};
