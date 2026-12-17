#pragma once

#include <grpc++/grpc++.h>
#include <memory>
#include <string>

class CharacterGrowthServiceImpl final : public ::CharacterGrowthService::Service
{
public:
    CharacterGrowthServiceImpl();
    ~CharacterGrowthServiceImpl() override;

    grpc::Status GetPlayerInfo(
        grpc::ServerContext* context,
        const ::GetPlayerInfoRequest* request,
        ::GetPlayerInfoResponse* response) override;

    grpc::Status LevelUp(
        grpc::ServerContext* context,
        const ::LevelUpRequest* request,
        ::LevelUpResponse* response) override;

    grpc::Status AllocateAttribute(
        grpc::ServerContext* context,
        const ::AllocateAttributeRequest* request,
        ::AllocateAttributeResponse* response) override;

    grpc::Status ResetAttribute(
        grpc::ServerContext* context,
        const ::ResetAttributeRequest* request,
        ::ResetAttributeResponse* response) override;

    grpc::Status GetSeasonInfo(
        grpc::ServerContext* context,
        const ::GetSeasonInfoRequest* request,
        ::GetSeasonInfoResponse* response) override;

private:
    bool ValidateRequest(uint64_t steam_id);
    bool SavePlayerData(uint64_t steam_id, const std::string& data);

    std::string GetDatabaseKey(uint64_t steam_id);
    std::string GetCacheKey(uint64_t steam_id);
};