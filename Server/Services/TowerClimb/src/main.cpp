#include "CombatServiceImpl.h"
#include "TowerClimbServiceImpl.h"

#include "CommonDef.h"
#include "ServiceClient.h"
#include "ServiceRunner.h"
#include "TowerGenerator.h"
#include "TowerProgressManager.h"

int main(int argc, char** argv)
{
    static TowerClimbServiceImpl service;
    static CombatServiceImpl combat_service;

    ServiceOptions options;
    options.name = "TowerClimbService";
    options.default_port = ServicePort::TOWER_CLIMB;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
        // 战斗服务与爬塔同进程（8003），共享 Redis 与进度数据
        builder.RegisterService(&combat_service);
    };

    // 生成器/进度管理器与下游客户端（CharacterGrowth、ItemService）在接请求前初始化
    options.on_started = [] {
        TowerGenerator::Instance().Initialize();
        TowerProgressManager::Instance().Initialize();
        ServiceClient::Instance().Initialize();
    };

    return ServiceRunner::Run(options, argc, argv);
}
