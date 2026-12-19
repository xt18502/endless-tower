#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "EndlessTowerCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;

/**
 * 可玩原型角色：胶囊体 + 弹簧臂相机，不依赖任何项目美术资产
 * （占位网格用引擎自带 /Engine/BasicShapes/Cube）。
 *
 * 输入走 DefaultInput.ini 的轴/动作映射（传统 InputComponent，不依赖 Enhanced Input 资产）：
 *  MoveForward / MoveRight / Turn / LookUp / Jump / Attack
 */
UCLASS()
class ENDLESSTOWER_API AEndlessTowerCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    AEndlessTowerCharacter();

    virtual void BeginPlay() override;
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

    float GetHealth() const { return Health; }
    float GetMaxHealth() const { return MaxHealth; }

    /** 受伤（当前假人不反击，预留给后续敌人） */
    void ApplyDamage(float Amount);

protected:
    void MoveForward(float Value);
    void MoveRight(float Value);
    void Turn(float Value);
    void LookUp(float Value);
    void StartJump();
    void StopJump();
    void Attack();

    void RefreshHUD();

    UPROPERTY(VisibleAnywhere, Category = "Camera")
    TObjectPtr<USpringArmComponent> SpringArm;

    UPROPERTY(VisibleAnywhere, Category = "Camera")
    TObjectPtr<UCameraComponent> Camera;

    UPROPERTY(VisibleAnywhere, Category = "Visual")
    TObjectPtr<UStaticMeshComponent> PlaceholderMesh;

    UPROPERTY(EditAnywhere, Category = "Combat")
    float MaxHealth = 100.0f;

    UPROPERTY(VisibleAnywhere, Category = "Combat")
    float Health = 100.0f;

    UPROPERTY(EditAnywhere, Category = "Combat")
    float AttackDamage = 25.0f;

    UPROPERTY(EditAnywhere, Category = "Combat")
    float AttackRange = 2000.0f;
};
