#include "EndlessTowerGameMode.h"
#include "Character/DummyTarget.h"
#include "Character/EndlessTowerCharacter.h"
#include "EndlessTowerGameInstance.h"
#include "Engine/World.h"
#include "Managers/SteamManager.h"
#include "Managers/NetworkManager.h"
#include "Managers/TowerManager.h"
#include "Managers/UIManager.h"
#include "TimerManager.h"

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

    // 可玩原型：在玩家前方放一个训练假人
    SpawnTrainingDummy();
}

void AEndlessTowerGameMode::SpawnTrainingDummy()
{
    UWorld* World = GetWorld();
    if (World == nullptr || TrainingDummy != nullptr)
    {
        return;
    }

    APawn* PlayerPawn = nullptr;
    if (APlayerController* PlayerController = World->GetFirstPlayerController())
    {
        PlayerPawn = PlayerController->GetPawn();
    }

    if (PlayerPawn == nullptr)
    {
        // GameMode::BeginPlay 可能早于 Pawn 生成：下一帧重试；最多 120 帧，避免无 PlayerStart 时空转
        if (++DummySpawnRetries <= 120)
        {
            World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &AEndlessTowerGameMode::SpawnTrainingDummy));
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[GameMode] 未找到玩家 Pawn，跳过假人生成"));
        }
        return;
    }

    const FVector PlayerLocation = PlayerPawn->GetActorLocation();
    const FVector Forward = PlayerPawn->GetActorForwardVector();
    const FVector SpawnLocation(PlayerLocation + Forward * 450.0f + FVector(0.0f, 0.0f, 90.0f));

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

    TrainingDummy = World->SpawnActor<ADummyTarget>(
        ADummyTarget::StaticClass(),
        SpawnLocation,
        FRotator(0.0f, 180.0f, 0.0f),
        SpawnParams);

    UE_LOG(LogTemp, Log, TEXT("[GameMode] 训练假人生成: %s"), TrainingDummy ? TEXT("成功") : TEXT("失败"));
}

void AEndlessTowerGameMode::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    // Game tick logic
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