#include "SkillResonanceServiceImpl.h"
#include "ServiceRunner.h"

int main()
{
    SkillResonanceServiceImpl service;
    return RunService("SkillResonanceService", 8004, &service);
}
