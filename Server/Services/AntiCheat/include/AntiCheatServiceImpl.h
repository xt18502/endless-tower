#pragma once

#include "anti_cheat.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

class AntiCheatServiceImpl final : public ::AntiCheatService::AntiCheatService::Service
{
public:
    AntiCheatServiceImpl();
    ~AntiCheatServiceImpl() override;

    grpc::Status ReportPlayerAction(
        grpc::ServerContext* context,
        const ::AntiCheatService::ReportPlayerActionRequest* request,
        ::AntiCheatService::ReportPlayerActionResponse* response) override;

    grpc::Status CheckPlayerStatus(
        grpc::ServerContext* context,
        const ::AntiCheatService::CheckPlayerStatusRequest* request,
        ::AntiCheatService::CheckPlayerStatusResponse* response) override;

    grpc::Status ReportCheater(
        grpc::ServerContext* context,
        const ::AntiCheatService::ReportCheaterRequest* request,
        ::AntiCheatService::ReportCheaterResponse* response) override;

    grpc::Status GetViolationRecords(
        grpc::ServerContext* context,
        const ::AntiCheatService::GetViolationRecordsRequest* request,
        ::AntiCheatService::GetViolationRecordsResponse* response) override;
};
