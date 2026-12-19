#include "CharacterGrowthServiceImpl.h"

#include "AttributeManager.h"
#include "CharacterGrowthHandler.h"
#include "CommonDef.h"
#include "LevelManager.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static CharacterGrowthServiceImpl service;

    ServiceOptions options;
    options.name = "CharacterGrowthService";
    options.default_port = ServicePort::CHARACTER_GROWTH;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    // 经验表/属性表是纯内存配置，必须在开始接请求前构建好，否则升级公式会退化为 0 经验
    options.on_started = [] {
        LevelManager::Instance().Initialize();
        AttributeManager::Instance().Initialize();
        CharacterGrowthHandler::Instance().Initialize();
    };

    return ServiceRunner::Run(options, argc, argv);
}
