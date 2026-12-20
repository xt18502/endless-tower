#pragma once

#include "ItemIdempotency.h"
#include "item.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <atomic>
#include <map>
#include <mutex>
#include <string>

// 道具/背包/货币服务（8009）。
//
// 数据归属：player_currency / item_instance / player_inventory 三张表只允许本服务写入。
// 并发控制：所有扣减与托管都在事务内用 SELECT ... FOR UPDATE 锁行，锁顺序固定为
//           玩家货币行 -> 道具实例行，避免与其他写路径交叉死锁。
// 幂等：settlement_id / claim_id / trade_id 等业务单号作为幂等键，重复调用返回同一份响应。
class ItemServiceImpl final : public ::ItemService::ItemService::Service
{
public:
    ItemServiceImpl() = default;
    ~ItemServiceImpl() override = default;

    grpc::Status GetInventory(grpc::ServerContext* context,
                              const ::ItemService::GetInventoryRequest* request,
                              ::ItemService::GetInventoryResponse* response) override;

    grpc::Status GrantItems(grpc::ServerContext* context,
                            const ::ItemService::GrantItemsRequest* request,
                            ::ItemService::GrantItemsResponse* response) override;

    grpc::Status ConsumeItems(grpc::ServerContext* context,
                              const ::ItemService::ConsumeItemsRequest* request,
                              ::ItemService::ConsumeItemsResponse* response) override;

    grpc::Status GetCurrency(grpc::ServerContext* context,
                             const ::ItemService::GetCurrencyRequest* request,
                             ::ItemService::GetCurrencyResponse* response) override;

    grpc::Status AddCurrency(grpc::ServerContext* context,
                             const ::ItemService::AddCurrencyRequest* request,
                             ::ItemService::AddCurrencyResponse* response) override;

    grpc::Status ConsumeCurrency(grpc::ServerContext* context,
                                 const ::ItemService::ConsumeCurrencyRequest* request,
                                 ::ItemService::ConsumeCurrencyResponse* response) override;

    grpc::Status LockInstance(grpc::ServerContext* context,
                              const ::ItemService::LockInstanceRequest* request,
                              ::ItemService::LockInstanceResponse* response) override;

    grpc::Status UnlockInstance(grpc::ServerContext* context,
                                const ::ItemService::UnlockInstanceRequest* request,
                                ::ItemService::UnlockInstanceResponse* response) override;

    grpc::Status ResetSeasonInventory(grpc::ServerContext* context,
                                      const ::ItemService::ResetSeasonInventoryRequest* request,
                                      ::ItemService::ResetSeasonInventoryResponse* response) override;

private:
    // 首次调用时从 ConfigManager 懒加载 MySQL/Redis，失败后下次请求会重试
    void EnsureInitialized();

    // 校验请求体 steam_id 与网关注入的 x-steam-id 一致（防止越权访问他人背包）
    grpc::Status RequireSteamId(grpc::ServerContext* context, uint64_t steam_id) const;

    uint32_t BagCapacity(uint32_t bag_type) const;

    std::mutex init_mutex_;
    bool initialized_ = false;
    bool redis_attempted_ = false;

    std::atomic<bool> db_ready_{false};
    std::atomic<bool> redis_ready_{false};

    uint32_t default_bag_type_ = 1;
    std::map<uint32_t, uint32_t> bag_capacity_;

    ItemIdempotency idempotency_;
};
