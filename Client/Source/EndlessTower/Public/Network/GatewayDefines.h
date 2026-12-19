#pragma once

#include "CoreMinimal.h"

/**
 * protobuf / 网关编译开关。
 *
 * 由 EndlessTower.Build.cs 通过 PublicDefinitions 注入：
 *  - 0（默认）：不链接 protobuf、不要求 Private/ProtoGen，整包可编译；
 *    网关传输层仍保留全部接口，但所有请求立即返回「未启用」状态（ETClientErrorCode::GATEWAY_DISABLED）。
 *  - 1：需要 protobuf 运行时 + 已生成的 pb 代码，网关与 ProtoGen 全量启用。
 *
 * 下面的 #ifndef 兜底是为了 IDE 解析与未经过 UBT 的编译单元也能拿到定义（默认关闭）。
 */
#ifndef ENDLESTOWER_WITH_PROTOBUF
#define ENDLESTOWER_WITH_PROTOBUF 0
#endif

namespace EndlessTowerGateway
{
    /** 编译期常量，可用于 #if 之外的普通条件判断，编译器会裁掉未启用分支 */
    constexpr bool bProtobufEnabled = ENDLESTOWER_WITH_PROTOBUF != 0;
}
