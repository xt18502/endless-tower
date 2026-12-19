using UnrealBuildTool;
using System.IO;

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
            "WebSockets",
            "Json"
        });

        PrivateDependencyModuleNames.AddRange(new string[] {
            "RHI",
            "RenderCore",
            "Projects"
        });

        // Steamworks SDK 1.59：路径可配置，SDK 不存在时跳过链接，保证无 SDK 环境也能构建
        if (Target.Platform == UnrealTargetPlatform.Win64 && Target.ProjectFile != null)
        {
            string SteamSdkRoot = Path.Combine(Target.ProjectFile.Directory.FullName, "Plugins", "Steamworks SDK");
            string SteamLibPath = Path.Combine(SteamSdkRoot, "lib", "win64", "steam_api64.lib");
            if (File.Exists(SteamLibPath))
            {
                PublicAdditionalLibraries.Add(SteamLibPath);
                PublicIncludePaths.Add(Path.Combine(SteamSdkRoot, "include"));
            }
        }

        // Enable C++20 features
        CppStandard = CppStandardVersion.Cpp20;
        bUseRTTI = true;
    }
}
