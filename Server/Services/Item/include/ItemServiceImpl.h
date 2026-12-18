#pragma once

#include "item.grpc.pb.h"

// P0 占位：ItemService 契约已固定（8009），业务实现排入 P1。
// 未实现的方法由生成的 Service 基类统一返回 UNIMPLEMENTED。
class ItemServiceImpl final : public ::ItemService::ItemService::Service
{
public:
    ItemServiceImpl() = default;
    ~ItemServiceImpl() override = default;
};
