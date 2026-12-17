#pragma once

#include <grpc++/grpc++.h>
#include <memory>
#include <string>

class AntiCheatServiceImpl final : public ::AntiCheatService::Service
{
public:
    AntiCheatServiceImpl();
    ~AntiCheatServiceImpl() override;

    grpc::Status ReportPlayerAction(
        grpc::ServerContext* context,
        const ::ReportPlayerActionRequest* request,
        ::ReportPlayerActionResponse* response) override;

    grpc::Status CheckPlayerStatus(
        grpc::ServerContext* context,
        const ::CheckPlayerStatusRequest* request,
        ::CheckPlayerStatusResponse* response) override;

    grpc::Status ReportCheater(
        grpc::ServerContext* context,
        const ::ReportCheaterRequest* request,
        ::ReportCheaterResponse* response) override;

    grpc::Status GetViolationRecords(
        grpc::ServerContext* context,
        const ::GetViolationRecordsRequest* request,
        ::GetViolationRecordsResponse* response) override;
};