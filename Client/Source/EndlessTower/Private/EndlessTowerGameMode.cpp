#include "EndlessTowerGameMode.h"
#include "Character/EndlessTowerCharacter.h"
#include "EndlessTowerGameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Managers/SteamManager.h"
#include "Managers/NetworkManager.h"
#include "Managers/TowerManager.h"
#include "Managers/UIManager.h"
#include "TimerManager.h"
#include "Tower/TowerFloorActor.h"

AEndlessTowerGameMode::AEndlessTowerGameMode()
{
    bGameStarted = false;
    bGamePaused = false;
    CurrentFloor = 1;

    // 可玩原型：默认 Pawn 换成带相机与攻击的 C++ 角色
    DefaultPawnClass = AEndlessTowerCharacter::StaticClass();
}

void AEndlessTowerGameMode::BeginPlay()
{
    Super::BeginPlay();

    // Initialize game systems
    InitializeGameSystems();

    // Show main menu
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    if (GameInstance)
    {
        UUIManager* UIManager = GameInstance->GetUIManager();
        if (UIManager)
        {
            UIManager->ShowMainMenu();
        }
    }

    UE_LOG(LogTemp, Log, TEXT("EndlessTowerGameMode BeginPlay"));

    // 塔层原点取 PlayerStart：每层都在同一位置铺开，便于连续爬层
    if (APlayerController* PlayerController = GetWorld()->GetFirstPlayerController())
    {
        if (AActor* PlayerStart = FindPlayerStart(PlayerController))
        {
            FloorOrigin = PlayerStart->GetActorLocation();
        }
    }

    BuildFloor(1);
}

void AEndlessTowerGameMode::BuildFloor(int32 FloorNumber)
{
    UWorld* World = GetWorld();
    if (World == nullptr)
    {
        return;
    }

    if (CurrentFloorActor)
    {
        CurrentFloorActor->Destroy();
        CurrentFloorActor = nullptr;
    }

    CurrentFloor = FloorNumber;

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    CurrentFloorActor = World->SpawnActor<ATowerFloorActor>(
        ATowerFloorActor::StaticClass(),
        FloorOrigin,
        FRotator::ZeroRotator,
        SpawnParams);

    if (CurrentFloorActor == nullptr)
    {
        UE_LOG(LogTemp, Error, TEXT("[GameMode] 第 %d 层生成失败"), FloorNumber);
        return;
    }

    CurrentFloorActor->BuildFloor(CurrentFloor, TowerSeed);

    // Pawn 可能还没生成：标记后由 Tick 完成落地
    bPlayerPlacedForFloor = false;

    UpdateFloorHUD();

    UE_LOG(LogTemp, Log, TEXT("[GameMode] 进入第 %d 层（seed=%d，原点 %s）"), CurrentFloor, TowerSeed, *FloorOrigin.ToCompactString());
}

void AEndlessTowerGameMode::AdvanceFloor()
{
    if (bAdvancingFloor)
    {
        return;
    }
    bAdvancingFloor = true;

    const int32 ClearedFloor = CurrentFloor;

    // 奖励先占位：金币 / 经验
    Gold += 50;
    Experience += 20;

    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        if (UUIManager* UIManager = GameInstance->GetUIManager())
        {
            UIManager->ShowSuccess(
                FString::Printf(TEXT("第 %d 层通关：+50 金币 +20 经验（累计 %d 金币 / %d 经验）"), ClearedFloor, Gold, Experience),
                2.5f);
        }
    }

    // 下一帧再拆旧层/铺新层，避免在传送门自己的 Overlap 回调里把它销毁
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &AEndlessTowerGameMode::AdvanceFloorInternal));
    }
    else
    {
        bAdvancingFloor = false;
    }
}

void AEndlessTowerGameMode::AdvanceFloorInternal()
{
    const int32 NextFloor = FMath::Max(1, CurrentFloor) + 1;
    BuildFloor(NextFloor);

    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        if (UUIManager* UIManager = GameInstance->GetUIManager())
        {
            UIManager->ShowToast(FText::FromString(FString::Printf(TEXT("进入第 %d 层"), CurrentFloor)), 2.0f);
        }
    }

    bAdvancingFloor = false;
}

void AEndlessTowerGameMode::UpdateFloorHUD()
{
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UUIManager* UIManager = GameInstance ? GameInstance->GetUIManager() : nullptr;
    if (UIManager == nullptr)
    {
        return;
    }

    float PlayerHealth = 100.0f;
    if (UWorld* World = GetWorld())
    {
        if (APlayerController* PlayerController = World->GetFirstPlayerController())
        {
            if (AEndlessTowerCharacter* Character = Cast<AEndlessTowerCharacter>(PlayerController->GetPawn()))
            {
                PlayerHealth = Character->GetHealth();
            }
        }
    }

    UIManager->UpdateHUD(CurrentFloor, FMath::RoundToInt(PlayerHealth), 100, Gold);
}

void AEndlessTowerGameMode::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    if (CurrentFloorActor == nullptr)
    {
        return;
    }

    UWorld* World = GetWorld();
    APlayerController* PlayerController = World ? World->GetFirstPlayerController() : nullptr;
    APawn* Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;
    if (Pawn == nullptr)
    {
        return;
    }

    // Pawn 可能晚于 GameMode::BeginPlay 生成：出现后放到本层起点
    if (!bPlayerPlacedForFloor)
    {
        Pawn->SetActorLocation(CurrentFloorActor->GetStartLocation(), false, nullptr, ETeleportType::TeleportPhysics);
        bPlayerPlacedForFloor = true;
        return;
    }

    // 掉出楼层时拉回本层起点，避免无限坠落
    if (Pawn->GetActorLocation().Z < FloorOrigin.Z - 1200.0f)
    {
        Pawn->SetActorLocation(CurrentFloorActor->GetStartLocation(), false, nullptr, ETeleportType::TeleportPhysics);
        UE_LOG(LogTemp, Warning, TEXT("[GameMode] 玩家掉出楼层，已拉回本层起点"));
    }
}

void AEndlessTowerGameMode::StartGame()
{
    bGameStarted = true;
    bGamePaused = false;
    CurrentFloor = 1;

    // Start tower climb
    StartTowerClimb();

    UE_LOG(LogTemp, Log, TEXT("Game started"));
}

void AEndlessTowerGameMode::PauseGame()
{
    if (bGameStarted)
    {
        bGamePaused = true;
        // TODO: Pause game logic
        UE_LOG(LogTemp, Log, TEXT("Game paused"));
    }
}

void AEndlessTowerGameMode::ResumeGame()
{
    if (bGameStarted && bGamePaused)
    {
        bGamePaused = false;
        // TODO: Resume game logic
        UE_LOG(LogTemp, Log, TEXT("Game resumed"));
    }
}

void AEndlessTowerGameMode::EndGame()
{
    bGameStarted = false;
    bGamePaused = false;
    CurrentFloor = 1;

    // Show main menu
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    if (GameInstance)
    {
        UUIManager* UIManager = GameInstance->GetUIManager();
        if (UIManager)
        {
            UIManager->ShowMainMenu();
        }
    }

    UE_LOG(LogTemp, Log, TEXT("Game ended"));
}

void AEndlessTowerGameMode::OnPlayerJoined(APlayerController* NewPlayer)
{
    // Setup player controller
    SetupPlayerController(NewPlayer);

    // Check Steam connection
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    if (GameInstance)
    {
        USteamManager* SteamManager = GameInstance->GetSteamManager();
        if (SteamManager && SteamManager->IsSteamInitialized())
        {
            uint64 SteamID = SteamManager->GetSteamID();
            GameInstance->SetPlayerSteamID(SteamID);
            GameInstance->SetIsLoggedIn(true);

            // Connect to gateway (address comes from Config/DefaultGame.ini)
            UNetworkManager* NetworkManager = GameInstance->GetNetworkManager();
            if (NetworkManager)
            {
                NetworkManager->ConnectToGateway();
            }
        }
    }

    UE_LOG(LogTemp, Log, TEXT("Player joined"));
}

void AEndlessTowerGameMode::OnPlayerLeft(APlayerController* ExitingPlayer)
{
    // Clean up player data
    UE_LOG(LogTemp, Log, TEXT("Player left"));
}

void AEndlessTowerGameMode::StartTowerClimb()
{
    // Initialize tower climb
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    if (GameInstance)
    {
        UTowerManager* TowerManager = GameInstance->GetTowerManager();
        if (TowerManager)
        {
            // Generate first floor
            TArray<FString> PlayerTags;
            FFloorLayout FirstFloor = TowerManager->GenerateFloor(1, PlayerTags);
            CurrentFloor = 1;

            // Update HUD
            UUIManager* UIManager = GameInstance->GetUIManager();
            if (UIManager)
            {
                UIManager->UpdateHUD(CurrentFloor, 100, 100, 0);
                UIManager->ShowHUD(true);
            }
        }
    }

    UE_LOG(LogTemp, Log, TEXT("Tower climb started"));
}

void AEndlessTowerGameMode::CompleteTowerFloor(int32 FloorNumber, bool Victory)
{
    if (Victory)
    {
        CurrentFloor = FloorNumber + 1;
        UE_LOG(LogTemp, Log, TEXT("Floor %d completed, moving to floor %d"), FloorNumber, CurrentFloor);
    }
    else
    {
        UE_LOG(LogTemp, Log, TEXT("Floor %d failed"), FloorNumber);
    }
}

void AEndlessTowerGameMode::InitializeGameSystems()
{
    // Systems are initialized in GameInstance
    UE_LOG(LogTemp, Log, TEXT("Game systems initialized"));
}

void AEndlessTowerGameMode::SetupPlayerController(APlayerController* PlayerController)
{
    // Setup player input and camera
    UE_LOG(LogTemp, Log, TEXT("Player controller setup"));
}