#pragma once

#include "IReportRepository.h"

// MySQL 实现：表见 DataLayer/MySQL/migrations/002_v2_contract_increment.sql（工单/证据）
// 与 006_report_appeal.sql（反馈时限、处罚、申诉字段）。
class MySqlReportRepository final : public IReportRepository
{
public:
    const char* Name() const override { return "MySQL"; }

    SubmitReportResult SubmitReport(const SubmitReportInput& request) override;
    std::optional<ReportRecord> GetReport(const std::string& ticket_id) override;
    AppealResult SubmitAppeal(const AppealInput& request) override;
    void SetStatus(const std::string& ticket_id, uint32_t status) override;
};
