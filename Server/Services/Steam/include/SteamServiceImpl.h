#pragma once

#include <grpc++/grpc++.h>
#include <memory>
#include <string>

class SteamServiceImpl final : public ::SteamService::Service
{
public:
    SteamServiceImpl();
    ~SteamServiceImpl() override;

    grpc::Status ValidateSession(
        grpc::ServerContext* context,
        const ::ValidateSessionRequest* request,
        ::ValidateSessionResponse* response) override;

    grpc::Status UnlockAchievement(
        grpc::ServerContext* context,
        const ::UnlockAchievementRequest* request,
        ::UnlockAchievementResponse* response) override;

    grpc::Status UpdateLeaderboard(
        grpc::ServerContext* context,
        const ::UpdateLeaderboardRequest* request,
        ::UpdateLeaderboardResponse* response) override;

    grpc::Status SyncCloudSave(
        grpc::ServerContext* context,
        const ::SyncCloudSaveRequest* request,
        ::SyncCloudSaveResponse* response) override;
};