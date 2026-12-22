#include <gtest/gtest.h>

#include "AntiCheatServiceImpl.h"
#include "InMemoryReportRepository.h"
#include "../../../Common/include/ErrorCode.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr uint64_t kReporter = 76561198000003001ULL;
constexpr uint64_t kSuspect = 76561198000003002ULL;
constexpr const char* kRunId = "run-anti-cheat-1";

class AntiCheatReportTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        repository_ = std::make_shared<InMemoryReportRepository>();
        service_ = std::make_unique<AntiCheatServiceImpl>(repository_);
    }

    ::AntiCheatService::SubmitReportResponse Submit(
        const std::string& idempotency_key, uint32_t violation_type = VIOLATION_IDLE_GRIEF,
        uint32_t evidence_type = EVIDENCE_BATTLE_LOG, const std::string& run_id = kRunId)
    {
        ::AntiCheatService::SubmitReportRequest request;
        request.set_reporter_id(kReporter);
        request.set_suspect_id(kSuspect);
        request.set_violation_type(violation_type);
        request.set_reason("probe");
        request.set_run_id(run_id);
        request.set_idempotency_key(idempotency_key);
        auto* evidence = request.add_evidence();
        evidence->set_evidence_id("ev-1");
        evidence->set_evidence_type(evidence_type);
        evidence->set_storage_uri("ds://event-stream/1");
        evidence->set_sha256(std::string(64, 'a'));
        evidence->set_captured_at(1700000000);

        ::AntiCheatService::SubmitReportResponse response;
        grpc::ServerContext context;
        service_->SubmitReport(&context, &request, &response);
        return response;
    }

    std::shared_ptr<InMemoryReportRepository> repository_;
    std::unique_ptr<AntiCheatServiceImpl> service_;
};

TEST_F(AntiCheatReportTest, SubmitReportCreatesPendingTicketWith72hDeadline)
{
    const auto response = Submit("idem-1");
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.ticket().status(), REPORT_STATUS_PENDING);
    EXPECT_EQ(response.ticket().reporter_id(), kReporter);
    EXPECT_EQ(response.ticket().suspect_id(), kSuspect);
    EXPECT_EQ(response.ticket().evidence_size(), 1);

    const auto stored = repository_->GetReport(response.ticket().ticket_id());
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->respond_deadline - stored->created_at, REPORT_RESPOND_WINDOW_SECONDS);
}

TEST_F(AntiCheatReportTest, SubmitReportSameRunIsIdempotent)
{
    const auto first = Submit("idem-2");
    ASSERT_EQ(first.error_code(), ErrorCode::SUCCESS);
    // 换一个幂等键，但同局同人 → 复用原工单
    const auto second = Submit("idem-3");
    ASSERT_EQ(second.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(second.ticket().ticket_id(), first.ticket().ticket_id());
}

TEST_F(AntiCheatReportTest, ReportsWithoutRunAreNotDeduplicated)
{
    // 空 run_id 视为非对局举报，不参与同局去重：两张不同工单
    const auto first = Submit("idem-norun-1", VIOLATION_IDLE_GRIEF, EVIDENCE_BATTLE_LOG, "");
    const auto second = Submit("idem-norun-2", VIOLATION_IDLE_GRIEF, EVIDENCE_BATTLE_LOG, "");
    ASSERT_EQ(first.error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(second.error_code(), ErrorCode::SUCCESS);
    EXPECT_FALSE(first.ticket().ticket_id().empty());
    EXPECT_NE(first.ticket().ticket_id(), second.ticket().ticket_id());

    // 有 run_id 的仍然收敛为一张
    const auto run_first = Submit("idem-run-1", VIOLATION_IDLE_GRIEF, EVIDENCE_BATTLE_LOG, "run-dedup");
    const auto run_second = Submit("idem-run-2", VIOLATION_IDLE_GRIEF, EVIDENCE_BATTLE_LOG, "run-dedup");
    ASSERT_EQ(run_first.error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(run_second.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(first.ticket().run_id(), "");
    EXPECT_EQ(run_first.ticket().ticket_id(), run_second.ticket().ticket_id());
}

TEST_F(AntiCheatReportTest, ConcurrentDuplicateSubmissionsConvergeToOneTicket)
{
    constexpr int kThreads = 8;
    std::vector<std::string> ticket_ids(kThreads);
    std::vector<int32_t> error_codes(kThreads, ErrorCode::FAILED);
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i)
    {
        threads.emplace_back([this, i, &ticket_ids, &error_codes]() {
            const auto response = Submit("idem-concurrent-" + std::to_string(i));
            error_codes[i] = response.error_code();
            ticket_ids[i] = response.ticket().ticket_id();
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }

    ASSERT_FALSE(ticket_ids[0].empty());
    for (int i = 0; i < kThreads; ++i)
    {
        EXPECT_EQ(error_codes[i], ErrorCode::SUCCESS) << "thread " << i;
        EXPECT_EQ(ticket_ids[i], ticket_ids[0]) << "thread " << i;
    }
}

TEST_F(AntiCheatReportTest, SubmitReportRejectsPlayerVideoEvidence)
{
    const auto response = Submit("idem-4", VIOLATION_CHEAT, EVIDENCE_PLAYER_VIDEO);
    EXPECT_EQ(response.error_code(), ErrorCode::REPORT_EVIDENCE_INVALID);
}

TEST_F(AntiCheatReportTest, GetReportStatusOnlyForReporter)
{
    const auto submitted = Submit("idem-5");
    ASSERT_EQ(submitted.error_code(), ErrorCode::SUCCESS);

    ::AntiCheatService::GetReportStatusRequest request;
    request.set_reporter_id(kReporter);
    request.set_ticket_id(submitted.ticket().ticket_id());
    ::AntiCheatService::GetReportStatusResponse response;
    grpc::ServerContext context;
    service_->GetReportStatus(&context, &request, &response);
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);

    request.set_reporter_id(kSuspect);
    ::AntiCheatService::GetReportStatusResponse denied;
    service_->GetReportStatus(&context, &request, &denied);
    EXPECT_EQ(denied.error_code(), ErrorCode::INSUFFICIENT_PERMISSIONS);

    request.set_reporter_id(kReporter);
    request.set_ticket_id("rp-not-exist");
    ::AntiCheatService::GetReportStatusResponse missing;
    service_->GetReportStatus(&context, &request, &missing);
    EXPECT_EQ(missing.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
}

TEST_F(AntiCheatReportTest, SubmitAppealRequiresConfirmedTicket)
{
    const auto submitted = Submit("idem-6");
    ASSERT_EQ(submitted.error_code(), ErrorCode::SUCCESS);

    ::AntiCheatService::SubmitAppealRequest request;
    request.set_steam_id(kSuspect);
    request.set_ticket_id(submitted.ticket().ticket_id());
    request.set_reason("unfair");
    request.set_idempotency_key("appeal-1");

    ::AntiCheatService::SubmitAppealResponse pending;
    grpc::ServerContext context;
    service_->SubmitAppeal(&context, &request, &pending);
    EXPECT_EQ(pending.error_code(), ErrorCode::INVALID_REQUEST);

    repository_->SetStatus(submitted.ticket().ticket_id(), REPORT_STATUS_CONFIRMED);
    ::AntiCheatService::SubmitAppealResponse accepted;
    service_->SubmitAppeal(&context, &request, &accepted);
    EXPECT_EQ(accepted.error_code(), ErrorCode::SUCCESS);
    EXPECT_FALSE(accepted.appeal_id().empty());

    ::AntiCheatService::SubmitAppealResponse duplicate;
    service_->SubmitAppeal(&context, &request, &duplicate);
    EXPECT_EQ(duplicate.error_code(), ErrorCode::APPEAL_ALREADY_SUBMITTED);
}

TEST_F(AntiCheatReportTest, ConfirmedIdleGriefAppliesMatchmakingCooldownOnly)
{
    const auto idle = Submit("idem-7", VIOLATION_IDLE_GRIEF, EVIDENCE_DS_EVENT_STREAM, "run-a");
    ASSERT_EQ(idle.error_code(), ErrorCode::SUCCESS);
    repository_->SetStatus(idle.ticket().ticket_id(), REPORT_STATUS_CONFIRMED);
    const auto idle_ticket = repository_->GetReport(idle.ticket().ticket_id());
    ASSERT_TRUE(idle_ticket.has_value());
    EXPECT_EQ(idle_ticket->punishment_type, PUNISHMENT_MATCHMAKING_COOLDOWN);
    EXPECT_GT(idle_ticket->punishment_until, idle_ticket->updated_at);

    const auto cheat = Submit("idem-8", VIOLATION_CHEAT, EVIDENCE_BATTLE_LOG, "run-b");
    ASSERT_EQ(cheat.error_code(), ErrorCode::SUCCESS);
    repository_->SetStatus(cheat.ticket().ticket_id(), REPORT_STATUS_CONFIRMED);
    const auto cheat_ticket = repository_->GetReport(cheat.ticket().ticket_id());
    ASSERT_TRUE(cheat_ticket.has_value());
    // 作弊转人工/Steam，不做自动处罚
    EXPECT_EQ(cheat_ticket->punishment_type, PUNISHMENT_NONE);
}
}
