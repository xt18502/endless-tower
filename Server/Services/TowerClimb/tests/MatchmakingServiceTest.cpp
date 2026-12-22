#include <gtest/gtest.h>

#include "InMemoryMatchmakingRepository.h"
#include "MatchmakingServiceImpl.h"
#include "TowerClimbServiceImpl.h"
#include "../../../Common/include/ErrorCode.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

namespace
{
constexpr uint64_t kSteamA = 76561198000001001ULL;
constexpr uint64_t kSteamB = 76561198000001002ULL;
constexpr uint64_t kSteamC = 76561198000001003ULL;
constexpr uint64_t kSteamD = 76561198000001004ULL;
constexpr const char* kTower = "tower_main";

class MatchmakingServiceTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        repository_ = std::make_shared<InMemoryMatchmakingRepository>();
        tower_service_ = std::make_unique<TowerClimbServiceImpl>(repository_);
        match_service_ = std::make_unique<MatchmakingServiceImpl>(repository_);

        grpc::ServerBuilder builder;
        builder.RegisterService(tower_service_.get());
        builder.RegisterService(match_service_.get());
        int port = 0;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        server_ = builder.BuildAndStart();
        ASSERT_NE(server_, nullptr);
        ASSERT_NE(port, 0);

        const auto channel = grpc::CreateChannel("127.0.0.1:" + std::to_string(port),
                                                 grpc::InsecureChannelCredentials());
        match_stub_ = ::TowerClimbService::MatchmakingService::NewStub(channel);
        tower_stub_ = ::TowerClimbService::TowerClimbService::NewStub(channel);
    }

    void TearDown() override
    {
        if (server_)
        {
            server_->Shutdown();
            server_.reset();
        }
    }

    void SeedPlayer(uint64_t steam_id, uint32_t max_floor = 100)
    {
        repository_->SeedGate(steam_id, kTower, true);
        repository_->SeedMaxFloor(steam_id, max_floor);
    }

    ::TowerClimbService::CreateMatchTicketResponse CreateTicket(
        uint64_t steam_id, uint32_t party_size, uint32_t mode = 0, uint32_t start_floor = 10,
        const std::string& party_id = "")
    {
        ::TowerClimbService::CreateMatchTicketRequest request;
        request.set_steam_id(steam_id);
        request.set_tower_id(kTower);
        request.set_tower_floor(start_floor);
        request.set_start_floor(start_floor);
        request.set_mode(mode);
        request.set_party_size(party_size);
        request.set_party_id(party_id);
        ::TowerClimbService::CreateMatchTicketResponse response;
        grpc::ClientContext context;
        match_stub_->CreateMatchTicket(&context, request, &response);
        return response;
    }

    std::shared_ptr<InMemoryMatchmakingRepository> repository_;
    std::unique_ptr<TowerClimbServiceImpl> tower_service_;
    std::unique_ptr<MatchmakingServiceImpl> match_service_;
    std::unique_ptr<grpc::Server> server_;
    std::unique_ptr<::TowerClimbService::MatchmakingService::Stub> match_stub_;
    std::unique_ptr<::TowerClimbService::TowerClimbService::Stub> tower_stub_;
};
}

TEST_F(MatchmakingServiceTest, SinglePlayerTicketMatchesImmediately)
{
    SeedPlayer(kSteamA);
    const auto response = CreateTicket(kSteamA, 1);

    EXPECT_EQ(response.error_code(), 0);
    EXPECT_EQ(response.ticket().status(), MATCH_TICKET_MATCHED);
}

TEST_F(MatchmakingServiceTest, FourPlayersFormMatchWhenFull)
{
    SeedPlayer(kSteamA);
    SeedPlayer(kSteamB);
    SeedPlayer(kSteamC);
    SeedPlayer(kSteamD);

    EXPECT_EQ(CreateTicket(kSteamA, 4).ticket().status(), MATCH_TICKET_QUEUED);
    EXPECT_EQ(CreateTicket(kSteamB, 4).ticket().status(), MATCH_TICKET_QUEUED);
    EXPECT_EQ(CreateTicket(kSteamC, 4).ticket().status(), MATCH_TICKET_QUEUED);
    const auto matched = CreateTicket(kSteamD, 4);

    EXPECT_EQ(matched.error_code(), 0);
    ASSERT_EQ(matched.ticket().status(), MATCH_TICKET_MATCHED);

    ::TowerClimbService::GetMatchStatusRequest matched_status;
    matched_status.set_steam_id(kSteamD);
    matched_status.set_ticket_id(matched.ticket().ticket_id());
    ::TowerClimbService::GetMatchStatusResponse matched_response;
    grpc::ClientContext matched_context;
    match_stub_->GetMatchStatus(&matched_context, matched_status, &matched_response);
    ASSERT_EQ(matched_response.error_code(), 0);
    EXPECT_EQ(matched_response.match().steam_ids_size(), 4);

    ::TowerClimbService::CreateMatchTicketRequest again;
    again.set_steam_id(kSteamA);
    again.set_tower_id(kTower);
    again.set_start_floor(10);
    again.set_party_size(4);
    ::TowerClimbService::CreateMatchTicketResponse reused;
    grpc::ClientContext reused_context;
    match_stub_->CreateMatchTicket(&reused_context, again, &reused);
    // A 已匹配，不再排队，重新发起会新建票据（未满员）
    EXPECT_EQ(reused.error_code(), 0);
}

TEST_F(MatchmakingServiceTest, CreateTicketRejectsClosedGate)
{
    repository_->SeedMaxFloor(kSteamA, 100);
    const auto response = CreateTicket(kSteamA, 1);
    EXPECT_EQ(response.error_code(), ErrorCode::MATCH_GATE_NOT_OPEN);
}

TEST_F(MatchmakingServiceTest, CreateTicketRejectsFloorAboveUpperBound)
{
    SeedPlayer(kSteamA, 5);
    const auto response = CreateTicket(kSteamA, 1, 0, 10);
    EXPECT_EQ(response.error_code(), ErrorCode::MATCH_FLOOR_EXCEEDED);
}

TEST_F(MatchmakingServiceTest, CreateTicketRejectsClosedSeason)
{
    SeedPlayer(kSteamA);
    repository_->SeedSeasonOpen(kTower, false);
    const auto response = CreateTicket(kSteamA, 1, MATCH_MODE_SEASON);
    EXPECT_EQ(response.error_code(), ErrorCode::MATCH_SEASON_NOT_OPEN);
}

TEST_F(MatchmakingServiceTest, InfiniteTowerRequiresFriendParty)
{
    SeedPlayer(kSteamA);
    const auto solo = CreateTicket(kSteamA, 1, MATCH_MODE_INFINITE);
    EXPECT_EQ(solo.error_code(), ErrorCode::MATCH_FRIENDS_ONLY);

    const auto with_party = CreateTicket(kSteamA, 2, MATCH_MODE_INFINITE, 10, "party-1");
    EXPECT_EQ(with_party.error_code(), 0);
}

TEST_F(MatchmakingServiceTest, BlockedPlayersAreNotMatchedTogether)
{
    SeedPlayer(kSteamA);
    SeedPlayer(kSteamB);
    repository_->Block(kSteamA, kSteamB, "probe");

    const auto ticket_a = CreateTicket(kSteamA, 2);
    const auto ticket_b = CreateTicket(kSteamB, 2);

    EXPECT_EQ(ticket_a.error_code(), 0);
    EXPECT_EQ(ticket_b.error_code(), 0);
    EXPECT_EQ(ticket_a.ticket().status(), MATCH_TICKET_QUEUED);
    EXPECT_EQ(ticket_b.ticket().status(), MATCH_TICKET_QUEUED);
}

TEST_F(MatchmakingServiceTest, CancelEnforcesCooldown)
{
    SeedPlayer(kSteamA);
    const auto created = CreateTicket(kSteamA, 2);
    ASSERT_EQ(created.error_code(), 0);

    ::TowerClimbService::CancelMatchTicketRequest cancel;
    cancel.set_steam_id(kSteamA);
    cancel.set_ticket_id(created.ticket().ticket_id());
    ::TowerClimbService::CancelMatchTicketResponse cancel_response;
    grpc::ClientContext cancel_context;
    match_stub_->CancelMatchTicket(&cancel_context, cancel, &cancel_response);
    EXPECT_EQ(cancel_response.error_code(), 0);

    const auto retry = CreateTicket(kSteamA, 2);
    EXPECT_EQ(retry.error_code(), ErrorCode::MATCH_COOLDOWN);
}

TEST_F(MatchmakingServiceTest, GetStatusRejectsUnknownTicket)
{
    ::TowerClimbService::GetMatchStatusRequest request;
    request.set_steam_id(kSteamA);
    request.set_ticket_id("not-exist");
    ::TowerClimbService::GetMatchStatusResponse response;
    grpc::ClientContext context;
    match_stub_->GetMatchStatus(&context, request, &response);
    EXPECT_EQ(response.error_code(), ErrorCode::MATCH_TICKET_NOT_FOUND);
}

TEST_F(MatchmakingServiceTest, RespondAcceptReturnsRunIdAndRejectsSecondResponse)
{
    SeedPlayer(kSteamA);
    SeedPlayer(kSteamB);
    CreateTicket(kSteamA, 2);
    const auto ticket_b = CreateTicket(kSteamB, 2);
    ASSERT_EQ(ticket_b.ticket().status(), MATCH_TICKET_MATCHED);

    ::TowerClimbService::GetMatchStatusRequest status_request;
    status_request.set_steam_id(kSteamB);
    status_request.set_ticket_id(ticket_b.ticket().ticket_id());
    ::TowerClimbService::GetMatchStatusResponse status_response;
    grpc::ClientContext status_context;
    match_stub_->GetMatchStatus(&status_context, status_request, &status_response);
    ASSERT_EQ(status_response.error_code(), 0);

    ::TowerClimbService::RespondMatchFoundRequest request;
    request.set_steam_id(kSteamA);
    request.set_match_id(status_response.match().match_id());
    request.set_accepted(true);
    ::TowerClimbService::RespondMatchFoundResponse response;
    grpc::ClientContext context;
    match_stub_->RespondMatchFound(&context, request, &response);
    EXPECT_EQ(response.error_code(), 0);
    EXPECT_FALSE(response.run_id().empty());

    ::TowerClimbService::RespondMatchFoundResponse second;
    grpc::ClientContext second_context;
    match_stub_->RespondMatchFound(&second_context, request, &second);
    EXPECT_EQ(second.error_code(), ErrorCode::MATCH_INVALID_STATE);
}

TEST_F(MatchmakingServiceTest, RespondRejectRequeuesOtherMembers)
{
    SeedPlayer(kSteamA);
    SeedPlayer(kSteamB);
    const auto ticket_a = CreateTicket(kSteamA, 2);
    const auto ticket_b = CreateTicket(kSteamB, 2);
    ASSERT_EQ(ticket_b.ticket().status(), MATCH_TICKET_MATCHED);

    ::TowerClimbService::GetMatchStatusRequest matched_status;
    matched_status.set_steam_id(kSteamB);
    matched_status.set_ticket_id(ticket_b.ticket().ticket_id());
    ::TowerClimbService::GetMatchStatusResponse matched_response;
    grpc::ClientContext matched_context;
    match_stub_->GetMatchStatus(&matched_context, matched_status, &matched_response);
    ASSERT_EQ(matched_response.error_code(), 0);

    ::TowerClimbService::RespondMatchFoundRequest request;
    request.set_steam_id(kSteamB);
    request.set_match_id(matched_response.match().match_id());
    request.set_accepted(false);
    ::TowerClimbService::RespondMatchFoundResponse response;
    grpc::ClientContext context;
    match_stub_->RespondMatchFound(&context, request, &response);
    EXPECT_EQ(response.error_code(), 0);

    ::TowerClimbService::GetMatchStatusRequest status_request;
    status_request.set_steam_id(kSteamA);
    status_request.set_ticket_id(ticket_a.ticket().ticket_id());
    ::TowerClimbService::GetMatchStatusResponse status_response;
    grpc::ClientContext status_context;
    match_stub_->GetMatchStatus(&status_context, status_request, &status_response);
    EXPECT_EQ(status_response.error_code(), 0);
    EXPECT_EQ(status_response.ticket().status(), MATCH_TICKET_QUEUED);
}

TEST_F(MatchmakingServiceTest, BlocklistAddListAndRemove)
{
    ::TowerClimbService::BlockPlayerRequest block;
    block.set_steam_id(kSteamA);
    block.set_target_steam_id(kSteamB);
    block.set_reason("probe");
    ::TowerClimbService::BlockPlayerResponse block_response;
    grpc::ClientContext block_context;
    tower_stub_->BlockPlayer(&block_context, block, &block_response);
    EXPECT_EQ(block_response.error_code(), 0);
    EXPECT_EQ(block_response.entry().blocked_steam_id(), kSteamB);

    ::TowerClimbService::GetBlocklistRequest list;
    list.set_steam_id(kSteamA);
    ::TowerClimbService::GetBlocklistResponse list_response;
    grpc::ClientContext list_context;
    tower_stub_->GetBlocklist(&list_context, list, &list_response);
    ASSERT_EQ(list_response.entries_size(), 1);

    ::TowerClimbService::UnblockPlayerRequest unblock;
    unblock.set_steam_id(kSteamA);
    unblock.set_target_steam_id(kSteamB);
    ::TowerClimbService::UnblockPlayerResponse unblock_response;
    grpc::ClientContext unblock_context;
    tower_stub_->UnblockPlayer(&unblock_context, unblock, &unblock_response);
    EXPECT_EQ(unblock_response.error_code(), 0);

    ::TowerClimbService::GetBlocklistResponse empty_response;
    grpc::ClientContext empty_context;
    tower_stub_->GetBlocklist(&empty_context, list, &empty_response);
    EXPECT_EQ(empty_response.entries_size(), 0);
}

TEST_F(MatchmakingServiceTest, BlockSelfIsRejected)
{
    ::TowerClimbService::BlockPlayerRequest request;
    request.set_steam_id(kSteamA);
    request.set_target_steam_id(kSteamA);
    ::TowerClimbService::BlockPlayerResponse response;
    grpc::ClientContext context;
    tower_stub_->BlockPlayer(&context, request, &response);
    EXPECT_EQ(response.error_code(), ErrorCode::INVALID_PARAMETER);
}
