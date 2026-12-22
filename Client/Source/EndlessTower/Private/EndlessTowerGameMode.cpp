#include "EndlessTowerGameMode.h"
#include "EndlessTowerGameInstance.h"
#include "Managers/SteamManager.h"
#include "Managers/NetworkManager.h"
#include "Managers/UIManager.h"

AEndlessTowerGameMode::AEndlessTowerGameMode()
{
    bGameStarted = false;
    bGamePaused = false;
    CurrentFloor = 1;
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

            // Connect to server：只传主机，端口由 NetworkManager 按 8001–8008 映射
            UNetworkManager* NetworkManager = GameInstance->GetNetworkManager();
            if (NetworkManager && !NetworkManager->ConnectToServer(TEXT("127.0.0.1")))
            {
                UE_LOG(LogTemp, Error, TEXT("Failed to create gRPC channels for tower services"));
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