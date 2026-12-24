#include <gtest/gtest.h>

#include "InMemorySkillVariantRepository.h"
#include "SkillSystemServiceImpl.h"
#include "VariantCatalog.h"
#include "VariantTypes.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/IItemConsumer.h"

#include <grpcpp/grpcpp.h>

#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{
constexpr uint64_t kSteam = 76561198000005001ULL;
constexpr uint32_t kSkillId = 101;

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

class UnlockVariantTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        repository_ = std::make_shared<InMemorySkillVariantRepository>();
        consumer_ = std::make_shared<FakeItemConsumer>();
        service_ = std::make_unique<SkillSystemServiceImpl>(repository_, consumer_);
    }

    void UseCatalog(std::unordered_map<uint32_t, uint32_t> entries)
    {
        service_ = std::make_unique<SkillSystemServiceImpl>(
            repository_, consumer_,
            std::make_shared<VariantCatalog>(std::move(entries)));
    }

    ::SkillSystemService::UnlockVariantResponse Unlock(uint32_t variant_id, const std::string& key)
    {
        ::SkillSystemService::UnlockVariantRequest request;
        request.set_steam_id(kSteam);
        request.set_skill_id(kSkillId);
        request.set_variant_id(variant_id);
        request.set_idempotency_key(key);

        ::SkillSystemService::UnlockVariantResponse response;
        grpc::ServerContext context;
        service_->UnlockVariant(&context, &request, &response);
        return response;
    }

    std::shared_ptr<InMemorySkillVariantRepository> repository_;
    std::shared_ptr<FakeItemConsumer> consumer_;
    std::unique_ptr<SkillSystemServiceImpl> service_;
};

TEST_F(UnlockVariantTest, NormalVariantConsumesOneSkillTome)
{
    const auto response = Unlock(5, "variant-1");
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(response.unlocked());
    EXPECT_EQ(response.unlocked_variant_count(), 1u);

    ASSERT_EQ(consumer_->calls, 1);
    EXPECT_EQ(consumer_->last_reason, 2 /*VARIANT_UNLOCK*/);
    ASSERT_EQ(consumer_->last_lines.size(), 1u);
    EXPECT_EQ(consumer_->last_lines[0].item_id, VARIANT_SKILL_TOME_ITEM_ID);
    EXPECT_EQ(consumer_->last_lines[0].count, 1u);
    EXPECT_EQ(consumer_->last_key, "variant:variant-1");
}

TEST_F(UnlockVariantTest, SeasonVariantConsumesFiveSeasonMaterials)
{
    const auto response = Unlock(1001, "variant-2");
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(consumer_->calls, 1);
    ASSERT_EQ(consumer_->last_lines.size(), 1u);
    EXPECT_EQ(consumer_->last_lines[0].item_id, VARIANT_SEASON_MATERIAL_ITEM_ID);
    EXPECT_EQ(consumer_->last_lines[0].count, VARIANT_SEASON_MATERIAL_COST);
}

TEST_F(UnlockVariantTest, AlreadyUnlockedDoesNotConsumeAgain)
{
    ASSERT_EQ(Unlock(5, "variant-3").error_code(), ErrorCode::SUCCESS);
    const auto replay = Unlock(5, "variant-4");
    EXPECT_EQ(replay.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(replay.unlocked());
    EXPECT_EQ(consumer_->calls, 1);
}

TEST_F(UnlockVariantTest, ConsumeFailureLeavesVariantLocked)
{
    consumer_->next_error = ErrorCode::ITEMS_INSUFFICIENT;
    const auto response = Unlock(5, "variant-5");
    EXPECT_EQ(response.error_code(), ErrorCode::ITEMS_INSUFFICIENT);
    EXPECT_FALSE(response.unlocked());
    EXPECT_FALSE(repository_->IsUnlocked(kSteam, kSkillId, 5));
}

TEST_F(UnlockVariantTest, InvalidVariantIdIsRejected)
{
    const auto response = Unlock(0, "variant-6");
    EXPECT_EQ(response.error_code(), ErrorCode::INVALID_PARAMETER);
    EXPECT_EQ(consumer_->calls, 0);
}

TEST_F(UnlockVariantTest, ConfigMarksNormalVariantAsSeason)
{
    // 号段上属于常驻，但配置标明 season_id=7 → 按赛季变体扣 5 个赛季材料
    UseCatalog({{5, 7}});
    const auto response = Unlock(5, "variant-config-season");
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(consumer_->calls, 1);
    ASSERT_EQ(consumer_->last_lines.size(), 1u);
    EXPECT_EQ(consumer_->last_lines[0].item_id, VARIANT_SEASON_MATERIAL_ITEM_ID);
    EXPECT_EQ(consumer_->last_lines[0].count, VARIANT_SEASON_MATERIAL_COST);
}

TEST_F(UnlockVariantTest, ConfigMarksSeasonVariantAsPermanent)
{
    // 号段上属于赛季，但配置标明 season_id 为空（常驻）→ 扣 1 本技能秘典
    UseCatalog({{1001, 0}});
    const auto response = Unlock(1001, "variant-config-permanent");
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(consumer_->calls, 1);
    ASSERT_EQ(consumer_->last_lines.size(), 1u);
    EXPECT_EQ(consumer_->last_lines[0].item_id, VARIANT_SKILL_TOME_ITEM_ID);
    EXPECT_EQ(consumer_->last_lines[0].count, VARIANT_SKILL_TOME_COST);
}

TEST_F(UnlockVariantTest, MissingConfigFallsBackToVariantIdRange)
{
    // 配置文件不存在 → 空目录，全部按 variant_id >= 1000 兜底
    const VariantCatalog fallback =
        VariantCatalog::LoadFromFile("/nonexistent/skill_variants.json");
    service_ = std::make_unique<SkillSystemServiceImpl>(
        repository_, consumer_, std::make_shared<VariantCatalog>(fallback));

    ASSERT_EQ(Unlock(5, "variant-fallback-permanent").error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(consumer_->calls, 1);
    EXPECT_EQ(consumer_->last_lines[0].item_id, VARIANT_SKILL_TOME_ITEM_ID);

    ASSERT_EQ(Unlock(1001, "variant-fallback-season").error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(consumer_->calls, 2);
    EXPECT_EQ(consumer_->last_lines[0].item_id, VARIANT_SEASON_MATERIAL_ITEM_ID);
    EXPECT_EQ(consumer_->last_lines[0].count, VARIANT_SEASON_MATERIAL_COST);
}
}

TEST(VariantCatalogTest, PlaceholderConfigIsFlagged)
{
    const std::string path = "/tmp/endless_tower_variant_placeholder_config.json";
    {
        std::ofstream stream(path);
        ASSERT_TRUE(stream.is_open());
        stream << R"({
  "placeholder": true,
  "variants": [
    {"variant_id": 3, "season_id": null},
    {"variant_id": 1001, "season_id": 1}
  ]
})";
    }

    const VariantCatalog catalog = VariantCatalog::LoadFromFile(path);
    EXPECT_TRUE(catalog.IsPlaceholder());
    EXPECT_FALSE(catalog.IsSeasonVariant(3));
    EXPECT_TRUE(catalog.IsSeasonVariant(1001));
    std::remove(path.c_str());
}

TEST(VariantCatalogTest, WithoutPlaceholderFlagIsNotFlagged)
{
    const std::string path = "/tmp/endless_tower_variant_live_config.json";
    {
        std::ofstream stream(path);
        ASSERT_TRUE(stream.is_open());
        stream << R"({
  "variants": [
    {"variant_id": 1001, "season_id": 1}
  ]
})";
    }

    const VariantCatalog catalog = VariantCatalog::LoadFromFile(path);
    EXPECT_FALSE(catalog.IsPlaceholder());
    std::remove(path.c_str());
}
