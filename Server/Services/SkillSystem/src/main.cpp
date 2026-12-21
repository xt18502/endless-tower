#include "SkillSystemServiceImpl.h"
#include "ServiceRunner.h"

int main()
{
    SkillSystemServiceImpl service;
    return RunService("SkillSystemService", 8002, &service);
}
