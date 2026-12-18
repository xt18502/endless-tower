#include "SkillResonanceServiceImpl.h"

#include "CommonDef.h"
#include "ServiceRunner.h"

int main(int argc, char** argv)
{
    static SkillResonanceServiceImpl service;

    ServiceOptions options;
    options.name = "SkillResonanceService";
    options.default_port = ServicePort::SKILL_RESONANCE;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    return ServiceRunner::Run(options, argc, argv);
}
