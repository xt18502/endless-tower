using UnrealBuildTool;
using System.Collections.Generic;

public class EndlessTowerEditorTarget : TargetRules
{
    public EndlessTowerEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;

        ExtraModuleNames.Add("EndlessTower");
    }
}
