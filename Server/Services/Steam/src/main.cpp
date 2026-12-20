#include "SteamServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static SteamServiceImpl service;

    ServiceOptions options;
    options.name = "SteamService";
    options.default_port = ServicePort::STEAM;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    return ServiceRunner::Run(options, argc, argv);
}
