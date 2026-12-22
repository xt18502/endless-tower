#pragma once

#include "IReportRepository.h"

#include <mutex>
#include <string>
#include <unordered_map>

// 内存实现：进程内工单表，用于单元测试与无 MySQL 的降级运行
class InMemoryReportRepository final : public IReportRepository
{
public:
    const char* Name() const override { return "InMemory"; }

    SubmitReportResult SubmitReport(const SubmitReportInput& request) override;
    std::optional<ReportRecord> GetReport(const std::string& ticket_id) override;
    AppealResult SubmitAppeal(const AppealInput& request) override;
    void SetStatus(const std::string& ticket_id, uint32_t status) override;

private:
    std::optional<ReportRecord> FindDedupLocked(const SubmitReportInput& request) const;

    std::mutex mutex_;
    std::unordered_map<std::string, ReportRecord> tickets_;
    std::unordered_map<std::string, std::string> idempotency_;  // key -> ticket_id
    uint64_t sequence_ = 0;
};
