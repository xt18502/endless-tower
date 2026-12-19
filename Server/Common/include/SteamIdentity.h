#pragma once

#include <grpcpp/grpcpp.h>
#include <grpcpp/support/server_interceptor.h>

#include <cstdint>
#include <memory>
#include <string>

// 统一身份一致性校验（D-01）。
//
// 规则（写进代码即契约，八个服务共用这一份，不允许各服务自己实现一套）：
//   1. 玩家身份只认网关注入的 gRPC metadata `x-steam-id`，客户端不得在请求里自报身份；
//   2. 带 steam_id 的请求体必须与 metadata 一致，否则返回 PERMISSION_DENIED（grpc code 7）；
//   3. 服务间内部调用额外携带 `x-service-token`（配置 security.internal_service_token，
//      环境变量 ENDLESS_TOWER_SERVICE_TOKEN 优先），只有内部调用才能执行赛季重置等运维接口；
//   4. 内部调用同样要求请求体 steam_id == metadata x-steam-id，绝不因为“内部”而放宽玩家请求的校验；
//   5. 拦截器在 ServiceRunner 统一注册，覆盖全部 gRPC 服务；健康检查/反射接口放行。
//
// 说明：gRPC C++ 的服务端拦截器拿不到请求体，因此“metadata 是否存在/合法、令牌是否有效”
// 由拦截器统一把关，“请求体 steam_id 是否与 metadata 一致”由每个带 steam_id 的 handler
// 调一行 VerifySteamId 完成（同一份实现，不在各服务复制逻辑）。
namespace SteamIdentity
{
    // 内部服务令牌；配置/环境变量都缺失时返回空串并告警（此时内部接口一律拒绝）
    const std::string& ServiceToken();

    // 服务间调用：写入 x-steam-id（目标玩家）与 x-service-token
    void ApplyInternalMetadata(grpc::ClientContext& context, uint64_t steam_id);

    bool IsInternalCall(grpc::ServerContext* context);

    // metadata 中的 x-steam-id（缺失或非法返回 0）
    uint64_t MetadataSteamId(grpc::ServerContext* context);

    // handler 内的身份一致性校验：body 必须等于 metadata 身份
    grpc::Status VerifySteamId(grpc::ServerContext* context, uint64_t body_steam_id);

    // 运维/编排接口专用：必须是内部调用，玩家请求一律拒绝
    grpc::Status RequireInternal(grpc::ServerContext* context);

    // 统一拦截器工厂，由 ServiceRunner 注册到每个 gRPC ServerBuilder
    std::unique_ptr<grpc::experimental::ServerInterceptorFactoryInterface> CreateInterceptorFactory();
} // namespace SteamIdentity
