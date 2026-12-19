#include "SkillResonanceServiceImpl.h"

#include "CommonDef.h"
#include "ResonanceManager.h"
#include "ServiceClient.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static SkillResonanceServiceImpl service;

    ServiceOptions options;
    options.name = "SkillResonanceService";
    options.default_port = ServicePort::SKILL_RESONANCE;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    // 共鸣配置（标签/组合/加成）与到 SkillSystem 的通道在接请求前初始化
    options.on_started = [] {
        ResonanceManager::Instance().Initialize();
        ServiceClient::Instance().Initialize();
    };

    return ServiceRunner::Run(options, argc, argv);
}
