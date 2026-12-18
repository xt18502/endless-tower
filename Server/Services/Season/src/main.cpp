#include "SeasonServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static SeasonServiceImpl service;

    ServiceOptions options;
    options.name = "SeasonService";
    options.default_port = ServicePort::SEASON;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    return ServiceRunner::Run(options, argc, argv);
}
