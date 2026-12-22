#pragma once

#include "anti_cheat.grpc.pb.h"

#include "AdminAuthGuard.h"
#include "AdminTypes.h"
#include "IAdminRepository.h"
#include "IReportRepository.h"

#include <memory>

// 8008 管理面：与 AntiCheatService 同进程同端口。
// 只允许运营后台调用（x-admin-token + IP 白名单），客户端与内部服务一律拒绝。
class AntiCheatAdminServiceImpl final : public ::AntiCheatService::AntiCheatAdminService::Service
{
public:
    AntiCheatAdminServiceImpl(std::shared_ptr<IReportRepository> report_repository,
                              std::shared_ptr<IAdminRepository> admin_repository,
                              AdminAuthGuard guard, AdminLimits limits);

    grpc::Status UpdateReportTicketStatus(
        grpc::ServerContext* context,
        const ::AntiCheatService::UpdateReportTicketStatusRequest* request,
        ::AntiCheatService::UpdateReportTicketStatusResponse* response) override;

    grpc::Status ApplyPunishment(grpc::ServerContext* context,
                                 const ::AntiCheatService::ApplyPunishmentRequest* request,
                                 ::AntiCheatService::ApplyPunishmentResponse* response) override;

private:
    // 0=未命中，1=重放（blob 已填充），其余为错误码
    int32_t CheckIdempotency(const std::string& account, const std::string& key,
                             const std::string& request_hash, std::string* response_blob);

    std::shared_ptr<IReportRepository> report_repository_;
    std::shared_ptr<IAdminRepository> admin_repository_;
    AdminAuthGuard guard_;
    AdminLimits limits_;
};
