#include "TowerClimbServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static TowerClimbServiceImpl service;

    ServiceOptions options;
    options.name = "TowerClimbService";
    options.default_port = ServicePort::TOWER_CLIMB;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    return ServiceRunner::Run(options, argc, argv);
}
