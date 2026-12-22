#pragma once

#include "anti_cheat.grpc.pb.h"

#include "IReportRepository.h"

#include <memory>

class AntiCheatServiceImpl final : public ::AntiCheatService::AntiCheatService::Service
{
public:
    explicit AntiCheatServiceImpl(std::shared_ptr<IReportRepository> report_repository);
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

    grpc::Status SubmitReport(
        grpc::ServerContext* context,
        const ::AntiCheatService::SubmitReportRequest* request,
        ::AntiCheatService::SubmitReportResponse* response) override;

    grpc::Status GetReportStatus(
        grpc::ServerContext* context,
        const ::AntiCheatService::GetReportStatusRequest* request,
        ::AntiCheatService::GetReportStatusResponse* response) override;

    grpc::Status SubmitAppeal(
        grpc::ServerContext* context,
        const ::AntiCheatService::SubmitAppealRequest* request,
        ::AntiCheatService::SubmitAppealResponse* response) override;

private:
    std::shared_ptr<IReportRepository> report_repository_;
};
