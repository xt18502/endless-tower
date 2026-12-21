#include "AntiCheatServiceImpl.h"
#include "ServiceRunner.h"

int main()
{
    AntiCheatServiceImpl service;
    return RunService("AntiCheatService", 8008, &service);
}
