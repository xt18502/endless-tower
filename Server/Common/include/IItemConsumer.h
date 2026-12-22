#pragma once

#include <cstdint>
#include <string>
#include <vector>

// 服务间材料扣减入口：8001 突破 / 8002 变体解锁统一经 8004 ConsumeItems。
// 抽象出来是为了单测用假实现替换真实 gRPC，不把网络依赖带进业务测试。
struct ConsumeLine
{
    uint32_t item_id = 0;
    uint32_t count = 1;
};

class IItemConsumer
{
public:
    virtual ~IItemConsumer() = default;

    // 返回 0 成功；失败返回 ItemService 错误码（或 RPC_ERROR），error_detail 带原始信息
    virtual int32_t Consume(uint64_t steam_id, const std::vector<ConsumeLine>& lines, int32_t reason,
                            const std::string& idempotency_key, std::string* error_detail) = 0;
};
