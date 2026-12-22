#pragma once

#include "character_growth.grpc.pb.h"

#include "IBreakthroughRepository.h"
#include "../../Common/include/IItemConsumer.h"

#include <memory>
#include <string>

class CharacterGrowthServiceImpl final : public ::CharacterGrowthService::CharacterGrowthService::Service
{
public:
    CharacterGrowthServiceImpl();
    CharacterGrowthServiceImpl(std::shared_ptr<IBreakthroughRepository> breakthrough_repository,
                               std::shared_ptr<IItemConsumer> item_consumer);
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

    grpc::Status Breakthrough(
        grpc::ServerContext* context,
        const ::CharacterGrowthService::BreakthroughRequest* request,
        ::CharacterGrowthService::BreakthroughResponse* response) override;

private:
    bool ValidateRequest(uint64_t steam_id);
    bool SavePlayerData(uint64_t steam_id, const std::string& data);

    std::string GetDatabaseKey(uint64_t steam_id);
    std::string GetCacheKey(uint64_t steam_id);

private:
    std::shared_ptr<IBreakthroughRepository> breakthrough_repository_;
    std::shared_ptr<IItemConsumer> item_consumer_;
};