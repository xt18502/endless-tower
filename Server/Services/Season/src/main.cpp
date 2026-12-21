#include "SeasonServiceImpl.h"
#include "ServiceRunner.h"

int main()
{
    SeasonServiceImpl service;
    return RunService("SeasonService", 8005, &service);
}
