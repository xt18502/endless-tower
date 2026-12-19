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
            "Json",
            "DeveloperSettings"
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

        // ===== protobuf 编译开关 =====
        // false（默认）：不链接 protobuf、不要求 ProtoGen，网关传输层返回「未启用」，整包可编译、编辑器可打开；
        // true：需要依次准备
        //   1) Client/Source/ThirdParty/protobuf/{include, lib/win64/*.lib}（至少 libprotobuf.lib，
        //      protobuf 4+/33.x 还需要 absl_*.lib 等同目录静态库）
        //   2) 执行 Client/Scripts/generate_proto.ps1 生成 Private/ProtoGen
        //   3) 把本开关改为 true，重新生成工程文件并编译
        bool bEnableProtobuf = false;

        string ModuleRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", ".."));
        string ProjectRoot = Target.ProjectFile != null ? Target.ProjectFile.Directory.FullName : ModuleRoot;
        string ProtoGenDir = Path.Combine(ModuleDirectory, "Private", "ProtoGen");

        if (bEnableProtobuf)
        {
            string ProtobufRoot = Path.Combine(ProjectRoot, "Source", "ThirdParty", "protobuf");
            string ProtobufInclude = Path.Combine(ProtobufRoot, "include");
            string ProtobufLib = Path.Combine(ProtobufRoot, "lib", "win64", "libprotobuf.lib");

            if (!Directory.Exists(Path.Combine(ProtobufInclude, "google", "protobuf")))
            {
                throw new BuildException("[EndlessTower] protobuf 开关已打开，但缺少运行时头文件：" + ProtobufInclude);
            }
            if (!File.Exists(ProtobufLib))
            {
                throw new BuildException("[EndlessTower] protobuf 开关已打开，但缺少静态库：" + ProtobufLib);
            }
            if (!Directory.Exists(ProtoGenDir) || Directory.GetFiles(ProtoGenDir, "*.pb.cc", SearchOption.AllDirectories).Length == 0)
            {
                throw new BuildException("[EndlessTower] protobuf 开关已打开，但 Private/ProtoGen 下没有生成的 pb 代码，请先运行 Client/Scripts/generate_proto.ps1");
            }

            // 走 MSVC 的 /external:I：protobuf 33.x 自带头（micro_string.h 的 C4458、
            // utf8_validity.h 的 C4800 等）在 UE 的警告等级下会被当错误，外部头可整体压掉
            PublicSystemIncludePaths.Add(ProtobufInclude);

            // protobuf 4+/33.x 把依赖拆到了 absl_* 等静态库，只链 libprotobuf.lib 会报未解析外部符号；
            // 这里链接 lib/win64 下全部 .lib，其中 libprotobuf.lib 放最前。
            // libprotobuf-lite.lib 与 libprotoc.lib 会和主库重复定义符号，跳过。
            string ProtobufLibDir = Path.Combine(ProtobufRoot, "lib", "win64");
            System.Collections.Generic.List<string> ProtobufLibs = new System.Collections.Generic.List<string>();
            ProtobufLibs.Add(ProtobufLib);
            foreach (string ExtraLib in Directory.GetFiles(ProtobufLibDir, "*.lib"))
            {
                string LibName = Path.GetFileName(ExtraLib).ToLowerInvariant();
                if (LibName == "libprotobuf.lib" || LibName == "libprotobuf-lite.lib" || LibName == "libprotoc.lib")
                {
                    continue;
                }
                ProtobufLibs.Add(ExtraLib);
            }
            PublicAdditionalLibraries.AddRange(ProtobufLibs);
            PublicDefinitions.Add("ENDLESTOWER_WITH_PROTOBUF=1");

            // protobuf C++ 运行时依赖异常与 RTTI，只在打开开关时开启
            bEnableExceptions = true;
            bUseRTTI = true;
        }
        else
        {
            PublicDefinitions.Add("ENDLESTOWER_WITH_PROTOBUF=0");

            // 关掉开关后残留的 pb 代码仍会被 UBT 自动编译，从而因缺头文件报错，这里提前提示清理
            if (Directory.Exists(ProtoGenDir) && Directory.GetFiles(ProtoGenDir, "*.pb.cc", SearchOption.AllDirectories).Length > 0)
            {
                System.Console.WriteLine("[EndlessTower] 警告：ENDLESTOWER_WITH_PROTOBUF=0，但 Private/ProtoGen 仍留有生成的 pb 代码，"
                    + "UBT 会自动编译它们并因缺少 protobuf 头文件而失败；请删除该目录，或运行 generate_proto.ps1 -Clean。");
            }
        }
    }
}
