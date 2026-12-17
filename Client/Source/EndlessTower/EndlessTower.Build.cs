using UnrealBuildTool;

public class EndlessTower : ModuleRules
{
    public EndlessTower(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        
        PublicDependencyModuleNames.AddRange(new string[] {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "UMG",
            "Slate",
            "SlateCore",
            "FMODStudio"
        });

        PrivateDependencyModuleNames.AddRange(new string[] {
            "RHI",
            "RenderCore",
            "ShaderCore",
            "Projects"
        });

        // UE 5.3+ specific modules
        if (Target.Version >= new Version(5, 3))
        {
            PublicDependencyModuleNames.Add("Niagara");
            PublicDependencyModuleNames.Add("Lumen");
        }

        // Steamworks integration
        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            PublicAdditionalLibraries.Add("$(ProjectDir)/Plugins/Steamworks SDK/lib/win64/steam_api64.lib");
            PublicIncludePaths.Add("$(ProjectDir)/Plugins/Steamworks SDK/include");
        }

        // FMOD Studio
        PublicDependencyModuleNames.Add("FMODStudio");

        // Enable C++20 features
        CppStandard = CppStandardVersion.Cpp20;
        bUseRTTI = true;
        bUseStaticCRT = true;
    }
}