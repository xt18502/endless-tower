#include "SkillSystemServiceImpl.h"
#include "SkillResonanceServiceImpl.h"
#include "SkillManager.h"
#include "SkillProficiencyManager.h"
#include "ResonanceManager.h"
#include "SkillVariantRepositoryFactory.h"
#include "VariantCatalog.h"
#include "../../../Common/include/GrpcItemConsumeClient.h"
#include "../../../Common/include/ServiceRunner.h"

// V2：技能共鸣并入技能体系，8002 进程同时提供 SkillSystemService 与 SkillResonanceService，
// 原共鸣 RPC 的方法名与消息结构保持不变，客户端只需把 8004 改为 8002。
int main(int argc, char** argv)
{
    ServiceRunner runner("SkillSystemService");

    if (!runner.Initialize())
    {
        return 1;
    }

    SkillManager::Instance().Initialize();
    SkillProficiencyManager::Instance().Initialize();
    ResonanceManager::Instance().Initialize();

    auto variant_repository = CreateSkillVariantRepository();
    auto item_consumer = std::make_shared<GrpcItemConsumeClient>(
        "127.0.0.1:8004", "SkillSystemService", runner.InternalToken());
    auto variant_catalog = std::make_shared<VariantCatalog>(VariantCatalog::LoadFromFile());

    SkillSystemServiceImpl skill_system_service(variant_repository, item_consumer, variant_catalog);
    SkillResonanceServiceImpl skill_resonance_service;
    runner.RegisterService(&skill_system_service);
    runner.RegisterService(&skill_resonance_service);

    const int exit_code = runner.Run();

    ResonanceManager::Instance().Shutdown();
    SkillProficiencyManager::Instance().Shutdown();
    SkillManager::Instance().Shutdown();

    return exit_code;
}
