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

        // protobuf 运行时：放 Client/Source/ThirdParty/protobuf/{include,lib/win64}，缺失时跳过；
        // 生成的 pb 代码在 Private/ProtoGen，由 generate_proto.ps1 产出，二者需配套存在
        if (Target.ProjectFile != null)
        {
            string ProtobufRoot = Path.Combine(Target.ProjectFile.Directory.FullName, "Source", "ThirdParty", "protobuf");
            if (Directory.Exists(Path.Combine(ProtobufRoot, "include", "google", "protobuf")))
            {
                PublicIncludePaths.Add(Path.Combine(ProtobufRoot, "include"));

                string ProtobufLib = Path.Combine(ProtobufRoot, "lib", "win64", "libprotobuf.lib");
                if (File.Exists(ProtobufLib))
                {
                    PublicAdditionalLibraries.Add(ProtobufLib);
                }
            }
        }

        // Enable C++20 features
        CppStandard = CppStandardVersion.Cpp20;
        bUseRTTI = true;
    }
}
