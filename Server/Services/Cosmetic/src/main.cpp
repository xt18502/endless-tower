#include "CosmeticServiceImpl.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("CosmeticService");

    if (!runner.Initialize())
    {
        return 1;
    }

    CosmeticServiceImpl service;
    runner.RegisterService(&service);

    return runner.Run();
}
