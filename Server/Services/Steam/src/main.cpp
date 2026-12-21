#include "SteamServiceImpl.h"
#include "ServiceRunner.h"

int main()
{
    SteamServiceImpl service;
    return RunService("SteamService", 8007, &service);
}
