#include "ItemServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static ItemServiceImpl service;

    ServiceOptions options;
    options.name = "ItemService";
    options.default_port = ServicePort::ITEM;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    return ServiceRunner::Run(options, argc, argv);
}
