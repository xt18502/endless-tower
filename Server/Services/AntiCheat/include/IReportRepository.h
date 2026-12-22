#pragma once

#include "ReportTypes.h"

#include <optional>
#include <string>

// 举报持久化抽象：内存实现用于测试/无 MySQL 降级，MySQL 实现见 MySqlReportRepository。
class IReportRepository
{
public:
    virtual ~IReportRepository() = default;

    virtual const char* Name() const = 0;

    // 提交举报：idempotency_key 与 (reporter, run_id, suspect) 双重幂等
    virtual SubmitReportResult SubmitReport(const SubmitReportInput& request) = 0;
    virtual std::optional<ReportRecord> GetReport(const std::string& ticket_id) = 0;
    virtual AppealResult SubmitAppeal(const AppealInput& request) = 0;

    // 运营/测试：推进工单状态（审核系统接入前用于构造已确认工单）
    virtual void SetStatus(const std::string& ticket_id, uint32_t status) = 0;
};
