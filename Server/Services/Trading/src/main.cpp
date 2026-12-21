#include "TradingServiceImpl.h"
#include "ServiceRunner.h"

int main()
{
    TradingServiceImpl service;
    return RunService("TradingService", 8006, &service);
}
