#include "EndlessTowerGameMode.h"
#include "Character/EndlessTowerCharacter.h"
#include "CollisionQueryParams.h"
#include "EndlessTowerGameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Managers/SteamManager.h"
#include "Managers/NetworkManager.h"
#include "Managers/TowerManager.h"
#include "Managers/UIManager.h"
#include "TimerManager.h"
#include "Tower/TowerFloorActor.h"
#include "Tower/TowerFloorParams.h"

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

    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());

    // Show main menu
    if (GameInstance)
    {
        UUIManager* UIManager = GameInstance->GetUIManager();
        if (UIManager)
        {
            UIManager->ShowMainMenu();
        }
    }

    UE_LOG(LogTemp, Log, TEXT("EndlessTowerGameMode BeginPlay"));

    // 塔层原点：默认取地图 PlayerStart，也可用固定点（地图自带墙体压住出生点时）
    ResolveFloorOrigin();

    // 先打印实际生效的配置（DefaultGame.ini 可能被 Saved/Config 覆盖）
    LogEffectiveConfig();

    if (UTowerManager* Tower = GetTowerManager())
    {
        Tower->SetServerDriven(bUseServerTower);
        // 服务端链路任何一步失败：立刻铺本地占位层，避免空场
        Tower->SetServerFailureHandler([this](const FString& Reason)
        {
            EnsurePlaceholderFloor(Reason);
        });

        if (bUseServerTower)
        {
            Tower->OnFloorReady([this](const FTowerFloorParams& Params)
            {
                BuildFloorFromServer(Params);
            });
        }
    }

    if (bUseServerTower)
    {
        // 服务端驱动：楼层参数要等 auth_ok 之后由 TowerClimbService.GenerateFloor 下发。
        // 开发登录没能启动（开关关闭 / protobuf 未编译 / 网关不可达）时不空等，直接给占位层。
        const bool bSessionStarted = GameInstance ? GameInstance->StartDevGatewaySession() : false;
        if (!bSessionStarted)
        {
            EnsurePlaceholderFloor(TEXT("开发登录未启动（bDevMockLogin 关闭 / protobuf 未启用 / 网关不可达）"));
        }
        else
        {
            // 连上了但迟迟没有回包（服务端 8003 未起 / 卡在 auth）也要兜底
            GetWorldTimerManager().SetTimer(
                ServerFloorTimeoutHandle, this, &AEndlessTowerGameMode::OnServerFloorTimeout, 5.0f, false);
        }

        UE_LOG(LogTemp, Log, TEXT("[GameMode] 服务端爬塔模式：会话%s，等待 GenerateFloor 下发楼层参数"),
            bSessionStarted ? TEXT("已启动") : TEXT("未启动"));
    }
    else
    {
        BuildFloor(1);
    }
}

void AEndlessTowerGameMode::OnServerFloorTimeout()
{
    if (CurrentFloorActor)
    {
        return;
    }

    EnsurePlaceholderFloor(TEXT("等待服务端楼层参数超时（5s）"));
}

void AEndlessTowerGameMode::LogEffectiveConfig()
{
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    const bool bDevMockLogin = GameInstance ? GameInstance->IsDevMockLoginEnabled() : false;

    FString GatewayUrl = TEXT("<NetworkManager 不可用>");
    if (GameInstance && GameInstance->GetNetworkManager())
    {
        GatewayUrl = FString::Printf(TEXT("%s（来源：%s）"),
            *GameInstance->GetNetworkManager()->GetGatewayUrl(),
            *GameInstance->GetNetworkManager()->GetGatewayUrlSource());
    }

    UE_LOG(LogTemp, Log, TEXT("[Config] bDevMockLogin=%s bUseServerTower=%s bUseFixedFloorOrigin=%s FloorOrigin=(%.0f,%.0f,%.0f) GatewayUrl=%s"),
        bDevMockLogin ? TEXT("True") : TEXT("False"),
        bUseServerTower ? TEXT("True") : TEXT("False"),
        bUseFixedFloorOrigin ? TEXT("True") : TEXT("False"),
        FloorOrigin.X, FloorOrigin.Y, FloorOrigin.Z, *GatewayUrl);
}

void AEndlessTowerGameMode::EnsurePlaceholderFloor(const FString& Reason)
{
    // 已有服务端层不覆盖（那是玩家正在玩的层）；占位层已存在也不重复重建
    if (CurrentFloorActor && !bUsingPlaceholderFloor)
    {
        UE_LOG(LogTemp, Warning, TEXT("[Fallback] 服务端链路失败（%s），但当前层来自服务端，保持不动"), *Reason);
        return;
    }

    if (bUsingPlaceholderFloor && CurrentFloorActor)
    {
        UE_LOG(LogTemp, Log, TEXT("[Fallback] 已在本地占位层（%s）"), *Reason);
        return;
    }

    BuildPlaceholderFloor(Reason);
}

void AEndlessTowerGameMode::BuildPlaceholderFloor(const FString& Reason)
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

    // 默认 seed / 3 房间 / 3 假人：服务端参数缺失时也能正常操作
    FTowerFloorParams Placeholder;
    Placeholder.FloorNumber = 1;
    Placeholder.FloorType = 1;
    Placeholder.FloorSeed = TowerSeed;
    Placeholder.RoomCount = 3;
    Placeholder.MonsterBudget = 3;
    Placeholder.PcgVersion = 0;

    CurrentFloor = Placeholder.FloorNumber;

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    CurrentFloorActor = World->SpawnActor<ATowerFloorActor>(
        ATowerFloorActor::StaticClass(),
        FloorOrigin,
        FRotator::ZeroRotator,
        SpawnParams);

    if (CurrentFloorActor == nullptr)
    {
        UE_LOG(LogTemp, Error, TEXT("[Fallback] 本地占位层生成失败"));
        return;
    }

    CurrentFloorActor->BuildFloorFromParams(Placeholder);

    GetWorldTimerManager().ClearTimer(ServerFloorTimeoutHandle);

    SpawnSafePlayerStart(CurrentFloorActor->GetStartLocation(), FRotator::ZeroRotator);
    PlaceLocalPlayerAtStart();
    UpdateFloorHUD();

    bUsingPlaceholderFloor = true;

    UE_LOG(LogTemp, Warning, TEXT("[Fallback] 服务端不可用（%s），已铺本地占位层：seed=%d 房间=%d 假人=%d"),
        *Reason, Placeholder.FloorSeed, Placeholder.RoomCount, CurrentFloorActor->GetAliveDummyCount());

    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        if (UUIManager* UIManager = GameInstance->GetUIManager())
        {
            UIManager->ShowError(FString::Printf(TEXT("服务端不可用，已进入本地占位层（%s）"), *Reason), 6.0f);
        }
    }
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

    // 安全出生点：不依赖地图里的 PlayerStart，也不靠 Tick 补位
    SpawnSafePlayerStart(CurrentFloorActor->GetStartLocation(), FRotator::ZeroRotator);
    PlaceLocalPlayerAtStart();

    UpdateFloorHUD();

    UE_LOG(LogTemp, Log, TEXT("[GameMode] 进入第 %d 层（seed=%d，原点 %s）"), CurrentFloor, TowerSeed, *FloorOrigin.ToCompactString());
}

void AEndlessTowerGameMode::BuildFloorFromServer(const FTowerFloorParams& Params)
{
    UWorld* World = GetWorld();
    if (World == nullptr)
    {
        return;
    }

    if (bUsingPlaceholderFloor)
    {
        UE_LOG(LogTemp, Log, TEXT("[Fallback] 服务端参数已到达，用服务端第 %d 层替换本地占位层"), Params.FloorNumber);
        bUsingPlaceholderFloor = false;
    }

    GetWorldTimerManager().ClearTimer(ServerFloorTimeoutHandle);

    if (CurrentFloorActor)
    {
        CurrentFloorActor->Destroy();
        CurrentFloorActor = nullptr;
    }

    CurrentFloor = Params.FloorNumber;

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    CurrentFloorActor = World->SpawnActor<ATowerFloorActor>(
        ATowerFloorActor::StaticClass(),
        FloorOrigin,
        FRotator::ZeroRotator,
        SpawnParams);

    if (CurrentFloorActor == nullptr)
    {
        UE_LOG(LogTemp, Error, TEXT("[GameMode] 第 %d 层生成失败"), Params.FloorNumber);
        return;
    }

    CurrentFloorActor->BuildFloorFromParams(Params);

    SpawnSafePlayerStart(CurrentFloorActor->GetStartLocation(), FRotator::ZeroRotator);
    PlaceLocalPlayerAtStart();

    UpdateFloorHUD();

    // 回填布局摘要：服务端模式的 ReportFloorLayout 由 TowerManager 立即发出
    if (UTowerManager* Tower = GetTowerManager())
    {
        Tower->SetLayoutDigest(CurrentFloorActor->GetLayoutDigest(), CurrentFloorActor->GetMonsterIds());
    }

    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        if (UUIManager* UIManager = GameInstance->GetUIManager())
        {
            UIManager->ShowToast(FText::FromString(FString::Printf(
                TEXT("第 %d 层：房间 %d，怪物 %d，难度 %d (%+d%%)"),
                Params.FloorNumber, Params.RoomCount, CurrentFloorActor->GetMonsterIds().Num(),
                Params.Difficulty, Params.DifficultyDelta)), 2.5f);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[GameMode] 服务端第 %d 层已铺：seed=%d 房间=%d 怪物=%d digest=%s"),
        CurrentFloor, Params.FloorSeed, Params.RoomCount, CurrentFloorActor->GetMonsterIds().Num(),
        *CurrentFloorActor->GetLayoutDigest());
}

UTowerManager* AEndlessTowerGameMode::GetTowerManager()
{
    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        return GameInstance->GetTowerManager();
    }

    return nullptr;
}

void AEndlessTowerGameMode::HandlePortalEntered()
{
    // 占位层没有服务端凭据：本地推进下一层，玩家可以继续玩
    if (bUsingPlaceholderFloor)
    {
        UE_LOG(LogTemp, Log, TEXT("[Fallback] 占位层通关，本地推进下一层"));
        AdvanceFloor();
        return;
    }

    if (UTowerManager* Tower = GetTowerManager())
    {
        if (Tower->IsServerDriven())
        {
            // 服务端模式：BeginCombat → SubmitCombatResult → CompleteFloor，成功后由回调铺下一层
            Tower->EnterPortalServer();
            return;
        }
    }

    AdvanceFloor();
}

void AEndlessTowerGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(ServerFloorTimeoutHandle);

    // 退出前把当前层进度写回服务端（本地模式不联网）
    if (UTowerManager* Tower = GetTowerManager())
    {
        if (Tower->IsServerDriven())
        {
            Tower->SaveServerProgress(CurrentFloor);
        }
    }

    Super::EndPlay(EndPlayReason);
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

    // 掉出楼层时拉回本层起点，避免无限坠落（出生由 ChoosePlayerStart/PostLogin 负责）
    if (Pawn->GetActorLocation().Z < FloorOrigin.Z - 1200.0f)
    {
        Pawn->SetActorLocation(CurrentFloorActor->GetStartLocation(), false, nullptr, ETeleportType::TeleportPhysics);
        UE_LOG(LogTemp, Warning, TEXT("[GameMode] 玩家掉出楼层，已拉回本层起点"));
    }
}

void AEndlessTowerGameMode::ResolveFloorOrigin()
{
    if (bUseFixedFloorOrigin)
    {
        FloorOrigin = FixedFloorOrigin;
        UE_LOG(LogTemp, Log, TEXT("[Spawn] 使用配置的固定塔层原点 (%.0f, %.0f, %.0f)，忽略地图 PlayerStart"),
            FloorOrigin.X, FloorOrigin.Y, FloorOrigin.Z);
        return;
    }

    FloorOrigin = FVector::ZeroVector;

    UWorld* World = GetWorld();
    APlayerController* PlayerController = World ? World->GetFirstPlayerController() : nullptr;
    if (PlayerController)
    {
        if (AActor* StartSpot = FindPlayerStart(PlayerController))
        {
            FloorOrigin = StartSpot->GetActorLocation();
            UE_LOG(LogTemp, Log, TEXT("[Spawn] 塔层原点取地图 PlayerStart: (%.0f, %.0f, %.0f)"),
                FloorOrigin.X, FloorOrigin.Y, FloorOrigin.Z);
            return;
        }
    }

    UE_LOG(LogTemp, Warning, TEXT("[Spawn] 地图没有 PlayerStart，塔层原点回退到 (0,0,0)；"
        "若地图自带墙体压住出生点，请在 DefaultGame.ini 设 bUseFixedFloorOrigin=True 与 FixedFloorOrigin"));
}

void AEndlessTowerGameMode::SpawnSafePlayerStart(const FVector& Location, const FRotator& Rotation)
{
    UWorld* World = GetWorld();
    if (World == nullptr)
    {
        return;
    }

    if (SafePlayerStart)
    {
        SafePlayerStart->Destroy();
        SafePlayerStart = nullptr;
    }

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    SafePlayerStart = World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), Location, Rotation, SpawnParams);

    UE_LOG(LogTemp, Log, TEXT("[Spawn] 安全出生点已就绪: %s"), SafePlayerStart ? TEXT("成功") : TEXT("失败"));
}

void AEndlessTowerGameMode::PlaceLocalPlayerAtStart()
{
    UWorld* World = GetWorld();
    if (World == nullptr || CurrentFloorActor == nullptr)
    {
        return;
    }

    APlayerController* PlayerController = World->GetFirstPlayerController();
    if (PlayerController == nullptr)
    {
        return;
    }

    APawn* Pawn = PlayerController->GetPawn();
    if (Pawn == nullptr)
    {
        // 还没有 Pawn：交给默认生成流程，ChoosePlayerStart 会返回上面那个安全点
        UE_LOG(LogTemp, Log, TEXT("[Spawn] Pawn 尚未生成，已备好安全 PlayerStart，等待生成"));
        return;
    }

    Pawn->SetActorLocation(CurrentFloorActor->GetStartLocation(), false, nullptr, ETeleportType::TeleportPhysics);
    PlayerController->SetControlRotation(FRotator::ZeroRotator);
    LogSpawnDiagnostics(Pawn);
}

void AEndlessTowerGameMode::LogSpawnDiagnostics(APawn* Pawn) const
{
    if (Pawn == nullptr)
    {
        UE_LOG(LogTemp, Warning, TEXT("[Spawn] 诊断：Pawn 为空"));
        return;
    }

    const FVector Location = Pawn->GetActorLocation();
    const float WallDistance = CurrentFloorActor ? CurrentFloorActor->GetDistanceToNearestWall(Location) : -1.0f;

    UE_LOG(LogTemp, Log, TEXT("[Spawn] 出生坐标=(%.0f, %.0f, %.0f)，距最近墙=%.0fcm，层=%d"),
        Location.X, Location.Y, Location.Z, WallDistance, CurrentFloor);

    // 出生点是否被其它碰撞体（地图自带墙体等）压住
    if (UWorld* World = GetWorld())
    {
        FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SpawnBlockingCheck), false, Pawn);
        const bool bBlocked = World->OverlapBlockingTestByChannel(
            Location,
            FQuat::Identity,
            ECC_Pawn,
            FCollisionShape::MakeCapsule(42.0f, 96.0f),
            QueryParams);

        if (bBlocked)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Spawn] 警告：出生点与其它碰撞体重叠（可能是地图自带墙体）。"
                "可在 DefaultGame.ini 设置 bUseFixedFloorOrigin=True 与 FixedFloorOrigin=(X=..,Y=..,Z=..) 把整层挪到空地"));
        }
    }
}

AActor* AEndlessTowerGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
    if (SafePlayerStart != nullptr)
    {
        return SafePlayerStart;
    }

    return Super::ChoosePlayerStart_Implementation(Player);
}

void AEndlessTowerGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);

    if (NewPlayer == nullptr || CurrentFloorActor == nullptr)
    {
        return;
    }

    APawn* Pawn = NewPlayer->GetPawn();
    if (Pawn == nullptr)
    {
        // Super::PostLogin 没能生成 Pawn 时，按安全点强制重启一次
        const FTransform StartTransform(FRotator::ZeroRotator, CurrentFloorActor->GetStartLocation());
        RestartPlayerAtTransform(NewPlayer, StartTransform);
        Pawn = NewPlayer->GetPawn();
    }
    else
    {
        Pawn->SetActorLocation(CurrentFloorActor->GetStartLocation(), false, nullptr, ETeleportType::TeleportPhysics);
    }

    UE_LOG(LogTemp, Log, TEXT("[Spawn] PostLogin 完成落地"));
    LogSpawnDiagnostics(Pawn);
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