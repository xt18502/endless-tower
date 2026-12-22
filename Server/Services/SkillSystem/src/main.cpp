#include "SkillSystemServiceImpl.h"
#include "SkillManager.h"
#include "SkillProficiencyManager.h"
#include "SkillVariantRepositoryFactory.h"
#include "VariantCatalog.h"
#include "../../../Common/include/GrpcItemConsumeClient.h"
#include "../../../Common/include/ServiceRunner.h"

// V2：8002 只注册 SkillSystemService。原 SkillResonanceService 已退役
// （skill_resonance.proto 已删除，见 fix/contract-inventory），共鸣能力按
// 联机增补 §6.2 的 `skill_system.proto` 扩展方案推进，届时以新 RPC 形式回归。
int main(int argc, char** argv)
{
    ServiceRunner runner("SkillSystemService");

    if (!runner.Initialize())
    {
        return 1;
    }

    SkillManager::Instance().Initialize();
    SkillProficiencyManager::Instance().Initialize();

    auto variant_repository = CreateSkillVariantRepository();
    auto item_consumer = std::make_shared<GrpcItemConsumeClient>(
        "127.0.0.1:8004", "SkillSystemService", runner.InternalToken());
    auto variant_catalog = std::make_shared<VariantCatalog>(VariantCatalog::LoadFromFile());

    SkillSystemServiceImpl skill_system_service(variant_repository, item_consumer, variant_catalog);
    runner.RegisterService(&skill_system_service);

    const int exit_code = runner.Run();

    SkillProficiencyManager::Instance().Shutdown();
    SkillManager::Instance().Shutdown();

    return exit_code;
}
