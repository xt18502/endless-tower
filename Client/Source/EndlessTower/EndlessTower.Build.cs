using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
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
            "Projects",
            // gRPC / Protobuf：Public/Network/GRPCChannel.h 暴露 grpc 类型，故作为公共依赖
            "GRPCLib",
            "FMODStudio"
        });

        PrivateDependencyModuleNames.AddRange(new string[] {
            "RHI",
            "RenderCore",
            "ShaderCore"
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

        // gRPC/Protobuf 的运行约束：
        // - 生成代码与库依赖异常和 RTTI，UE 默认关闭，必须显式打开；
        // - 预编译的 gRPC/Protobuf 使用动态 CRT(/MD)，与 bUseStaticCRT = true 混用会导致链接冲突。
        bEnableExceptions = true;
        bUseRTTI = true;
        bUseStaticCRT = false;

        // 与服务端 C++20 保持一致；gRPC 1.5x/Protobuf 3.21 均要求 C++17 及以上
        CppStandard = CppStandardVersion.Cpp20;

        // proto 契约直接取服务端仓库同一份定义（Server/Common/proto），客户端不复制、不手写结构体。
        string ProtoSourceDirectory = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "..", "Server", "Common", "proto"));

        // 生成物放在模块源码树下，随普通源码一起被 UBT 编译（不入库，见 .gitignore）。
        string ProtoGeneratedDirectory = Path.Combine(ModuleDirectory, "Private", "Generated", "Proto");

        GenerateProtoSources(Target, ProtoSourceDirectory, ProtoGeneratedDirectory);
        PrivateIncludePaths.Add(ProtoGeneratedDirectory);

        foreach (string ProtoFile in Directory.GetFiles(ProtoSourceDirectory, "*.proto"))
        {
            ExternalDependencies.Add(ProtoFile);
        }
    }

    // gRPC/Protobuf 依赖根目录：默认 Client/ThirdParty/gRPC，可用 ENDLESS_TOWER_GRPC_DIR 覆盖。
    private string ResolveGRPCRoot()
    {
        string Override = Environment.GetEnvironmentVariable("ENDLESS_TOWER_GRPC_DIR");
        if (!string.IsNullOrWhiteSpace(Override))
        {
            return Override;
        }

        // ModuleDirectory = Client/Source/EndlessTower
        return Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "ThirdParty", "gRPC"));
    }

    // 在 UBT 加载模块规则时增量生成 proto 代码：
    // 生成动作必须发生在 UBT 收集模块源文件之前，否则首次构建扫不到新生成的 .pb.cc，
    // 因此不放在 PreBuildSteps 里，而是在这里直接调用 protoc。
    private void GenerateProtoSources(ReadOnlyTargetRules Target, string ProtoSourceDirectory, string ProtoGeneratedDirectory)
    {
        if (!Directory.Exists(ProtoSourceDirectory))
        {
            throw new BuildException("找不到 proto 契约目录：" + ProtoSourceDirectory);
        }

        string ToolDirectory = Path.Combine(ResolveGRPCRoot(), Target.Platform.ToString(), "bin");

        string[] ProtoFiles = Directory.GetFiles(ProtoSourceDirectory, "*.proto");
        Array.Sort(ProtoFiles, StringComparer.Ordinal);

        List<string> StaleProtoFiles = new List<string>();
        foreach (string ProtoFile in ProtoFiles)
        {
            // 以 .grpc.pb.cc 同时作为「cpp 生成物 + grpc 生成物」是否存在的标记
            string GeneratedSource = Path.Combine(ProtoGeneratedDirectory, Path.GetFileNameWithoutExtension(ProtoFile) + ".grpc.pb.cc");
            if (!File.Exists(GeneratedSource) || File.GetLastWriteTimeUtc(ProtoFile) > File.GetLastWriteTimeUtc(GeneratedSource))
            {
                StaleProtoFiles.Add(ProtoFile);
            }
        }

        if (StaleProtoFiles.Count == 0)
        {
            return;
        }

        // 只有确实需要重新生成时才要求 protoc 存在，已生成过的工作副本不依赖工具链
        string Protoc = FindTool(ToolDirectory, "protoc");
        string GrpcPlugin = FindTool(ToolDirectory, "grpc_cpp_plugin");

        Directory.CreateDirectory(ProtoGeneratedDirectory);

        string Arguments = string.Format(
            "-I \"{0}\" --cpp_out=\"{1}\" --grpc_out=\"{1}\" --plugin=protoc-gen-grpc=\"{2}\"",
            ProtoSourceDirectory, ProtoGeneratedDirectory, GrpcPlugin);

        List<string> StaleNames = new List<string>();
        foreach (string ProtoFile in StaleProtoFiles)
        {
            Arguments += " \"" + ProtoFile + "\"";
            StaleNames.Add(Path.GetFileName(ProtoFile));
        }

        Console.WriteLine("[EndlessTower] 生成 proto 代码 -> " + ProtoGeneratedDirectory + " : " + string.Join(", ", StaleNames));

        ProcessStartInfo StartInfo = new ProcessStartInfo(Protoc, Arguments);
        StartInfo.UseShellExecute = false;
        StartInfo.RedirectStandardOutput = true;
        StartInfo.RedirectStandardError = true;
        StartInfo.CreateNoWindow = true;
        StartInfo.WorkingDirectory = ProtoSourceDirectory;

        using (Process Generator = Process.Start(StartInfo))
        {
            string StandardOutput = Generator.StandardOutput.ReadToEnd();
            string StandardError = Generator.StandardError.ReadToEnd();
            Generator.WaitForExit();

            if (Generator.ExitCode != 0)
            {
                throw new BuildException(
                    "proto 代码生成失败（protoc 退出码 " + Generator.ExitCode + "）：\n" + StandardError + StandardOutput);
            }
        }
    }

    private static string FindTool(string ToolDirectory, string BaseName)
    {
        string[] Candidates = { BaseName + ".exe", BaseName };
        foreach (string Candidate in Candidates)
        {
            string FullPath = Path.Combine(ToolDirectory, Candidate);
            if (File.Exists(FullPath))
            {
                return FullPath;
            }
        }

        throw new BuildException(
            "未找到 " + BaseName + "（期望位于 " + ToolDirectory +
            "）。请按依赖清单准备 gRPC/Protobuf 工具链，或用环境变量 ENDLESS_TOWER_GRPC_DIR 指定根目录。");
    }
}
