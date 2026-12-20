#include "TradingServiceImpl.h"

#include "CommonDef.h"
#include "ServiceClient.h"
#include "ServiceRunner.h"
#include "TradingManager.h"

int main(int argc, char** argv)
{
    static TradingServiceImpl service;

    ServiceOptions options;
    options.name = "TradingService";
    options.default_port = ServicePort::TRADING;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    // 交易配置（白名单/税率/限额）与到 ItemService 的通道先初始化
    options.on_started = [] {
        TradingManager::Instance().Initialize();
        ServiceClient::Instance().Initialize();
    };

    return ServiceRunner::Run(options, argc, argv);
}
