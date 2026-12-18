#include "SkillSystemServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static SkillSystemServiceImpl service;

    ServiceOptions options;
    options.name = "SkillSystemService";
    options.default_port = ServicePort::SKILL_SYSTEM;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    return ServiceRunner::Run(options, argc, argv);
}
