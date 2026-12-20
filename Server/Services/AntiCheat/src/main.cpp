#include "AntiCheatServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static AntiCheatServiceImpl service;

    ServiceOptions options;
    options.name = "AntiCheatService";
    options.default_port = ServicePort::ANTI_CHEAT;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    return ServiceRunner::Run(options, argc, argv);
}
