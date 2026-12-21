#include "ItemServiceImpl.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("ItemService");

    if (!runner.Initialize())
    {
        return 1;
    }

    ItemServiceImpl item_service;
    runner.RegisterService(&item_service);

    return runner.Run();
}
