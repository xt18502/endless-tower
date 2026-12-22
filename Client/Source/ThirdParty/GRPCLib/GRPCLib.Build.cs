using System;
using System.IO;
using UnrealBuildTool;

// gRPC / Protobuf 第三方库接入（UE 惯例：Source/ThirdParty 下的 External 模块）。
//
// 目录约定（二进制不入库，按依赖清单准备）：
//   Client/ThirdParty/gRPC/<Platform>/bin/      protoc(.exe)、grpc_cpp_plugin(.exe)
//   Client/ThirdParty/gRPC/<Platform>/include/  grpc/、grpcpp/、google/protobuf/
//   Client/ThirdParty/gRPC/<Platform>/lib/      grpc++.lib、grpc.lib、protobuf.lib、absl_*.lib 等
// 也可用环境变量 ENDLESS_TOWER_GRPC_DIR 指向其他根目录。
//
// 版本约束：protoc/grpc_cpp_plugin 必须与 include/lib 来自同一套 gRPC/Protobuf 构建，
// 否则生成的 .pb.cc 与运行库 ABI 不匹配；库需以 /MD（动态 CRT）Release 构建，
// 与 EndlessTower.Build.cs 中的 bUseStaticCRT = false 保持一致。
public class GRPCLib : ModuleRules
{
    public GRPCLib(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.External;

        string Root = Environment.GetEnvironmentVariable("ENDLESS_TOWER_GRPC_DIR");
        if (string.IsNullOrWhiteSpace(Root))
        {
            // ModuleDirectory = Client/Source/ThirdParty/GRPCLib
            Root = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "..", "ThirdParty", "gRPC"));
        }

        string PlatformDirectory = Path.Combine(Root, Target.Platform.ToString());
        string IncludeDirectory = Path.Combine(PlatformDirectory, "include");
        string LibraryDirectory = Path.Combine(PlatformDirectory, "lib");

        if (!Directory.Exists(IncludeDirectory))
        {
            throw new BuildException(
                "未找到 gRPC/Protobuf 头文件目录：" + IncludeDirectory +
                "。请按依赖清单准备 Client/ThirdParty/gRPC/<Platform>/，或用环境变量 ENDLESS_TOWER_GRPC_DIR 指定根目录。");
        }

        // 第三方头文件按系统头处理，避免被 UE 的告警即错误策略拦截。
        PublicSystemIncludePaths.Add(IncludeDirectory);

        if (!Directory.Exists(LibraryDirectory))
        {
            throw new BuildException(
                "未找到 gRPC/Protobuf 库目录：" + LibraryDirectory +
                "。请按依赖清单准备 gRPC/Protobuf 的 Release(/MD) 静态库。");
        }

        bool bWindows = Target.Platform == UnrealTargetPlatform.Win64;
        foreach (string Library in Directory.GetFiles(LibraryDirectory, bWindows ? "*.lib" : "*.a"))
        {
            PublicAdditionalLibraries.Add(Library);
        }

        // 若依赖提供的是动态库，则随包拷到 BinaryOutputDir，避免运行时缺 DLL/so。
        PublicRuntimeLibraryPaths.Add(LibraryDirectory);
        foreach (string DynamicLibrary in Directory.GetFiles(LibraryDirectory, bWindows ? "*.dll" : "*.so*"))
        {
            RuntimeDependencies.Add(Path.Combine("$(BinaryOutputDir)", Path.GetFileName(DynamicLibrary)), DynamicLibrary);
        }
    }
}
