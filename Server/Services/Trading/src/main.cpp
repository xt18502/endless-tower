#include "TradingServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static TradingServiceImpl service;

    ServiceOptions options;
    options.name = "TradingService";
    options.default_port = ServicePort::TRADING;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    return ServiceRunner::Run(options, argc, argv);
}
