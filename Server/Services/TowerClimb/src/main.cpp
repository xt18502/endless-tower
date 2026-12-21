#include "TowerClimbServiceImpl.h"
#include "ServiceRunner.h"

int main()
{
    TowerClimbServiceImpl service;
    return RunService("TowerClimbService", 8003, &service);
}
