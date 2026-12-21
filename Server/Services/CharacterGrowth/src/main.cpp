#include "CharacterGrowthServiceImpl.h"
#include "ServiceRunner.h"

int main()
{
    CharacterGrowthServiceImpl service;
    return RunService("CharacterGrowthService", 8001, &service);
}
