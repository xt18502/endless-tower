#pragma once

#include "character_growth.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

class CharacterGrowthServiceImpl final : public ::CharacterGrowthService::CharacterGrowthService::Service
{
public:
    CharacterGrowthServiceImpl();
    ~CharacterGrowthServiceImpl() override;

    grpc::Status GetPlayerInfo(
        grpc::ServerContext* context,
        const ::CharacterGrowthService::GetPlayerInfoRequest* request,
        ::CharacterGrowthService::GetPlayerInfoResponse* response) override;

    grpc::Status LevelUp(
        grpc::ServerContext* context,
        const ::CharacterGrowthService::LevelUpRequest* request,
        ::CharacterGrowthService::LevelUpResponse* response) override;

    grpc::Status AllocateAttribute(
        grpc::ServerContext* context,
        const ::CharacterGrowthService::AllocateAttributeRequest* request,
        ::CharacterGrowthService::AllocateAttributeResponse* response) override;

    grpc::Status ResetAttribute(
        grpc::ServerContext* context,
        const ::CharacterGrowthService::ResetAttributeRequest* request,
        ::CharacterGrowthService::ResetAttributeResponse* response) override;

    grpc::Status GetSeasonInfo(
        grpc::ServerContext* context,
        const ::CharacterGrowthService::GetSeasonInfoRequest* request,
        ::CharacterGrowthService::GetSeasonInfoResponse* response) override;

    // 赛季重置编排第 4 步：清零赛季巅峰等级，返回等级保值加成（巅峰等级/10，上限 50%）
    grpc::Status ResetSeasonData(
        grpc::ServerContext* context,
        const ::CharacterGrowthService::ResetSeasonDataRequest* request,
        ::CharacterGrowthService::ResetSeasonDataResponse* response) override;

private:
    bool ValidateRequest(uint64_t steam_id);
    bool SavePlayerData(uint64_t steam_id, const std::string& data);

    std::string GetDatabaseKey(uint64_t steam_id);
    std::string GetCacheKey(uint64_t steam_id);
};
