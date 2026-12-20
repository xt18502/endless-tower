#include "SkillSystemServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"
#include "SkillManager.h"
#include "SkillProficiencyManager.h"

int main(int argc, char** argv)
{
    static SkillSystemServiceImpl service;

    ServiceOptions options;
    options.name = "SkillSystemService";
    options.default_port = ServicePort::SKILL_SYSTEM;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    // 技能表与熟练度曲线是内存配置，必须在接请求前构建
    options.on_started = [] {
        SkillManager::Instance().Initialize();
        SkillProficiencyManager::Instance().Initialize();
    };

    return ServiceRunner::Run(options, argc, argv);
}
