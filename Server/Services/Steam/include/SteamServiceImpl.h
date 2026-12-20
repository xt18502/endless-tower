#pragma once

#include "steam.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

class SteamServiceImpl final : public ::SteamService::SteamService::Service
{
public:
    SteamServiceImpl();
    ~SteamServiceImpl() override;

    grpc::Status ValidateSession(
        grpc::ServerContext* context,
        const ::SteamService::ValidateSessionRequest* request,
        ::SteamService::ValidateSessionResponse* response) override;

    grpc::Status UnlockAchievement(
        grpc::ServerContext* context,
        const ::SteamService::UnlockAchievementRequest* request,
        ::SteamService::UnlockAchievementResponse* response) override;

    grpc::Status UpdateLeaderboard(
        grpc::ServerContext* context,
        const ::SteamService::UpdateLeaderboardRequest* request,
        ::SteamService::UpdateLeaderboardResponse* response) override;

    grpc::Status SyncCloudSave(
        grpc::ServerContext* context,
        const ::SteamService::SyncCloudSaveRequest* request,
        ::SteamService::SyncCloudSaveResponse* response) override;
};
