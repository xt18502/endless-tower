using UnrealBuildTool;
using System.Collections.Generic;

public class EndlessTowerTarget : TargetRules
{
    public EndlessTowerTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;

        ExtraModuleNames.Add("EndlessTower");
    }
}
