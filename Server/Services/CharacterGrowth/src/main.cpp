#include "CharacterGrowthServiceImpl.h"

#include "CommonDef.h"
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

    return ServiceRunner::Run(options, argc, argv);
}
