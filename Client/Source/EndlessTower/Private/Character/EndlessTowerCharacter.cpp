#include "Character/EndlessTowerCharacter.h"

#include "Camera/CameraComponent.h"
#include "Character/DummyTarget.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EndlessTowerGameInstance.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/SpringArmComponent.h"
#include "Managers/UIManager.h"
#include "UObject/ConstructorHelpers.h"

AEndlessTowerCharacter::AEndlessTowerCharacter()
{
    PrimaryActorTick.bCanEverTick = true;

    GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);

    bUseControllerRotationYaw = true;
    bUseControllerRotationPitch = false;
    bUseControllerRotationRoll = false;

    UCharacterMovementComponent* Movement = GetCharacterMovement();
    Movement->bOrientRotationToMovement = false;
    Movement->MaxWalkSpeed = 600.0f;
    Movement->JumpZVelocity = 600.0f;
    Movement->AirControl = 0.35f;

    SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
    SpringArm->SetupAttachment(RootComponent);
    SpringArm->TargetArmLength = 320.0f;
    SpringArm->SocketOffset = FVector(0.0f, 0.0f, 60.0f);
    SpringArm->bUsePawnControlRotation = true;

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
    Camera->bUsePawnControlRotation = false;

    // 引擎自带方块做占位，不引入任何项目美术资产
    PlaceholderMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaceholderMesh"));
    PlaceholderMesh->SetupAttachment(GetCapsuleComponent());
    PlaceholderMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -34.0f));
    PlaceholderMesh->SetRelativeScale3D(FVector(0.5f, 0.5f, 1.4f));
    PlaceholderMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeMesh.Succeeded())
    {
        PlaceholderMesh->SetStaticMesh(CubeMesh.Object);
    }
}

void AEndlessTowerCharacter::BeginPlay()
{
    Super::BeginPlay();

    Health = MaxHealth;
    RefreshHUD();

    UE_LOG(LogTemp, Log, TEXT("[Character] 可玩角色就绪 HP=%.0f/%.0f"), Health, MaxHealth);
}

void AEndlessTowerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);

    PlayerInputComponent->BindAxis(TEXT("MoveForward"), this, &AEndlessTowerCharacter::MoveForward);
    PlayerInputComponent->BindAxis(TEXT("MoveRight"), this, &AEndlessTowerCharacter::MoveRight);
    PlayerInputComponent->BindAxis(TEXT("Turn"), this, &AEndlessTowerCharacter::Turn);
    PlayerInputComponent->BindAxis(TEXT("LookUp"), this, &AEndlessTowerCharacter::LookUp);

    PlayerInputComponent->BindAction(TEXT("Jump"), IE_Pressed, this, &AEndlessTowerCharacter::StartJump);
    PlayerInputComponent->BindAction(TEXT("Jump"), IE_Released, this, &AEndlessTowerCharacter::StopJump);
    PlayerInputComponent->BindAction(TEXT("Attack"), IE_Pressed, this, &AEndlessTowerCharacter::Attack);
}

void AEndlessTowerCharacter::MoveForward(float Value)
{
    if (Controller == nullptr || FMath::IsNearlyZero(Value))
    {
        return;
    }

    const FRotator YawRotation(0.0f, Controller->GetControlRotation().Yaw, 0.0f);
    const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
    AddMovementInput(Direction, Value);
}

void AEndlessTowerCharacter::MoveRight(float Value)
{
    if (Controller == nullptr || FMath::IsNearlyZero(Value))
    {
        return;
    }

    const FRotator YawRotation(0.0f, Controller->GetControlRotation().Yaw, 0.0f);
    const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
    AddMovementInput(Direction, Value);
}

void AEndlessTowerCharacter::Turn(float Value)
{
    AddControllerYawInput(Value);
}

void AEndlessTowerCharacter::LookUp(float Value)
{
    AddControllerPitchInput(Value);
}

void AEndlessTowerCharacter::StartJump()
{
    Jump();
}

void AEndlessTowerCharacter::StopJump()
{
    StopJumping();
}

void AEndlessTowerCharacter::Attack()
{
    if (Camera == nullptr || GetWorld() == nullptr)
    {
        return;
    }

    const FVector Start = Camera->GetComponentLocation();
    const FVector End = Start + Camera->GetForwardVector() * AttackRange;

    FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CharacterAttack), false, this);
    FHitResult HitResult;
    const bool bHit = GetWorld()->SweepSingleByChannel(
        HitResult,
        Start,
        End,
        FQuat::Identity,
        ECC_Visibility,
        FCollisionShape::MakeSphere(30.0f),
        QueryParams);

    if (!bHit)
    {
        UE_LOG(LogTemp, Verbose, TEXT("[Character] 攻击未命中"));
        return;
    }

    if (ADummyTarget* Dummy = Cast<ADummyTarget>(HitResult.GetActor()))
    {
        UE_LOG(LogTemp, Log, TEXT("[Character] 命中假人，造成 %.0f 伤害"), AttackDamage);
        Dummy->ApplyDamage(AttackDamage);
    }
    else
    {
        UE_LOG(LogTemp, Verbose, TEXT("[Character] 命中 %s（非假人）"), *GetNameSafe(HitResult.GetActor()));
    }
}

void AEndlessTowerCharacter::ApplyDamage(float Amount)
{
    Health = FMath::Clamp(Health - Amount, 0.0f, MaxHealth);
    RefreshHUD();
}

void AEndlessTowerCharacter::RefreshHUD()
{
    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        if (UUIManager* UIManager = GameInstance->GetUIManager())
        {
            UIManager->UpdatePlayerHealthHUD(Health, MaxHealth);
        }
    }
}
