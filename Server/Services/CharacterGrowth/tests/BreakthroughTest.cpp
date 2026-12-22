#include <gtest/gtest.h>

#include "BreakthroughTypes.h"
#include "CharacterGrowthServiceImpl.h"
#include "InMemoryBreakthroughRepository.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/IItemConsumer.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>
#include <vector>

namespace
{
constexpr uint64_t kSteam = 76561198000004001ULL;

class FakeItemConsumer final : public IItemConsumer
{
public:
    int32_t Consume(uint64_t steam_id, const std::vector<ConsumeLine>& lines, int32_t reason,
                    const std::string& idempotency_key, std::string* error_detail) override
    {
        (void)steam_id;
        (void)error_detail;
        ++calls;
        last_lines = lines;
        last_reason = reason;
        last_key = idempotency_key;
        return next_error;
    }

    int calls = 0;
    int32_t next_error = 0;
    std::vector<ConsumeLine> last_lines;
    int32_t last_reason = 0;
    std::string last_key;
};

class BreakthroughTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        repository_ = std::make_shared<InMemoryBreakthroughRepository>();
        consumer_ = std::make_shared<FakeItemConsumer>();
        service_ = std::make_unique<CharacterGrowthServiceImpl>(repository_, consumer_);
    }

    ::CharacterGrowthService::BreakthroughResponse Breakthrough(
        uint32_t current_level, uint32_t target_level, std::vector<uint32_t> material_ids,
        const std::string& key)
    {
        ::CharacterGrowthService::BreakthroughRequest request;
        request.set_steam_id(kSteam);
        request.set_current_level(current_level);
        request.set_target_level(target_level);
        for (auto id : material_ids)
        {
            request.add_material_item_ids(id);
        }
        request.set_idempotency_key(key);

        ::CharacterGrowthService::BreakthroughResponse response;
        grpc::ServerContext context;
        service_->Breakthrough(&context, &request, &response);
        return response;
    }

    std::shared_ptr<InMemoryBreakthroughRepository> repository_;
    std::shared_ptr<FakeItemConsumer> consumer_;
    std::unique_ptr<CharacterGrowthServiceImpl> service_;
};

TEST_F(BreakthroughTest, FirstNodeConsumesTwoMaterialsAndRaisesLevel)
{
    const auto response = Breakthrough(60, 70, {3001, 3001}, "bt-1");
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.new_level(), 70);
    EXPECT_EQ(response.breakthrough_count(), 1);
    EXPECT_FALSE(response.replayed());

    ASSERT_EQ(consumer_->calls, 1);
    EXPECT_EQ(consumer_->last_reason, 1 /*BREAKTHROUGH*/);
    EXPECT_EQ(consumer_->last_lines.size(), 2u);
    EXPECT_EQ(consumer_->last_key, "breakthrough:bt-1");

    const auto record = repository_->Get(kSteam);
    EXPECT_EQ(record.count, 1);
    EXPECT_EQ(record.base_level, 70);
}

TEST_F(BreakthroughTest, WrongNodeIsRejectedWithoutConsuming)
{
    const auto response = Breakthrough(65, 75, {3001, 3001}, "bt-2");
    EXPECT_EQ(response.error_code(), ErrorCode::BREAKTHROUGH_LEVEL_MISMATCH);
    EXPECT_EQ(consumer_->calls, 0);
}

TEST_F(BreakthroughTest, MaterialCostMismatchIsRejected)
{
    const auto response = Breakthrough(60, 70, {3001}, "bt-3");
    EXPECT_EQ(response.error_code(), ErrorCode::INVALID_PARAMETER);
    EXPECT_EQ(consumer_->calls, 0);
}

TEST_F(BreakthroughTest, ConsumeFailureDoesNotAdvanceProgress)
{
    consumer_->next_error = ErrorCode::ITEMS_INSUFFICIENT;
    const auto response = Breakthrough(60, 70, {3001, 3001}, "bt-4");
    EXPECT_EQ(response.error_code(), ErrorCode::ITEMS_INSUFFICIENT);
    EXPECT_EQ(repository_->Get(kSteam).count, 0);
}

TEST_F(BreakthroughTest, ReplayWithSameKeyReturnsFirstResult)
{
    ASSERT_EQ(Breakthrough(60, 70, {3001, 3001}, "bt-5").error_code(), ErrorCode::SUCCESS);
    const auto replay = Breakthrough(60, 70, {3001, 3001}, "bt-5");
    EXPECT_EQ(replay.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(replay.replayed());
    EXPECT_EQ(replay.breakthrough_count(), 1);
    EXPECT_EQ(consumer_->calls, 1);
}

TEST_F(BreakthroughTest, StopsAfterSixBreakthroughs)
{
    uint32_t level = 60;
    for (int i = 0; i < BREAKTHROUGH_MAX_COUNT; ++i)
    {
        const uint32_t cost = BREAKTHROUGH_COSTS[i];
        std::vector<uint32_t> materials(cost, 3001);
        const auto response = Breakthrough(level, level + 10, materials, "bt-node-" + std::to_string(i));
        ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS) << "node index " << i;
        level += 10;
    }

    const auto extra = Breakthrough(120, 130, {3001}, "bt-extra");
    EXPECT_EQ(extra.error_code(), ErrorCode::BREAKTHROUGH_LIMIT_REACHED);
    EXPECT_EQ(extra.breakthrough_count(), BREAKTHROUGH_MAX_COUNT);
    EXPECT_EQ(BreakthroughLevelCap(BREAKTHROUGH_MAX_COUNT), 120u);
}
}
