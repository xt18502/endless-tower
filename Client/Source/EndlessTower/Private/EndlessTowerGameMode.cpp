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
            if (!NetworkManager || !NetworkManager->ConnectToServer(TEXT("127.0.0.1")))
            {
                UE_LOG(LogTemp, Error, TEXT("Failed to create gRPC channels for tower services"));
            }
            else
            {
                // 登录成功即拉起 8004 数据层（背包三页 + 邮件），界面本轮不铺
                RequestItemSnapshot(SteamID);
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
        // 进塔前先查塔门状态；没有塔 id 就不发请求（不编造 tower_id）
        UNetworkManager* NetworkManager = GameInstance->GetNetworkManager();
        if (NetworkManager && NetworkManager->IsConnected() && !CurrentTowerId.IsEmpty())
        {
            const uint64 PlayerSteamID = GameInstance->GetPlayerSteamID();
            NetworkManager->GetTowerGateStatus(PlayerSteamID, CurrentTowerId,
                [](const FNetworkResult& Result, const TArray<FTowerGateStatus>& Gates)
                {
                    if (!Result.IsOk())
                    {
                        UE_LOG(LogTemp, Warning, TEXT("GetTowerGateStatus failed: error_code=%d %s"), Result.ErrorCode, *Result.ErrorMessage);
                        return;
                    }

                    UE_LOG(LogTemp, Log, TEXT("Tower gate status: %d gates"), Gates.Num());
                    for (const FTowerGateStatus& Gate : Gates)
                    {
                        UE_LOG(LogTemp, Log, TEXT("  gate %u: %u/%u unlocked=%d"),
                            Gate.GateID, Gate.CurrentFragments, Gate.RequiredFragments, Gate.bUnlocked ? 1 : 0);
                    }
                });
        }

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

void AEndlessTowerGameMode::SetCurrentTowerId(const FString& TowerId)
{
    CurrentTowerId = TowerId.TrimStartAndEnd();
    UE_LOG(LogTemp, Log, TEXT("Current tower id set to \"%s\""), *CurrentTowerId);
}

void AEndlessTowerGameMode::UnlockCurrentTowerGate(uint32 GateId, uint32 CollectedFragments)
{
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UNetworkManager* NetworkManager = GameInstance ? GameInstance->GetNetworkManager() : nullptr;
    if (!NetworkManager || !NetworkManager->IsConnected())
    {
        UE_LOG(LogTemp, Warning, TEXT("UnlockCurrentTowerGate skipped: not connected"));
        return;
    }

    if (CurrentTowerId.IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("UnlockCurrentTowerGate skipped: tower id not set"));
        return;
    }

    const uint64 PlayerSteamID = GameInstance->GetPlayerSteamID();
    // 幂等键留空，由 NetworkManager 生成；重复点击不会重复扣碎片
    NetworkManager->UnlockTowerGate(PlayerSteamID, CurrentTowerId, GateId, CollectedFragments, FString(),
        [](const FNetworkResult& Result, const FTowerGateStatus& Gate, bool bReplayed)
        {
            if (!Result.IsOk())
            {
                // GATE_ALREADY_UNLOCKED / GATE_SHARD_MISMATCH 等业务码原样透传
                UE_LOG(LogTemp, Warning, TEXT("UnlockTowerGate failed: error_code=%d %s"), Result.ErrorCode, *Result.ErrorMessage);
                return;
            }

            UE_LOG(LogTemp, Log, TEXT("Tower gate %u unlocked=%d replayed=%d (%u/%u fragments)"),
                Gate.GateID, Gate.bUnlocked ? 1 : 0, bReplayed ? 1 : 0, Gate.CurrentFragments, Gate.RequiredFragments);
        });
}

void AEndlessTowerGameMode::RequestItemSnapshot(uint64 SteamID)
{
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UNetworkManager* NetworkManager = GameInstance ? GameInstance->GetNetworkManager() : nullptr;
    if (!NetworkManager || !NetworkManager->IsConnected())
    {
        UE_LOG(LogTemp, Warning, TEXT("RequestItemSnapshot skipped: not connected"));
        return;
    }

    constexpr uint32 PageSize = 50;
    const EInventoryTab Tabs[] = { EInventoryTab::TowerStone, EInventoryTab::Consumable, EInventoryTab::Material };

    for (EInventoryTab Tab : Tabs)
    {
        NetworkManager->GetInventory(SteamID, Tab, 0, PageSize,
            [Tab](const FNetworkResult& Result, const FInventoryPage& Page)
            {
                if (!Result.IsOk())
                {
                    UE_LOG(LogTemp, Warning, TEXT("GetInventory(tab=%d) failed: error_code=%d %s"),
                        static_cast<int32>(Tab), Result.ErrorCode, *Result.ErrorMessage);
                    return;
                }

                UE_LOG(LogTemp, Log, TEXT("GetInventory(tab=%d): %d stacks, %d items, %u/%u slots, total=%u"),
                    static_cast<int32>(Tab), Page.Stacks.Num(), Page.Items.Num(), Page.UsedSlots, Page.Capacity, Page.Total);
            });
    }

    NetworkManager->GetMailbox(SteamID, 0, 20, false,
        [](const FNetworkResult& Result, const FMailboxPage& Page)
        {
            if (!Result.IsOk())
            {
                UE_LOG(LogTemp, Warning, TEXT("GetMailbox failed: error_code=%d %s"), Result.ErrorCode, *Result.ErrorMessage);
                return;
            }

            UE_LOG(LogTemp, Log, TEXT("GetMailbox: %d mails, total=%u"), Page.Mails.Num(), Page.Total);
        });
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